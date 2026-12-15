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

#include "autoscaledialog.h"

#include "pdfwidgetutils.h"

#include <QComboBox>
#include <algorithm>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace pdfplugin
{

AutoScaleDialog::AutoScaleDialog(QWidget* parent, std::vector<Sheet> sheets) :
    QDialog(parent),
    m_sheets(std::move(sheets))
{
    setWindowTitle(tr("Auto Scale"));

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* descriptionLabel = new QLabel(tr("Scales read from the text of the sheets (scale notes like SCALE: 1\" = 30'-0\" and graphic scale bars). "
                                             "Choose the scale of each sheet, or keep its current scale. Sheets without a scale need a calibration."), this);
    descriptionLabel->setWordWrap(true);
    layout->addWidget(descriptionLabel);

    m_table = new QTableWidget(int(m_sheets.size()), ColumnCount, this);
    m_table->setObjectName("autoScaleTable");
    m_table->setHorizontalHeaderLabels({ tr("Sheet"), tr("Found on the Sheet"), tr("Scale"), tr("Current Scale"), tr("Status") });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(m_table);

    const QColor warningColor(192, 0, 0);

    for (int row = 0; row < int(m_sheets.size()); ++row)
    {
        const Sheet& sheet = m_sheets[row];
        const pdf::PDFSheetScale::SheetScale& sheetScale = sheet.scale;
        const pdf::PDFSheetScale::Note* proposed = sheetScale.getProposedNote();

        const QString sheetText = sheet.name.isEmpty() ? tr("Page %1").arg(sheet.pageIndex + 1) : tr("%1 (page %2)").arg(sheet.name).arg(sheet.pageIndex + 1);
        m_table->setItem(row, SheetColumn, new QTableWidgetItem(sheetText));

        // Texts of the notes of the sheet, the proposed one first
        QStringList foundTexts;
        if (proposed)
        {
            foundTexts << proposed->text;
        }
        for (const pdf::PDFSheetScale::Note& note : sheetScale.notes)
        {
            if (!foundTexts.contains(note.text))
            {
                foundTexts << note.text;
            }
        }
        QTableWidgetItem* foundItem = new QTableWidgetItem(foundTexts.join(QLatin1String("; ")));
        foundItem->setToolTip(foundTexts.join(QChar('\n')));
        m_table->setItem(row, FoundColumn, foundItem);

        // Choices: keep the current scale, the proposed scale, other scales of the sheet
        QComboBox* comboBox = new QComboBox(m_table);
        comboBox->setObjectName("autoScaleComboBox");
        comboBox->addItem(tr("Keep current scale"), -1);

        std::vector<pdf::PDFReal> ratios;
        std::vector<size_t> choices;
        if (sheetScale.proposed)
        {
            choices.push_back(*sheetScale.proposed);
        }
        for (size_t i = 0; i < sheetScale.notes.size(); ++i)
        {
            choices.push_back(i);
        }
        for (size_t index : choices)
        {
            const pdf::PDFSheetScale::Note& note = sheetScale.notes[index];
            const pdf::PDFReal ratio = note.getRatio();
            if (!note.isValid() || note.isVertical ||
                std::any_of(ratios.cbegin(), ratios.cend(), [ratio](pdf::PDFReal value) { return pdf::PDFSheetScale::isSameRatio(value, ratio); }))
            {
                continue;
            }
            ratios.push_back(ratio);
            comboBox->addItem(createScale(note).getRatioText(), int(index));
        }

        const bool isSameAsCurrent = proposed && sheet.isCurrentScaleSet && sheet.currentScale.isValid() &&
                                     pdf::PDFSheetScale::isSameRatio(proposed->getRatio(), sheet.currentScale.getScaleFactor());

        // Status of the sheet
        QStringList status;
        bool isWarning = false;
        if (!proposed)
        {
            if (sheet.hasDrawingScale)
            {
                status << tr("The drawing defines its scale");
            }
            else if (sheetScale.isNotToScale)
            {
                status << tr("Not to scale");
                isWarning = true;
            }
            else
            {
                status << tr("No scale found, calibrate this sheet");
                isWarning = true;
            }
        }
        else
        {
            if (isSameAsCurrent)
            {
                status << tr("Already set");
            }
            else if (sheet.hasDrawingScale)
            {
                status << tr("The drawing defines its scale, the note differs");
                isWarning = true;
            }

            if (proposed->kind == pdf::PDFSheetScale::Kind::ScaleBar)
            {
                status << tr("Measured from the scale bar, check it");
            }
            else if (sheetScale.isConfirmedByScaleBar)
            {
                status << tr("Confirmed by the scale bar");
            }

            if (sheetScale.hasMoreScales)
            {
                status << tr("More scales on the sheet, use Scale Region for the details");
            }
        }

        // The proposed scale is selected, unless the sheet has it already, or the drawing
        // defines its own scale (CAD viewports are exact)
        comboBox->setCurrentIndex((comboBox->count() > 1 && !isSameAsCurrent && !sheet.hasDrawingScale) ? 1 : 0);
        comboBox->setEnabled(comboBox->count() > 1);
        connect(comboBox, &QComboBox::currentIndexChanged, this, &AutoScaleDialog::updateSummary);
        m_table->setCellWidget(row, ScaleColumn, comboBox);

        m_table->setItem(row, CurrentColumn, new QTableWidgetItem(sheet.isCurrentScaleSet ? sheet.currentScale.getDisplayName() : tr("Not set")));

        QTableWidgetItem* statusItem = new QTableWidgetItem(status.join(QLatin1String(". ")));
        if (isWarning)
        {
            statusItem->setForeground(warningColor);
        }
        m_table->setItem(row, StatusColumn, statusItem);
    }

    m_table->resizeColumnsToContents();
    m_table->setColumnWidth(FoundColumn, qMin(m_table->columnWidth(FoundColumn), pdf::PDFWidgetUtils::scaleDPI_x(this, 260)));

    connect(m_table, &QTableWidget::currentCellChanged, this, [this](int currentRow, int, int, int)
    {
        if (currentRow >= 0 && currentRow < int(m_sheets.size()))
        {
            Q_EMIT pageSelected(m_sheets[currentRow].pageIndex);
        }
    });

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("autoScaleSummaryLabel");
    m_summaryLabel->setWordWrap(true);
    layout->addWidget(m_summaryLabel);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttonBox->button(QDialogButtonBox::Ok)->setText(tr("&Apply Scales"));
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttonBox);

    updateSummary();

    pdf::PDFWidgetUtils::scaleWidget(this, QSize(900, 500));
    pdf::PDFWidgetUtils::style(this);
}

