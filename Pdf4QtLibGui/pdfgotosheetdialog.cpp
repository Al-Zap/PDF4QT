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

#include "pdfgotosheetdialog.h"
#include "pdfwidgetutils.h"

#include <QVBoxLayout>
#include <QLineEdit>
#include <QTreeWidget>
#include <QHeaderView>
#include <QLabel>
#include <QKeyEvent>
#include <QDialogButtonBox>
#include <QPushButton>

#include <algorithm>

#include "pdfdbgheap.h"

namespace pdfviewer
{

/// Helper functions of the Go to Sheet dialog
class PDFGoToSheetDialogHelper
{
public:
    PDFGoToSheetDialogHelper() = delete;

    /// Letters and digits of the text in lower case (E-101 = e101)
    static QString getKey(const QString& text)
    {
        QString key;
        key.reserve(text.size());
        for (const QChar character : text)
        {
            if (character.isLetterOrNumber())
            {
                key.append(character.toLower());
            }
        }
        return key;
    }

    /// Rank of the sheet for the typed text (lower is better), or -1, if the sheet does not match
    static int getRank(const QString& sheetName, pdf::PDFInteger pageIndex, const QString& text)
    {
        const QString simplifiedText = text.simplified();
        const QString key = getKey(simplifiedText);
        if (key.isEmpty())
        {
            return 0;
        }

        const QString simplifiedName = sheetName.simplified();
        const QStringList nameWords = simplifiedName.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const QString numberKey = !nameWords.isEmpty() ? getKey(nameWords.front()) : QString();
        const QString nameKey = getKey(simplifiedName);

        // The sheet number as it is typed
        if (!numberKey.isEmpty() && numberKey == key)
        {
            return 0;
        }

        // The page number
        bool isNumber = false;
        const qlonglong number = simplifiedText.toLongLong(&isNumber);
        if (isNumber && number == pageIndex + 1)
        {
            return 1;
        }

        if (!numberKey.isEmpty() && numberKey.startsWith(key))
        {
            return 2;
        }

        if (nameKey.startsWith(key))
        {
            return 3;
        }

        // All typed words are in the name
        const QStringList textWords = simplifiedText.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        bool hasAllWords = true;
        bool startsWord = true;
        for (const QString& textWord : textWords)
        {
            const QString wordKey = getKey(textWord);
            if (wordKey.isEmpty())
            {
                continue;
            }

            bool isWordFound = false;
            bool isWordStart = false;
            for (const QString& nameWord : nameWords)
            {
                const QString nameWordKey = getKey(nameWord);
                if (nameWordKey.startsWith(wordKey))
                {
                    isWordFound = true;
                    isWordStart = true;
                    break;
                }
                if (nameWordKey.contains(wordKey))
                {
                    isWordFound = true;
                }
            }

            if (!isWordFound)
            {
                hasAllWords = false;
                break;
            }
            startsWord = startsWord && isWordStart;
        }

        if (hasAllWords)
        {
            return startsWord ? 4 : 5;
        }

        return -1;
    }
};

PDFGoToSheetDialog::PDFGoToSheetDialog(const QStringList& sheetNames, pdf::PDFInteger currentPage, QWidget* parent) :
    BaseClass(parent),
    m_sheetNames(sheetNames),
    m_currentPage(currentPage),
    m_edit(nullptr),
    m_list(nullptr),
    m_statusLabel(nullptr),
    m_hintLabel(nullptr)
{
    setWindowTitle(tr("Go to Sheet"));

    QVBoxLayout* layout = new QVBoxLayout(this);

    m_edit = new QLineEdit(this);
    m_edit->setObjectName("sheetEdit");
    m_edit->setPlaceholderText(tr("Type a sheet number, a part of the name or a page number"));
    m_edit->setClearButtonEnabled(true);
    m_edit->installEventFilter(this);
    layout->addWidget(m_edit);

    m_list = new QTreeWidget(this);
    m_list->setObjectName("sheetList");
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setAllColumnsShowFocus(true);
    m_list->setHeaderLabels({ tr("Page"), tr("Sheet") });
    m_list->header()->setStretchLastSection(true);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    layout->addWidget(m_list, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName("statusLabel");
    layout->addWidget(m_statusLabel);

    m_hintLabel = new QLabel(this);
    m_hintLabel->setObjectName("hintLabel");
    m_hintLabel->setWordWrap(true);
    m_hintLabel->hide();
    layout->addWidget(m_hintLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Go"));
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFGoToSheetDialog::onItemActivated);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFGoToSheetDialog::reject);
    connect(m_edit, &QLineEdit::textChanged, this, &PDFGoToSheetDialog::updateList);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, &PDFGoToSheetDialog::onItemActivated);

