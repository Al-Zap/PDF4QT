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

#include "pdfpricetakeoffdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QComboBox>
#include <QBoxLayout>
#include <QPushButton>
#include <QHeaderView>
#include <QTableWidget>
#include <QDialogButtonBox>

#include <algorithm>
#include <map>
#include <numeric>

namespace pdfviewer
{

PDFPriceTakeoffDialog::PDFPriceTakeoffDialog(const pdf::PDFEstimateLibrary& library, const std::vector<Row>& rows, QWidget* parent, EstimateFunction estimateFunction) :
    BaseClass(parent),
    m_library(library),
    m_rows(rows),
    m_estimateFunction(std::move(estimateFunction)),
    m_table(new QTableWidget(this)),
    m_buttonBox(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(tr("Price Takeoff Rows"));
    setObjectName("PDFPriceTakeoffDialog");

    m_hintLabel = new QLabel(tr("These takeoff rows have no assembly in the price library, so they add nothing to the estimate. "
                                    "Pick the assembly that prices each row. The price library remembers the choice "
                                    "and asks you to confirm it when the next job has a row of the same name."), this);
    m_hintLabel->setWordWrap(true);

    m_table->setObjectName("priceTakeoffTable");
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({ tr("Takeoff"), tr("Quantity"), tr("Priced by Assembly"), tr("Unit Price") });
    m_table->setRowCount(int(m_rows.size()));
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColumnAssembly, QHeaderView::Stretch);

    for (int row = 0; row < int(m_rows.size()); ++row)
    {
        const Row& takeoffRow = m_rows[row];
        QTableWidgetItem* labelItem = new QTableWidgetItem(takeoffRow.label);
        labelItem->setToolTip(pdf::PDFMarkupsList::getKindName(takeoffRow.kind));
        m_table->setItem(row, ColumnTakeoff, labelItem);
        m_table->setItem(row, ColumnQuantity, new QTableWidgetItem(QString("%1 %2").arg(pdf::PDFMarkupsList::formatValue(takeoffRow.quantity), takeoffRow.unit).trimmed()));
        m_table->setItem(row, ColumnUnitPrice, new QTableWidgetItem());

        QComboBox* comboBox = new QComboBox(m_table);
        comboBox->addItem(tr("(no price)"), QString());

        std::vector<int> scores;
        const std::vector<const pdf::PDFAssembly*> assemblies = m_library.suggestAssemblies(takeoffRow.label, takeoffRow.kind, &scores);
        for (size_t i = 0; i < assemblies.size(); ++i)
        {
            if (i > 0 && scores[i - 1] > 0 && scores[i] == 0)
            {
                comboBox->insertSeparator(comboBox->count());
            }
            comboBox->addItem(assemblies[i]->name, assemblies[i]->id);
        }

        // The best match is preselected, when it shares a word with the label
        if (!assemblies.empty() && scores.front() > 0)
        {
            comboBox->setCurrentIndex(1);
        }

        if (assemblies.empty())
        {
            comboBox->setEnabled(false);
            comboBox->setToolTip(tr("The price library has no assembly priced per %1. Double-click the row in the estimate to create one.")
                                 .arg(takeoffRow.kind == pdf::PDFMarkupKind::Length ? tr("length") : (takeoffRow.kind == pdf::PDFMarkupKind::Area ? tr("area") : tr("count"))));
        }

        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(comboBox);
        m_table->setCellWidget(row, ColumnAssembly, comboBox);
        connect(comboBox, &QComboBox::currentIndexChanged, this, [this]() { updateUnitPrices(); });
    }
    updateUnitPrices();

    m_table->resizeColumnToContents(ColumnTakeoff);
    m_table->resizeColumnToContents(ColumnQuantity);
    m_table->setColumnWidth(ColumnUnitPrice, pdf::PDFWidgetUtils::scaleDPI_x(this, 110));

    m_buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Price Rows"));
    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(m_hintLabel);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_buttonBox);

    pdf::PDFWidgetUtils::style(this);
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(760, 420)));
}

PDFPriceTakeoffDialog::~PDFPriceTakeoffDialog() = default;

std::vector<PDFPriceTakeoffDialog::Row> PDFPriceTakeoffDialog::getUnpricedRows(const pdf::PDFEstimate& estimate)
{
    std::vector<Row> rows;
    for (const pdf::PDFEstimateLine& line : estimate.lines)
    {
        if (line.priced || !line.assemblyId.isEmpty() || line.takeoffLabel.trimmed().isEmpty())
        {
            continue;
        }

        auto it = std::find_if(rows.begin(), rows.end(), [&line](const Row& row)
        {
            return row.kind == line.kind && row.unit == line.takeoffUnit && row.label.compare(line.takeoffLabel.trimmed(), Qt::CaseInsensitive) == 0;
        });

        if (it != rows.end())
        {
            it->quantity += line.takeoffQuantity;
        }
        else
        {
            rows.push_back({ line.takeoffLabel.trimmed(), line.kind, line.takeoffQuantity, line.takeoffUnit });
        }
    }
    return rows;
}

