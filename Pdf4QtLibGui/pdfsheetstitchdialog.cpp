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

#include "pdfsheetstitchdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QFileInfo>
#include <QFileDialog>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QSignalBlocker>
#include <QDialogButtonBox>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFSheetStitchDialog::PDFSheetStitchDialog(const QStringList& sheetNumbers,
                                           const QStringList& sheetNames,
                                           const std::vector<QStringList>& notes,
                                           pdf::PDFInteger currentPageIndex,
                                           const QString& fileName,
                                           const QString& sourceFileName,
                                           PDFSheetStitchPickDialog::Provider provider,
                                           QWidget* parent) :
    QDialog(parent),
    m_sourceFileName(sourceFileName),
    m_table(nullptr),
    m_baseSheetComboBox(nullptr),
    m_fileNameEdit(nullptr),
    m_summaryLabel(nullptr),
    m_buttonBox(nullptr),
    m_preferredBasePage(currentPageIndex),
    m_notes(notes),
    m_provider(std::move(provider))
{
    setWindowTitle(tr("Stitch Sheets"));
    setObjectName("sheetStitchDialog");

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(tr("The checked sheets are placed side by side on their matchlines into one page, so the whole site can be counted and measured at once. "
                                       "Matchlines are found from their notes (MATCHLINE - SEE SHEET C09.2); two sheets are joined, when their notes refer to each other. "
                                       "Matchlines without notes are picked by Pick Matchlines. "
                                       "Each sheet shows its own side of the matchlines without the title block, the scales of the sheets are kept. "
                                       "The stitched page is written into a new file and opened."), this);
    introLabel->setWordWrap(true);
    layout->addWidget(introLabel);

    const int rowCount = int(sheetNumbers.size());
    m_table = new QTableWidget(rowCount, ColumnCount, this);
    m_table->setObjectName("sheetStitchTable");
    m_table->setHorizontalHeaderLabels({ tr("Sheet"), tr("Sheet Number"), tr("Matchlines To") });
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->horizontalHeader()->setSectionResizeMode(SheetColumn, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(NumberColumn, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(NotesColumn, QHeaderView::ResizeToContents);

    for (int row = 0; row < rowCount; ++row)
    {
        const QStringList pageNotes = row < int(notes.size()) ? notes[row] : QStringList();
        const QString name = row < sheetNames.size() && !sheetNames[row].isEmpty() ? sheetNames[row] : tr("Page %1").arg(row + 1);
        m_sheetNames << name;

        QTableWidgetItem* sheetItem = new QTableWidgetItem(name);
        sheetItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        sheetItem->setCheckState(pageNotes.isEmpty() ? Qt::Unchecked : Qt::Checked);
        m_table->setItem(row, SheetColumn, sheetItem);

        m_table->setItem(row, NumberColumn, new QTableWidgetItem(sheetNumbers[row]));

        QTableWidgetItem* notesItem = new QTableWidgetItem(pageNotes.join(QStringLiteral(", ")));
        notesItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        m_table->setItem(row, NotesColumn, notesItem);
    }
    layout->addWidget(m_table, 1);

    QPushButton* pickButton = new QPushButton(tr("Pick Matchlines..."), this);
    pickButton->setObjectName("pickMatchlinesButton");
    pickButton->setToolTip(tr("Join sheets by matchlines clicked in the sheets (sheets without matchline notes)"));
    pickButton->setVisible(static_cast<bool>(m_provider.renderPage) && static_cast<bool>(m_provider.findLine));
    connect(pickButton, &QPushButton::clicked, this, &PDFSheetStitchDialog::onPickMatchlinesClicked);
    QHBoxLayout* pickLayout = new QHBoxLayout();
    pickLayout->addWidget(pickButton);
    pickLayout->addStretch(1);
    layout->addLayout(pickLayout);

    QFormLayout* optionsLayout = new QFormLayout();
    m_baseSheetComboBox = new QComboBox(this);
    m_baseSheetComboBox->setObjectName("baseSheetComboBox");
    m_baseSheetComboBox->setToolTip(tr("The base sheet is shown as it is displayed, the other sheets are turned to it"));
    optionsLayout->addRow(tr("Base sheet:"), m_baseSheetComboBox);

    QHBoxLayout* fileLayout = new QHBoxLayout();
    m_fileNameEdit = new QLineEdit(fileName, this);
    m_fileNameEdit->setObjectName("fileNameEdit");
    QPushButton* browseButton = new QPushButton(tr("Browse..."), this);
    fileLayout->addWidget(m_fileNameEdit, 1);
    fileLayout->addWidget(browseButton);
    optionsLayout->addRow(tr("Save as:"), fileLayout);
    layout->addLayout(optionsLayout);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Stitch Sheets"));
    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &PDFSheetStitchDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttonBox);

    connect(browseButton, &QPushButton::clicked, this, [this]()
    {
        const QString selectedFileName = QFileDialog::getSaveFileName(this, tr("Save Stitched Sheets"), m_fileNameEdit->text(), tr("Portable Document (*.pdf)"));
        if (!selectedFileName.isEmpty())
        {
            m_fileNameEdit->setText(selectedFileName);
            m_confirmedFileName = getFileName();
        }
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this]()
    {
        updateBaseSheets();
        updateSummary();
    });
    connect(m_baseSheetComboBox, &QComboBox::currentIndexChanged, this, [this]()
    {
        if (m_baseSheetComboBox->currentIndex() >= 0)
        {
            m_preferredBasePage = m_baseSheetComboBox->currentData().toLongLong();
        }
    });
    connect(m_fileNameEdit, &QLineEdit::textChanged, this, &PDFSheetStitchDialog::updateSummary);

    updateBaseSheets();
    updateSummary();

    resize(680, 480);
    pdf::PDFWidgetUtils::scaleWidget(this, QSize(680, 480));
}

std::vector<pdf::PDFInteger> PDFSheetStitchDialog::getCheckedPages() const
{
    std::vector<pdf::PDFInteger> pages;
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        if (m_table->item(row, SheetColumn)->checkState() == Qt::Checked)
        {
            pages.push_back(row);
        }
    }
    return pages;
}

