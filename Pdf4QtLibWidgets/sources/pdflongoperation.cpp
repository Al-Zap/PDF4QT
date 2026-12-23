// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.


#include "pdflongoperation.h"
#include "pdfcompiler.h"
#include "pdfdrawspacecontroller.h"
#include "pdfredact.h"
#include "pdfcms.h"
#include "pdfprogress.h"
#include "pdffont.h"
#include "pdfutils.h"

#include <QApplication>
#include <QCoreApplication>
#include <QEventLoop>
#include <QProgressDialog>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include <QMutexLocker>

#include <memory>

#include "pdfdbgheap.h"

namespace pdf
{

int PDFLongOperation::s_runningCount = 0;

PDFLongOperation::PDFLongOperation(QWidget* parent, QString title, QString labelText) :
    m_parent(parent),
    m_title(std::move(title)),
    m_labelText(std::move(labelText))
{

}

PDFLongOperation::~PDFLongOperation()
{

}

bool PDFLongOperation::isOperationCancelled() const
{
    return m_cancelled.load(std::memory_order_relaxed);
}

void PDFLongOperation::setProgress(qint64 value, qint64 maximum)
{
    m_maximum.store(maximum, std::memory_order_relaxed);
    m_value.store(value, std::memory_order_relaxed);
}

void PDFLongOperation::step()
{
    m_value.fetch_add(1, std::memory_order_relaxed);
}

void PDFLongOperation::setMaximum(qint64 maximum)
{
    m_value.store(0, std::memory_order_relaxed);
    m_maximum.store(maximum, std::memory_order_relaxed);
}

void PDFLongOperation::setLabelText(const QString& text)
{
    QMutexLocker lock(&m_mutex);
    m_labelText = text;
    m_labelTextChanged = true;
}

bool PDFLongOperation::isAnyRunning()
{
    return s_runningCount > 0;
}

void PDFLongOperation::waitForFinished(QEventLoop& eventLoop, QProgressDialog& progressDialog, int minimumDuration, const bool& finished)
{
    // The progress dialog itself appears only after a progress is reported, and never
    // when it shows a busy indicator, so it is shown by an own timer.
    bool isDialogNeeded = false;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &eventLoop, [&eventLoop, &isDialogNeeded]()
    {
        isDialogNeeded = true;
        eventLoop.quit();
    });
    timer.start(minimumDuration);

    eventLoop.exec(QEventLoop::ExcludeUserInputEvents);

    if (isDialogNeeded && !finished)
    {
        progressDialog.show();
        eventLoop.exec();
    }
}

bool PDFLongOperation::run(const std::function<void(void)>& function)
{
    PDFTemporaryValueChange runningChange(&s_runningCount, s_runningCount + 1);
    m_cancelled.store(false, std::memory_order_relaxed);

    std::exception_ptr exception;
    std::unique_ptr<QThread> thread(QThread::create([&function, &exception]()
    {
        try
        {
            function();
        }
        catch (...)
        {
            exception = std::current_exception();
        }
    }));

    QString labelText;
    {
        QMutexLocker lock(&m_mutex);
        labelText = m_labelText;
        m_labelTextChanged = false;
    }

    // Own thread (not a thread of the global pool), the function itself
    // uses the threads of the execution policy and they must not wait for it.
    QProgressDialog progressDialog(labelText, QCoreApplication::translate("PDFLongOperation", "Cancel"), 0, 0, getDialogParent(m_parent));
    progressDialog.setObjectName("PDFLongOperationProgressDialog");
    progressDialog.setWindowTitle(m_title);
    progressDialog.setWindowModality(Qt::WindowModal);
    progressDialog.setAutoClose(false);
    progressDialog.setAutoReset(false);
    progressDialog.setMinimumDuration(m_minimumDuration);

    QEventLoop eventLoop;
    QTimer timer;
    timer.setInterval(100);

    auto updateProgress = [this, &progressDialog]()
    {
        {
            QMutexLocker lock(&m_mutex);
            if (m_labelTextChanged && !isOperationCancelled())
            {
                progressDialog.setLabelText(m_labelText);
                m_labelTextChanged = false;
            }
        }

        const qint64 maximum = m_maximum.load(std::memory_order_relaxed);
        const qint64 value = qBound<qint64>(0, m_value.load(std::memory_order_relaxed), maximum);
        if (maximum > 0)
        {
            // Progress dialog works with integers, large counts are scaled
            const qint64 divisor = maximum / 1000000 + 1;
            const int dialogMaximum = int(maximum / divisor);
            if (progressDialog.maximum() != dialogMaximum)
            {
                progressDialog.setRange(0, dialogMaximum);
            }
            progressDialog.setValue(int(value / divisor));
        }
        else
        {
            if (progressDialog.maximum() != 0)
            {
                progressDialog.setRange(0, 0);
            }
        }
    };

    bool finished = false;
    QObject::connect(thread.get(), &QThread::finished, &eventLoop, [&eventLoop, &finished]()
    {
        finished = true;
        eventLoop.quit();
    }, Qt::QueuedConnection);
    QObject::connect(&timer, &QTimer::timeout, &progressDialog, updateProgress);
    auto cancel = [this, &progressDialog]()
    {
        // The worker can't be killed, it is waited for, until it notices the cancellation
        m_cancelled.store(true, std::memory_order_relaxed);
        progressDialog.setLabelText(QCoreApplication::translate("PDFLongOperation", "Cancelling..."));
        progressDialog.setCancelButton(nullptr);
        progressDialog.show();
    };
    QObject::connect(&progressDialog, &QProgressDialog::canceled, &progressDialog, cancel);
    QObject::connect(&progressDialog, &QDialog::rejected, &progressDialog, cancel);

    thread->start();
    timer.start();

    waitForFinished(eventLoop, progressDialog, m_minimumDuration, finished);

    thread->wait();
    timer.stop();
    progressDialog.hide();

    if (exception)
    {
        std::rethrow_exception(exception);
    }

    return !isOperationCancelled();
}