PDFPriceTakeoffDialog::Row PDFPriceTakeoffDialog::getRow(const pdf::PDFEstimate& estimate, const pdf::PDFEstimateLine& estimateLine)
{
    // Each cost line of the row has the whole quantity of the row in its space
    std::map<QString, pdf::PDFReal> quantities;
    for (const pdf::PDFEstimateLine& line : estimate.lines)
    {
        if (line.kind == estimateLine.kind && line.takeoffUnit == estimateLine.takeoffUnit && line.takeoffLabel.trimmed().compare(estimateLine.takeoffLabel.trimmed(), Qt::CaseInsensitive) == 0)
        {
            quantities[line.space] = line.takeoffQuantity;
        }
    }
    const pdf::PDFReal quantity = std::accumulate(quantities.cbegin(), quantities.cend(), pdf::PDFReal(0.0), [](pdf::PDFReal sum, const auto& value) { return sum + value.second; });
    return { estimateLine.takeoffLabel.trimmed(), estimateLine.kind, quantity, estimateLine.takeoffUnit };
}

void PDFPriceTakeoffDialog::setTexts(const QString& hint, const QString& buttonText)
{
    m_hintLabel->setText(hint);
    m_buttonBox->button(QDialogButtonBox::Ok)->setText(buttonText);
}

pdf::PDFEstimateLibrary PDFPriceTakeoffDialog::getLibrary() const
{
    pdf::PDFEstimateLibrary library = m_library;
    for (int row = 0; row < int(m_rows.size()); ++row)
    {
        const QString assemblyId = getAssembly(row);
        if (!assemblyId.isEmpty())
        {
            library.addAlias(assemblyId, m_rows[row].label);
        }
    }
    return library;
}

int PDFPriceTakeoffDialog::getPricedRowCount() const
{
    int count = 0;
    for (int row = 0; row < int(m_rows.size()); ++row)
    {
        if (!getAssembly(row).isEmpty())
        {
            ++count;
        }
    }
    return count;
}

QComboBox* PDFPriceTakeoffDialog::getComboBox(int row) const
{
    return qobject_cast<QComboBox*>(m_table->cellWidget(row, ColumnAssembly));
}

void PDFPriceTakeoffDialog::setAssembly(int row, const QString& assemblyId)
{
    if (QComboBox* comboBox = getComboBox(row))
    {
        int index = comboBox->findData(assemblyId);
        const pdf::PDFAssembly* assembly = m_library.findAssembly(assemblyId);
        if (index < 0 && assembly)
        {
            index = comboBox->count();
            comboBox->addItem(assembly->name, assembly->id);
            comboBox->setEnabled(true);
        }
        comboBox->setCurrentIndex(index >= 0 ? index : 0);
    }
}

QString PDFPriceTakeoffDialog::getAssembly(int row) const
{
    QComboBox* comboBox = getComboBox(row);
    return comboBox ? comboBox->currentData().toString() : QString();
}

void PDFPriceTakeoffDialog::updateUnitPrices()
{
    pdf::PDFEstimate estimate;
    if (m_estimateFunction && getPricedRowCount() > 0)
    {
        estimate = m_estimateFunction(getLibrary());
    }

    for (int row = 0; row < int(m_rows.size()); ++row)
    {
        QTableWidgetItem* item = m_table->item(row, ColumnUnitPrice);
        const pdf::PDFAssembly* assembly = m_library.findAssembly(getAssembly(row));
        if (!assembly)
        {
            item->setText(QString());
            continue;
        }

        // The takeoff row of each space has the quantity in all of its lines
        pdf::PDFReal total = 0.0;
        std::map<QString, pdf::PDFReal> quantities;
        for (const pdf::PDFEstimateLine& line : estimate.lines)
        {
            if (line.priced && line.assemblyId == assembly->id && line.kind == m_rows[row].kind && line.takeoffLabel.trimmed().compare(m_rows[row].label, Qt::CaseInsensitive) == 0)
            {
                total += line.total;
                quantities[line.space] = line.takeoffQuantity;
            }
        }
        const pdf::PDFReal quantity = std::accumulate(quantities.cbegin(), quantities.cend(), pdf::PDFReal(0.0), [](pdf::PDFReal sum, const auto& value) { return sum + value.second; });

        if (quantity > 0.0)
        {
            item->setText(tr("%1 / %2").arg(pdf::PDFEstimator::formatCurrency(total / quantity), pdf::PDFEstimator::getAssemblyUnit(*assembly)));
        }
        else
        {
            item->setText(pdf::PDFEstimator::formatUnitPrice(m_library, *assembly));
        }
    }
}

}   // namespace pdfviewer