std::vector<pdf::PDFInteger> PDFSheetStitchDialog::getPages() const
{
    std::vector<pdf::PDFInteger> pages = getCheckedPages();
    const pdf::PDFInteger basePage = m_baseSheetComboBox->currentIndex() >= 0 ? m_baseSheetComboBox->currentData().toLongLong() : -1;
    auto it = std::find(pages.begin(), pages.end(), basePage);
    if (it != pages.end())
    {
        std::rotate(pages.begin(), it, it + 1);
    }
    return pages;
}

QStringList PDFSheetStitchDialog::getSheetNumbers() const
{
    QStringList numbers;
    for (const pdf::PDFInteger pageIndex : getPages())
    {
        numbers << m_table->item(int(pageIndex), NumberColumn)->text().trimmed();
    }
    return numbers;
}

QString PDFSheetStitchDialog::getFileName() const
{
    return m_fileNameEdit->text().trimmed();
}

void PDFSheetStitchDialog::accept()
{
    if (getCheckedPages().size() < 2)
    {
        QMessageBox::warning(this, windowTitle(), tr("Check at least two sheets."));
        return;
    }

    const QString fileName = getFileName();
    if (fileName.isEmpty())
    {
        QMessageBox::warning(this, windowTitle(), tr("Choose the file of the stitched sheets."));
        return;
    }

    if (!m_sourceFileName.isEmpty() && QFileInfo(fileName).absoluteFilePath().compare(QFileInfo(m_sourceFileName).absoluteFilePath(), Qt::CaseInsensitive) == 0)
    {
        QMessageBox::warning(this, windowTitle(), tr("The stitched sheets can't be written over the plan set. Choose another file."));
        return;
    }

    if (m_outputFileCheck && !m_outputFileCheck(fileName, fileName == m_confirmedFileName, this))
    {
        return;
    }

    QDialog::accept();
}

