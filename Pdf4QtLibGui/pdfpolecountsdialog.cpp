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


#include "pdfpolecountsdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QHeaderView>
#include <QListWidget>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QDialogButtonBox>

namespace pdfviewer
{

PDFPoleCountsDialog::PDFPoleCountsDialog(const pdf::PDFPoleCounts& counts, QWidget* parent) :
    BaseClass(parent)
{
    setWindowTitle(tr("Poles, Bases and Heads"));

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("poleCountsSummaryLabel");
    m_summaryLabel->setWordWrap(true);
    if (counts.isEmpty())
    {
        m_summaryLabel->setText(tr("The takeoff has no poles and no fixture heads. Poles are the count items with the property Poles "
                                   "(the pole items of the starter library), heads are the items with the property Heads and the fixture count markers."));
    }
    else
    {
        QString text = tr("%1 poles, %2 bases, %3 heads.").arg(pdf::PDFMarkupsList::formatValue(counts.poles),
                                                                pdf::PDFMarkupsList::formatValue(counts.bases),
                                                                pdf::PDFMarkupsList::formatValue(counts.poleHeads + counts.fixtureHeads - counts.headsAtPoles));
        if (counts.polesWithMarkedHeads > 0)
        {
            text += QLatin1Char(' ') + tr("Heads marked at %n pole(s) are counted with their pole.", nullptr, counts.polesWithMarkedHeads);
        }
        text += QLatin1Char(' ') + tr("Set Heads of a twin-arm pole to 2 - it is the usual mistake against the fixture schedule.");
        m_summaryLabel->setText(text);
    }

    const std::vector<QStringList> table = counts.createTable();
    m_table = new QTableWidget(this);
    m_table->setObjectName("poleCountsTable");
    m_table->setColumnCount(int(table.front().size()));
    m_table->setHorizontalHeaderLabels(table.front());
    m_table->setRowCount(int(table.size()) - 1);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int row = 1; row < int(table.size()); ++row)
    {
        for (int column = 0; column < table[row].size(); ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(table[row][column]);
            if (column > 0)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            if (row + 1 == int(table.size()))
            {
                QFont font = item->font();
                font.setBold(true);
                item->setFont(font);
            }
            m_table->setItem(row - 1, column, item);
        }
    }

    m_issuesList = new QListWidget(this);
    m_issuesList->setObjectName("poleCountsIssuesList");
    m_issuesList->setWordWrap(true);
    for (const pdf::PDFPoleCountIssue& issue : counts.issues)
    {
        const QString text = issue.sheet.isEmpty() ? issue.message : tr("%1: %2").arg(issue.sheet, issue.message);
        m_issuesList->addItem(text);
    }
    if (counts.issues.empty())
    {
        m_issuesList->addItem(tr("No problems found."));
    }

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(m_summaryLabel);
    layout->addWidget(m_table, 2);
    layout->addWidget(new QLabel(tr("Problems:"), this));
    layout->addWidget(m_issuesList, 1);
    layout->addWidget(buttonBox);

    setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(640, 480)));
}

PDFPoleCountsDialog::~PDFPoleCountsDialog()
{

}

PDFCircuitSizingDialog::PDFCircuitSizingDialog(const pdf::PDFCircuitSizings& sizings, const pdf::PDFWireSizingSettings& settings, QWidget* parent) :
    BaseClass(parent)
{
    setWindowTitle(tr("Circuits and Wire Sizes"));

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("circuitSizingSummaryLabel");
    m_summaryLabel->setWordWrap(true);
    if (sizings.empty())
    {
        m_summaryLabel->setText(tr("The takeoff has no conduit / wire runs. Draw the circuits with a run item (Panel and Circuit are its properties), the fixtures touched by a run are its load."));
    }
    else
    {
        m_summaryLabel->setText(tr("%1 V, %2, %3 conductors, voltage drop up to %4 %, wire from %5 to %6. The load of a circuit is the property Load (A) of its runs, "
                                   "otherwise %7 W for each fixture. The whole load is taken at the end of the run, which is on the safe side. "
                                   "The wire also has to carry 125 % of the load (ampacity at 75 C, without corrections for heat or more than three conductors in a conduit). "
                                   "The settings are in the price library (Quote && Small Jobs).")
                                .arg(pdf::PDFMarkupsList::formatValue(settings.voltage),
                                     settings.phases == 3 ? tr("three phases") : tr("one phase"),
                                     settings.aluminum ? tr("aluminum") : tr("copper"),
                                     pdf::PDFMarkupsList::formatValue(settings.maxDropPercent),
                                     settings.smallestSize,
                                     settings.largestSize,
                                     pdf::PDFMarkupsList::formatValue(settings.wattsPerFixture)));
    }

    const std::vector<QStringList> table = pdf::PDFVoltageDrop::createTable(sizings);
    m_table = new QTableWidget(this);
    m_table->setObjectName("circuitSizingTable");
    m_table->setColumnCount(int(table.front().size()));
    m_table->setHorizontalHeaderLabels(table.front());
    m_table->setRowCount(int(table.size()) - 1);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    for (int row = 1; row < int(table.size()); ++row)
    {
        const bool warning = !sizings[row - 1].warning.isEmpty();
        for (int column = 0; column < table[row].size(); ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(table[row][column]);
            if (column > 1)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            if (warning)
            {
                item->setForeground(QColor(200, 0, 0));
                item->setToolTip(sizings[row - 1].warning);
            }
            m_table->setItem(row - 1, column, item);
        }
    }

    m_issuesList = new QListWidget(this);
    m_issuesList->setObjectName("circuitSizingIssuesList");
    m_issuesList->setWordWrap(true);
    const QStringList warnings = pdf::PDFVoltageDrop::getWarnings(sizings);
    m_issuesList->addItems(warnings);
    if (warnings.isEmpty())
    {
        m_issuesList->addItem(tr("No problems found."));
    }

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(m_summaryLabel);
    layout->addWidget(m_table, 2);
    layout->addWidget(new QLabel(tr("Problems:"), this));
    layout->addWidget(m_issuesList, 1);
    layout->addWidget(buttonBox);

    setMinimumSize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(760, 480)));
}

PDFCircuitSizingDialog::~PDFCircuitSizingDialog()
{

}

}   // namespace pdfviewer
