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

#include "pdfsheetnamesdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QCheckBox>
#include <QComboBox>
#include <QHeaderView>
#include <QSignalBlocker>
#include <QPushButton>
#include <QFormLayout>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QDialogButtonBox>

#include <algorithm>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFSheetNamesDialog::PDFSheetNamesDialog(const pdf::PDFSheetNames::SheetNames& names,
                                         const QStringList& pageLabels,
                                         pdf::PDFSheetNames::BookmarkMode bookmarkMode,
                                         QWidget* parent) :
    QDialog(parent),
    m_names(names),
    m_table(nullptr),
    m_pageLabelsCheckBox(nullptr),
    m_bookmarksComboBox(nullptr),
    m_summaryLabel(nullptr),
    m_buttonBox(nullptr)
{
    setWindowTitle(tr("Name Sheets"));
    setObjectName("sheetNamesDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(tr("Sheet numbers and titles were read from the title blocks and the page labels. "
                                       "Correct them where needed (select a row to see its sheet), or clear both to leave a sheet unnamed. "
                                       "Counts, the markups list, exports and legends show these names."), this);
    introLabel->setWordWrap(true);
    layout->addWidget(introLabel);

    m_table = new QTableWidget(int(m_names.size()), ColumnCount, this);
    m_table->setObjectName("sheetNamesTable");
    m_table->setHorizontalHeaderLabels({ tr("Page"), tr("Sheet Number"), tr("Sheet Title"), tr("Found In") });
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(PageColumn, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(NumberColumn, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(TitleColumn, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(SourceColumn, QHeaderView::ResizeToContents);

    for (int row = 0; row < int(m_names.size()); ++row)
    {
        const pdf::PDFSheetNames::SheetName& name = m_names[row];
        // Current page label (often a long name of a CAD layout) is in the tooltip
        QTableWidgetItem* pageItem = new QTableWidgetItem(QString::number(row + 1));
        pageItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        if (row < pageLabels.size() && !pageLabels[row].isEmpty() && pageLabels[row] != QString::number(row + 1))
        {
            pageItem->setToolTip(tr("Page label: %1").arg(pageLabels[row]));
        }
        m_table->setItem(row, PageColumn, pageItem);

        m_table->setItem(row, NumberColumn, new QTableWidgetItem(name.number));
        m_table->setItem(row, TitleColumn, new QTableWidgetItem(name.title));

        QTableWidgetItem* sourceItem = new QTableWidgetItem(getSourceText(name));
        sourceItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(row, SourceColumn, sourceItem);
    }
    layout->addWidget(m_table, 1);

    QFormLayout* optionsLayout = new QFormLayout();
    m_pageLabelsCheckBox = new QCheckBox(tr("Page labels are the sheet numbers"), this);
    m_pageLabelsCheckBox->setObjectName("pageLabelsCheckBox");
    m_pageLabelsCheckBox->setChecked(true);
    optionsLayout->addRow(tr("Page labels:"), m_pageLabelsCheckBox);

    m_bookmarksComboBox = new QComboBox(this);
    m_bookmarksComboBox->setObjectName("bookmarksComboBox");
    m_bookmarksComboBox->addItem(tr("Replace the bookmarks by the sheet names"), int(pdf::PDFSheetNames::BookmarkMode::Replace));
    m_bookmarksComboBox->addItem(tr("Put the sheet names in front of the existing bookmarks"), int(pdf::PDFSheetNames::BookmarkMode::InFront));
    m_bookmarksComboBox->addItem(tr("Do not change the bookmarks"), int(pdf::PDFSheetNames::BookmarkMode::Keep));
    m_bookmarksComboBox->setCurrentIndex(m_bookmarksComboBox->findData(int(bookmarkMode)));
    optionsLayout->addRow(tr("Bookmarks:"), m_bookmarksComboBox);
    layout->addLayout(optionsLayout);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Name Sheets"));
    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttonBox);

    connect(m_table, &QTableWidget::itemChanged, this, &PDFSheetNamesDialog::updateSummary);
    connect(m_pageLabelsCheckBox, &QCheckBox::toggled, this, &PDFSheetNamesDialog::updateSummary);
    connect(m_bookmarksComboBox, &QComboBox::currentIndexChanged, this, &PDFSheetNamesDialog::updateSummary);
    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int currentRow, int, int previousRow, int)
    {
        if (currentRow >= 0 && currentRow != previousRow)
        {
            Q_EMIT pageSelected(pdf::PDFInteger(currentRow));
        }
    });
    updateSummary();

    resize(720, 520);
    pdf::PDFWidgetUtils::scaleWidget(this, QSize(720, 520));
}