AutoScaleDialog::~AutoScaleDialog() = default;

QComboBox* AutoScaleDialog::getScaleComboBox(int row) const
{
    return qobject_cast<QComboBox*>(m_table->cellWidget(row, ScaleColumn));
}

DimensionScale AutoScaleDialog::createScale(const pdf::PDFSheetScale::Note& note)
{
    if (!note.isValid())
    {
        return DimensionScale();
    }

    return DimensionScale(note.paperValue, note.paperUnit, note.realValue, note.realUnit);
}

std::vector<std::pair<pdf::PDFInteger, DimensionScale>> AutoScaleDialog::getChosenScales() const
{
    std::vector<std::pair<pdf::PDFInteger, DimensionScale>> result;
    for (int row = 0; row < int(m_sheets.size()); ++row)
    {
        const QComboBox* comboBox = getScaleComboBox(row);
        const int noteIndex = comboBox ? comboBox->currentData().toInt() : -1;
        if (noteIndex >= 0 && noteIndex < int(m_sheets[row].scale.notes.size()))
        {
            result.emplace_back(m_sheets[row].pageIndex, createScale(m_sheets[row].scale.notes[noteIndex]));
        }
    }
    return result;
}

void AutoScaleDialog::updateSummary()
{
    int found = 0;
    int missing = 0;
    for (const Sheet& sheet : m_sheets)
    {
        if (sheet.scale.proposed)
        {
            ++found;
        }
        else if (!sheet.hasDrawingScale)
        {
            ++missing;
        }
    }

    QString text = tr("%n sheet(s) will get a new scale.", nullptr, int(getChosenScales().size()));
    text += QChar(' ') + tr("A scale was found on %n sheet(s).", nullptr, found);
    if (missing > 0)
    {
        text += QChar(' ') + tr("%n sheet(s) have no scale, calibrate them.", nullptr, missing);
    }
    m_summaryLabel->setText(text);
}

}   // namespace pdfplugin
