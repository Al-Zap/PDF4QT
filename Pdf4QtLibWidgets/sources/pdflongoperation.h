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


#ifndef PDFLONGOPERATION_H
#define PDFLONGOPERATION_H

#include "pdfwidgetsglobal.h"
#include "pdfoperationcontrol.h"

#include <QString>
#include <QMutex>

#include <atomic>
#include <exception>
#include <functional>
#include <optional>

class QWidget;
class QEventLoop;
class QProgressDialog;

namespace pdf
{
class PDFDrawWidgetProxy;
class PDFTextLayoutStorage;

/// Runs a long operation (Apply Redactions, Sheet Links, headers and footers,
/// printing...) on a worker thread, so the window is not frozen: it is painted,
/// and a window modal progress dialog with a Cancel button appears, if the
/// operation takes more than a moment. The operation reports its progress
/// by \p setProgress and checks \p isOperationCancelled (it is the operation
/// control of the operation). Both can be called from any thread.
///
/// Usage:
/// \code
///     PDFLongOperation operation(parent, tr("Apply Redactions"), tr("Applying redaction marks..."));
///     std::optional<PDFDocument> document;
///     if (!operation.run([&]() { document = processor.perform(options, &operation); }))
///     {
///         return; // cancelled
///     }
/// \endcode
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFLongOperation : public PDFOperationControl
{
public:
    /// \param parent Window, which is blocked by the progress dialog
    /// \param title Title of the progress dialog
    /// \param labelText Text of the progress dialog
    explicit PDFLongOperation(QWidget* parent, QString title, QString labelText);
    virtual ~PDFLongOperation() override;

    PDFLongOperation(const PDFLongOperation&) = delete;
    PDFLongOperation& operator=(const PDFLongOperation&) = delete;

    virtual bool isOperationCancelled() const override;

    /// Sets the progress (thread safe). Without a progress (or with zero
    /// maximum), the dialog shows a busy indicator.
    void setProgress(qint64 value, qint64 maximum);

    /// Increments the progress value by one (thread safe)
    void step();

    /// Sets the maximum of the progress, the value is reset to zero (thread safe)
    void setMaximum(qint64 maximum);

    /// Changes the text of the progress dialog (thread safe)
    void setLabelText(const QString& text);

    /// Delay in milliseconds, after which the progress dialog appears
    void setMinimumDuration(int milliseconds) { m_minimumDuration = milliseconds; }

    /// Runs the function on a worker thread and waits for its end, while the
    /// events of the application are processed. Returns false, if the user
    /// cancelled the operation - the function was told by \p isOperationCancelled
    /// and its result must be thrown away. An exception thrown by the function
    /// is thrown again here.
    bool run(const std::function<void(void)>& function);

    /// Returns true, if any long operation is running (the events of the application are
    /// processed by it). The document is used by the operation, so the window must not be
    /// closed and the document must not be changed. Call it from the main thread.
    static bool isAnyRunning();

    /// Returns text layouts of all pages of the document of the proxy - the same
    /// text layouts, which Find uses, so they are created only once. If they are not
    /// ready yet, the function waits for them (with a progress dialog, the window
    /// is not frozen). If the text layouts can't be created by the proxy (the engine
    /// is inactive), they are created into \p ownedStorage. Returns nullptr, if the user
    /// cancelled the waiting (the text is still indexed in the background then).
    static const PDFTextLayoutStorage* getTextLayouts(PDFDrawWidgetProxy* proxy,
                                                      QWidget* parent,
                                                      std::optional<PDFTextLayoutStorage>& ownedStorage);

private:
    /// Returns the window blocked by the progress dialog
    static QWidget* getDialogParent(QWidget* parent);

    /// Processes the events, until the operation is finished (the finished flag is set and the
    /// event loop is quit). User input waits, until the progress dialog appears (after the
    /// minimum duration) and blocks the window.
    static void waitForFinished(QEventLoop& eventLoop, QProgressDialog& progressDialog, int minimumDuration, const bool& finished);

    static int s_runningCount;

    QWidget* m_parent;
    QString m_title;
    int m_minimumDuration = 400;

    std::atomic_bool m_cancelled = false;
    std::atomic<qint64> m_value = 0;
    std::atomic<qint64> m_maximum = 0;

    mutable QMutex m_mutex;
    QString m_labelText;
    bool m_labelTextChanged = false;
};

}   // namespace pdf

#endif // PDFLONGOPERATION_H