QString PDFSheetNamesDialog::getSourceText(const pdf::PDFSheetNames::SheetName& name)
{
    auto getText = [](pdf::PDFSheetNames::Source source) -> QString
    {
        switch (source)
        {
            case pdf::PDFSheetNames::Source::PageLabel:
                return tr("Page label");
            case pdf::PDFSheetNames::Source::TitleBlock:
                return tr("Title block");
            case pdf::PDFSheetNames::Source::User:
                return tr("Typed");
            case pdf::PDFSheetNames::Source::None:
                break;
        }
        return QString();
    };

    const QString numberText = getText(name.numberSource);
    const QString titleText = getText(name.titleSource);
    if (numberText.isEmpty() && titleText.isEmpty())
    {
        return tr("Not found");
    }
    if (numberText == titleText || titleText.isEmpty())
    {
        return numberText;
    }
    if (numberText.isEmpty())
    {
        return titleText;
    }
    return tr("%1, %2").arg(numberText, titleText);
}

pdf::PDFSheetNames::SheetNames PDFSheetNamesDialog::getSheetNames() const
{
    pdf::PDFSheetNames::SheetNames names = m_names;
    for (int row = 0; row < int(names.size()); ++row)
    {
        const QString number = m_table->item(row, NumberColumn)->text().simplified();
        const QString title = m_table->item(row, TitleColumn)->text().simplified();
        if (number != names[row].number)
        {
            names[row].number = number;
            names[row].numberSource = number.isEmpty() ? pdf::PDFSheetNames::Source::None : pdf::PDFSheetNames::Source::User;
        }
        if (title != names[row].title)
        {
            names[row].title = title;
            names[row].titleSource = title.isEmpty() ? pdf::PDFSheetNames::Source::None : pdf::PDFSheetNames::Source::User;
        }
    }
    return names;
}

pdf::PDFSheetNames::Settings PDFSheetNamesDialog::getSettings() const
{
    pdf::PDFSheetNames::Settings settings;
    settings.setPageLabels = m_pageLabelsCheckBox->isChecked();
    settings.bookmarkMode = pdf::PDFSheetNames::BookmarkMode(m_bookmarksComboBox->currentData().toInt());
    return settings;
}

void PDFSheetNamesDialog::updateSummary()
{
    const pdf::PDFSheetNames::SheetNames names = getSheetNames();

    // Sources of the corrected names
    QSignalBlocker blocker(m_table);
    for (int row = 0; row < int(names.size()); ++row)
    {
        m_table->item(row, SourceColumn)->setText(getSourceText(names[row]));
    }

    const qsizetype namedCount = std::count_if(names.cbegin(), names.cend(), [](const pdf::PDFSheetNames::SheetName& name) { return !name.getName().isEmpty(); });
    const pdf::PDFSheetNames::Settings settings = getSettings();

    m_summaryLabel->setText(tr("%1 of %2 pages have a sheet name.").arg(namedCount).arg(names.size()));
    m_buttonBox->button(QDialogButtonBox::Ok)->setEnabled(namedCount > 0 && (settings.setPageLabels || settings.bookmarkMode != pdf::PDFSheetNames::BookmarkMode::Keep));
}

}   // namespace pdfviewer