    updateList();
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(460, 480)));
    m_edit->setFocus();
}

bool PDFGoToSheetDialog::hasSheetNames(const QStringList& sheetNames)
{
    for (qsizetype i = 0; i < sheetNames.size(); ++i)
    {
        if (sheetNames[i] != pdf::PDFTranslationContext::tr("Page %1").arg(i + 1))
        {
            return true;
        }
    }

    return false;
}

void PDFGoToSheetDialog::setHint(const QString& hint)
{
    m_hintLabel->setText(hint);
    m_hintLabel->setVisible(!hint.isEmpty());
}

pdf::PDFInteger PDFGoToSheetDialog::getSelectedPage() const
{
    const QTreeWidgetItem* item = m_list->currentItem();
    return item ? item->data(0, Qt::UserRole).toLongLong() : -1;
}

std::vector<pdf::PDFInteger> PDFGoToSheetDialog::findSheets(const QStringList& sheetNames, const QString& text)
{
    std::vector<std::pair<int, pdf::PDFInteger>> rankedPages;
    rankedPages.reserve(size_t(sheetNames.size()));

    for (qsizetype i = 0; i < sheetNames.size(); ++i)
    {
        const int rank = PDFGoToSheetDialogHelper::getRank(sheetNames[i], i, text);
        if (rank >= 0)
        {
            rankedPages.emplace_back(rank, pdf::PDFInteger(i));
        }
    }

    // Pages of the same rank stay in the order of the document
    std::stable_sort(rankedPages.begin(), rankedPages.end(), [](const auto& left, const auto& right) { return left.first < right.first; });

    std::vector<pdf::PDFInteger> pages;
    pages.reserve(rankedPages.size());
    for (const auto& rankedPage : rankedPages)
    {
        pages.push_back(rankedPage.second);
    }
    return pages;
}

bool PDFGoToSheetDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_edit && event->type() == QEvent::KeyPress)
    {
        // The list is walked by the arrows while the text is typed
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        switch (keyEvent->key())
        {
            case Qt::Key_Up:
            case Qt::Key_Down:
            case Qt::Key_PageUp:
            case Qt::Key_PageDown:
            {
                const int count = m_list->topLevelItemCount();
                if (count > 0)
                {
                    const int step = (keyEvent->key() == Qt::Key_Up || keyEvent->key() == Qt::Key_Down) ? 1 : 10;
                    const int direction = (keyEvent->key() == Qt::Key_Up || keyEvent->key() == Qt::Key_PageUp) ? -1 : 1;
                    const int currentRow = m_list->currentItem() ? m_list->indexOfTopLevelItem(m_list->currentItem()) : -1;
                    const int row = qBound(0, currentRow + direction * step, count - 1);
                    m_list->setCurrentItem(m_list->topLevelItem(row));
                }
                return true;
            }

            default:
                break;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFGoToSheetDialog::updateList()
{
    const QString text = m_edit->text();
    const std::vector<pdf::PDFInteger> pages = findSheets(m_sheetNames, text);

    m_list->clear();
    QTreeWidgetItem* currentItem = nullptr;
    for (const pdf::PDFInteger pageIndex : pages)
    {
        QTreeWidgetItem* item = new QTreeWidgetItem(m_list, { QString::number(pageIndex + 1), m_sheetNames[pageIndex] });
        item->setData(0, Qt::UserRole, qlonglong(pageIndex));
        item->setTextAlignment(0, Qt::AlignRight | Qt::AlignVCenter);

        // Without a typed text the displayed sheet is selected, otherwise the best match
        if (text.trimmed().isEmpty() && pageIndex == m_currentPage)
        {
            currentItem = item;
        }
    }

    if (!currentItem && m_list->topLevelItemCount() > 0)
    {
        currentItem = m_list->topLevelItem(0);
    }

    if (currentItem)
    {
        m_list->setCurrentItem(currentItem);
        m_list->scrollToItem(currentItem, QAbstractItemView::PositionAtCenter);
    }

    if (pages.empty())
    {
        m_statusLabel->setText(tr("No sheet matches the text."));
    }
    else
    {
        m_statusLabel->setText(tr("%1 of %2 sheets. Enter goes to the selected sheet.").arg(pages.size()).arg(m_sheetNames.size()));
    }
}

void PDFGoToSheetDialog::onItemActivated()
{
    if (getSelectedPage() >= 0)
    {
        accept();
    }
}

}   // namespace pdfviewer