void PDFSheetStitchDialog::onPickMatchlinesClicked()
{
    // The selected sheet and the next checked sheet are shown first
    const std::vector<pdf::PDFInteger> pages = getCheckedPages();
    pdf::PDFInteger pageA = m_table->currentRow() >= 0 ? m_table->currentRow() : (!pages.empty() ? pages.front() : 0);
    pdf::PDFInteger pageB = pageA + 1 < m_table->rowCount() ? pageA + 1 : 0;
    for (const pdf::PDFInteger pageIndex : pages)
    {
        if (pageIndex != pageA)
        {
            pageB = pageIndex;
            break;
        }
    }

    PDFSheetStitchPickDialog dialog(m_sheetNames, m_provider, m_pickedJoins, pageA, pageB, this);
    if (dialog.exec() == QDialog::Accepted)
    {
        setPickedJoins(dialog.getJoins());
    }
}

void PDFSheetStitchDialog::setPickedJoins(const std::vector<pdf::PDFSheetStitch::LineJoin>& joins)
{
    m_pickedJoins = joins;

    {
        QSignalBlocker blocker(m_table);
        for (const pdf::PDFSheetStitch::LineJoin& join : m_pickedJoins)
        {
            for (const pdf::PDFInteger pageIndex : { join.pageA, join.pageB })
            {
                if (pageIndex >= 0 && pageIndex < m_table->rowCount())
                {
                    m_table->item(int(pageIndex), SheetColumn)->setCheckState(Qt::Checked);
                }
            }
        }
        updateNotes();
    }

    updateBaseSheets();
    updateSummary();
}

void PDFSheetStitchDialog::updateNotes()
{
    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        QStringList texts = row < int(m_notes.size()) ? m_notes[row] : QStringList();
        for (const pdf::PDFSheetStitch::LineJoin& join : m_pickedJoins)
        {
            if (join.pageA == row || join.pageB == row)
            {
                const pdf::PDFInteger otherPage = join.pageA == row ? join.pageB : join.pageA;
                texts << tr("%1 (picked)").arg(otherPage >= 0 && otherPage < m_sheetNames.size() ? m_sheetNames[otherPage] : QString());
            }
        }
        m_table->item(row, NotesColumn)->setText(texts.join(QStringLiteral(", ")));
    }
}

void PDFSheetStitchDialog::updateBaseSheets()
{
    const pdf::PDFInteger preferredBasePage = m_preferredBasePage;
    const std::vector<pdf::PDFInteger> pages = getCheckedPages();

    QSignalBlocker blocker(m_baseSheetComboBox);
    m_baseSheetComboBox->clear();
    for (const pdf::PDFInteger pageIndex : pages)
    {
        m_baseSheetComboBox->addItem(m_table->item(int(pageIndex), SheetColumn)->text(), QVariant::fromValue<qlonglong>(pageIndex));
    }

    const int index = m_baseSheetComboBox->findData(QVariant::fromValue<qlonglong>(preferredBasePage));
    m_baseSheetComboBox->setCurrentIndex(index >= 0 ? index : (pages.empty() ? -1 : 0));
}

void PDFSheetStitchDialog::updateSummary()
{
    const size_t count = getCheckedPages().size();
    QString text;
    if (count < 2)
    {
        text = tr("Check at least two sheets, which are joined by matchlines.");
    }
    else
    {
        text = tr("%1 sheets will be stitched.").arg(count);
        if (!m_pickedJoins.empty())
        {
            text += QChar(' ') + tr("%n joins by picked matchlines.", nullptr, int(m_pickedJoins.size()));
        }
    }
    m_summaryLabel->setText(text);
    m_buttonBox->button(QDialogButtonBox::Ok)->setEnabled(count >= 2 && !getFileName().isEmpty());
}

}   // namespace pdfviewer