QWidget* PDFLongOperation::getDialogParent(QWidget* parent)
{
    // Operation started from a modal dialog (Search & Redact, for example) blocks the dialog
    if (QWidget* modalWidget = QApplication::activeModalWidget())
    {
        return modalWidget;
    }

    return parent;
}

const PDFTextLayoutStorage* PDFLongOperation::getTextLayouts(PDFDrawWidgetProxy* proxy,
                                                             QWidget* parent,
                                                             std::optional<PDFTextLayoutStorage>& ownedStorage)
{
    const PDFDocument* document = proxy->getDocument();
    if (!document)
    {
        return nullptr;
    }

    PDFAsynchronousTextLayoutCompiler* compiler = proxy->getTextLayoutCompiler();
    if (const PDFTextLayoutStorage* storage = compiler->getTextLayoutStorage())
    {
        return storage;
    }

    compiler->makeTextLayout();
    if (const PDFTextLayoutStorage* storage = compiler->getTextLayoutStorage())
    {
        return storage;
    }

    const QString title = QCoreApplication::translate("PDFLongOperation", "Reading Text");
    const QString labelText = QCoreApplication::translate("PDFLongOperation", "Reading the text of the pages...");

    if (!compiler->isTextLayoutRunning())
    {
        // Engine is not active, text layouts are created here
        PDFLongOperation operation(parent, title, labelText);
        PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
        PDFFontCacheShrinkGuard guard(proxy->getFontCache(), &operation);
        std::optional<PDFTextLayoutStorage> storage;
        if (!operation.run([&]() { storage = PDFRedactSearch::createTextLayouts(document, proxy->getFontCache(), proxy->getIccProfileCache(), cms.data(), proxy->getOptionalContentActivity(), proxy->getMeshQualitySettings()); }))
        {
            return nullptr;
        }

        ownedStorage = std::move(storage);
        return ownedStorage ? &ownedStorage.value() : nullptr;
    }

    // Text is being indexed in the background (Find uses it too), wait for it
    QProgressDialog progressDialog(labelText, QCoreApplication::translate("PDFLongOperation", "Cancel"), 0, 100, getDialogParent(parent));
    progressDialog.setObjectName("PDFLongOperationProgressDialog");
    progressDialog.setWindowTitle(title);
    progressDialog.setWindowModality(Qt::WindowModal);
    progressDialog.setAutoClose(false);
    progressDialog.setAutoReset(false);
    progressDialog.setMinimumDuration(400);
    progressDialog.setValue(0);

    PDFTemporaryValueChange runningChange(&s_runningCount, s_runningCount + 1);

    QEventLoop eventLoop;
    bool cancelled = false;
    bool finished = false;
    auto finish = [&eventLoop, &finished]()
    {
        finished = true;
        eventLoop.quit();
    };
    QMetaObject::Connection layoutConnection = QObject::connect(compiler, &PDFAsynchronousTextLayoutCompiler::textLayoutChanged, &eventLoop, finish);
    QMetaObject::Connection progressConnection = QObject::connect(proxy->getProgress(), &PDFProgress::progressStep, &progressDialog, [&progressDialog](int percentage) { progressDialog.setValue(qBound(0, percentage, 99)); });
    QObject::connect(&progressDialog, &QProgressDialog::canceled, &eventLoop, [&finish, &cancelled]() { cancelled = true; finish(); });
    QObject::connect(&progressDialog, &QDialog::rejected, &eventLoop, [&finish, &cancelled]() { cancelled = true; finish(); });

    // The text layout compilation can be stopped (the document was changed), then it is not waited for
    QTimer timer;
    timer.setInterval(250);
    QObject::connect(&timer, &QTimer::timeout, &eventLoop, [&finish, compiler]()
    {
        if (compiler->isTextLayoutReady() || !compiler->isTextLayoutRunning())
        {
            finish();
        }
    });
    timer.start();

    if (!compiler->isTextLayoutReady())
    {
        waitForFinished(eventLoop, progressDialog, 400, finished);
    }

    timer.stop();
    QObject::disconnect(layoutConnection);
    QObject::disconnect(progressConnection);
    progressDialog.hide();

    if (cancelled || proxy->getDocument() != document)
    {
        return nullptr;
    }

    return compiler->getTextLayoutStorage();
}

}   // namespace pdf
