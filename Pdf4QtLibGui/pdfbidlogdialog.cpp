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

#include "pdfbidlogdialog.h"
#include "pdfestimate.h"
#include "pdfmarkupslist.h"
#include "pdfpricelist.h"
#include "pdfutils.h"
#include "pdfwidgetutils.h"

#include <QDir>
#include <QLabel>
#include <QLocale>
#include <QComboBox>
#include <QFileInfo>
#include <QSaveFile>
#include <QBoxLayout>
#include <QFileDialog>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QDialogButtonBox>

#include <cmath>

namespace pdfviewer
{

/// Helper functions of the dialog of the bid log
class PDFBidLogDialogHelper
{
public:
    PDFBidLogDialogHelper() = delete;

    /// Reads a date typed by the user (1/5/2027, 2027-01-05, Jan 5, 2027; a date without the year is of
    /// this year, or of the next year, when the day has passed more than half a year ago)
    static QDate parseDate(const QString& text, const QDate& today)
    {
        const QString value = text.trimmed();
        QDate date = pdf::PDFPriceListImport::parseDate(value);
        if (date.isValid())
        {
            return date;
        }

        const QLocale locale;
        for (QLocale::FormatType format : { QLocale::ShortFormat, QLocale::LongFormat })
        {
            date = locale.toDate(value, format);
            if (date.isValid())
            {
                if (date.year() < 100)
                {
                    date = date.addYears(2000);
                }
                else if (date.year() < 1970)
                {
                    date = date.addYears(100);
                }
                return date;
            }
        }

        // Month and day only
        const QLocale englishLocale(QLocale::English, QLocale::UnitedStates);
        for (const char* format : { "M/d", "M-d", "MMM d", "MMMM d" })
        {
            date = englishLocale.toDate(value, QLatin1String(format));
            if (date.isValid())
            {
                date = QDate(today.year(), date.month(), date.day());
                if (date.isValid() && date.daysTo(today) > 182)
                {
                    date = date.addYears(1);
                }
                return date;
            }
        }

        return QDate();
    }

    /// Reads an amount of money ($12,500.00, 12500)
    static bool parseAmount(const QString& text, pdf::PDFReal& amount)
    {
        QString value = text.trimmed();
        const QString currencySymbol = QLocale().currencySymbol();
        value.remove(QLatin1Char('$'));
        if (!currencySymbol.isEmpty())
        {
            value.remove(currencySymbol);
        }
        value = value.trimmed();
        if (value.isEmpty())
        {
            amount = 0.0;
            return true;
        }

        pdf::PDFReal number = 0.0;
        if (!pdf::PDFStringUtils::parseNumber(value, number) || !std::isfinite(number) || number < 0.0)
        {
            return false;
        }
        amount = number;
        return true;
    }
};

PDFBidLogDialog::PDFBidLogDialog(const pdf::PDFBidLog& log, QWidget* parent, const QDate& today) :
    BaseClass(parent),
    m_log(log),
    m_today(today),
    m_filterComboBox(new QComboBox(this)),
    m_yearComboBox(new QComboBox(this)),
    m_table(new QTableWidget(this)),
    m_summaryLabel(new QLabel(this)),
    m_addButton(new QPushButton(tr("Add Bid"), this)),
    m_removeButton(new QPushButton(tr("Remove"), this)),
    m_openJobButton(new QPushButton(tr("Open Job"), this)),
    m_exportButton(new QPushButton(tr("Export CSV..."), this))
{
    setWindowTitle(tr("Bid Log"));
    setObjectName("PDFBidLogDialog");

    QLabel* hintLabel = new QLabel(tr("Every job saved in the estimator is listed here with its due date and the amount of its bid. "
                                      "Pick the status of a bid in its row, when the quote is sent and when the job is won or lost. "
                                      "The other cells are changed by typing; Add Bid adds a bid priced elsewhere."), this);
    hintLabel->setWordWrap(true);

    m_filterComboBox->setObjectName("filterComboBox");
    m_filterComboBox->addItem(tr("Open bids"), int(Filter::Open));
    m_filterComboBox->addItem(tr("All bids"), int(Filter::All));
    m_filterComboBox->addItem(tr("Won"), int(Filter::Won));
    m_filterComboBox->addItem(tr("Lost"), int(Filter::Lost));

    m_yearComboBox->setObjectName("yearComboBox");
    m_yearComboBox->addItem(tr("All years"), 0);
    for (int year : m_log.getYears())
    {
        m_yearComboBox->addItem(QString::number(year), year);
    }
    m_yearComboBox->setToolTip(tr("Bids of the year (by their due date)"));

    QHBoxLayout* filterLayout = new QHBoxLayout();
    filterLayout->addWidget(new QLabel(tr("Show:"), this));
    filterLayout->addWidget(m_filterComboBox);
    filterLayout->addWidget(m_yearComboBox);
    filterLayout->addStretch(1);

    m_table->setObjectName("bidLogTable");
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({ tr("Project"), tr("Client"), tr("Due"), tr("Amount"), tr("Status"), tr("Sent"), tr("Decided"), tr("Notes") });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColumnProject, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ColumnNotes, QHeaderView::Stretch);

    m_summaryLabel->setObjectName("summaryLabel");
    m_summaryLabel->setWordWrap(true);

    m_addButton->setObjectName("addButton");
    m_addButton->setToolTip(tr("Add a bid, which was not priced in the estimator"));
    m_removeButton->setObjectName("removeButton");
    m_removeButton->setToolTip(tr("Remove the bid from the log (the job and its files are not touched)"));
    m_openJobButton->setObjectName("openJobButton");
    m_openJobButton->setToolTip(tr("Open the job of the selected bid in the estimator"));
    m_exportButton->setObjectName("exportButton");
    m_exportButton->setToolTip(tr("Write the log into a CSV file for a spreadsheet"));

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttonBox->addButton(m_openJobButton, QDialogButtonBox::ActionRole);
    buttonBox->addButton(m_addButton, QDialogButtonBox::ActionRole);
    buttonBox->addButton(m_removeButton, QDialogButtonBox::ActionRole);
    buttonBox->addButton(m_exportButton, QDialogButtonBox::ActionRole);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_addButton, &QPushButton::clicked, this, &PDFBidLogDialog::addBid);
    connect(m_removeButton, &QPushButton::clicked, this, &PDFBidLogDialog::removeSelectedBid);
    connect(m_openJobButton, &QPushButton::clicked, this, &PDFBidLogDialog::onOpenJobClicked);
    connect(m_exportButton, &QPushButton::clicked, this, &PDFBidLogDialog::onExportClicked);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(hintLabel);
    layout->addLayout(filterLayout);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summaryLabel);
    layout->addWidget(buttonBox);

    // Without open bids there is nothing to see in the default view
    const pdf::PDFBidLogSummary summary = m_log.getSummary();
    if (summary.estimatingCount + summary.sentCount == 0 && !m_log.entries.empty())
    {
        m_filterComboBox->setCurrentIndex(m_filterComboBox->findData(int(Filter::All)));
    }

    fillTable();

    connect(m_filterComboBox, &QComboBox::currentIndexChanged, this, &PDFBidLogDialog::fillTable);
    connect(m_yearComboBox, &QComboBox::currentIndexChanged, this, &PDFBidLogDialog::fillTable);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) { onItemChanged(item->row(), item->column()); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &PDFBidLogDialog::updateButtons);

    pdf::PDFWidgetUtils::style(this);
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(1040, 520)));
}

PDFBidLogDialog::~PDFBidLogDialog() = default;

QString PDFBidLogDialog::formatDate(const QDate& date) const
{
    return date.isValid() ? QLocale().toString(date, QLocale::ShortFormat) : QString();
}

void PDFBidLogDialog::setFilter(Filter filter)
{
    m_filterComboBox->setCurrentIndex(m_filterComboBox->findData(int(filter)));
}

PDFBidLogDialog::Filter PDFBidLogDialog::getFilter() const
{
    return Filter(m_filterComboBox->currentData().toInt());
}

QString PDFBidLogDialog::getEntryId(int row) const
{
    const QTableWidgetItem* item = m_table->item(row, ColumnProject);
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void PDFBidLogDialog::fillTable()
{
    const QString selectedId = getEntryId(m_table->currentRow());
    const Filter filter = getFilter();
    const int year = m_yearComboBox->currentData().toInt();

    m_isUpdating = true;
    m_table->clearContents();
    m_table->setRowCount(0);

    int selectedRow = -1;
    for (const pdf::PDFBidLogEntry* entry : m_log.getSortedEntries())
    {
        const bool isListed = (filter == Filter::All) ||
                              (filter == Filter::Open && entry->isOpen()) ||
                              (filter == Filter::Won && entry->status == pdf::PDFBidStatus::Won) ||
                              (filter == Filter::Lost && entry->status == pdf::PDFBidStatus::Lost);
        if (!isListed || (year != 0 && pdf::PDFBidLog::getYear(*entry) != year))
        {
            continue;
        }

        const int row = m_table->rowCount();
        m_table->insertRow(row);
        if (entry->id == selectedId)
        {
            selectedRow = row;
        }

        QTableWidgetItem* projectItem = new QTableWidgetItem(entry->project);
        projectItem->setData(Qt::UserRole, entry->id);
        projectItem->setToolTip(entry->jobFile.isEmpty() ? tr("A bid added by hand (no job of the estimator)") : tr("Job: %1").arg(QDir::toNativeSeparators(entry->jobFile)));
        m_table->setItem(row, ColumnProject, projectItem);
        m_table->setItem(row, ColumnClient, new QTableWidgetItem(entry->client));

        // Due date with the days left of a bid being prepared
        QString dueText = formatDate(entry->dueDate);
        const QString dueNote = pdf::PDFBidLog::getDueText(*entry, m_today);
        if (!dueNote.isEmpty())
        {
            dueText = tr("%1 (%2)").arg(dueText, dueNote);
        }
        QTableWidgetItem* dueItem = new QTableWidgetItem(dueText);
        dueItem->setToolTip(tr("Date the bid is due. Type a date such as 1/15/2027."));
        int daysToDue = 0;
        if (entry->status == pdf::PDFBidStatus::Estimating && entry->getDaysToDue(m_today, daysToDue))
        {
            if (daysToDue < 0)
            {
                dueItem->setForeground(QColor(192, 0, 0));
            }
            if (daysToDue <= pdf::PDFBidLog::DUE_SOON_DAYS)
            {
                QFont font = dueItem->font();
                font.setBold(true);
                dueItem->setFont(font);
            }
        }
        m_table->setItem(row, ColumnDue, dueItem);

        QTableWidgetItem* amountItem = new QTableWidgetItem(entry->amount > 0.0 ? pdf::PDFEstimator::formatCurrency(entry->amount) : QString());
        amountItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (!entry->jobFile.isEmpty() && entry->isOpen())
        {
            amountItem->setToolTip(tr("Bid of the job, written when the job is saved in the estimator"));
        }
        m_table->setItem(row, ColumnAmount, amountItem);

        // The combo box is the status, the item below it sorts and exports
        m_table->setItem(row, ColumnStatus, new QTableWidgetItem());
        QComboBox* statusComboBox = new QComboBox(m_table);
        statusComboBox->setObjectName("statusComboBox");
        for (int i = 0; i < int(pdf::PDFBidStatus::LastStatus); ++i)
        {
            statusComboBox->addItem(pdf::PDFBidLog::getStatusName(pdf::PDFBidStatus(i)), i);
        }
        statusComboBox->setCurrentIndex(int(entry->status));
        const QString id = entry->id;
        connect(statusComboBox, &QComboBox::activated, this, [this, id](int index) { onStatusChanged(id, index); });
        m_table->setCellWidget(row, ColumnStatus, statusComboBox);

        m_table->setItem(row, ColumnSent, new QTableWidgetItem(formatDate(entry->sentDate)));
        m_table->setItem(row, ColumnDecided, new QTableWidgetItem(formatDate(entry->decidedDate)));
        m_table->setItem(row, ColumnNotes, new QTableWidgetItem(entry->notes));
    }

    for (int column : { ColumnClient, ColumnDue, ColumnAmount, ColumnStatus, ColumnSent, ColumnDecided })
    {
        m_table->resizeColumnToContents(column);
        m_table->setColumnWidth(column, qMax(m_table->columnWidth(column), pdf::PDFWidgetUtils::scaleDPI_x(this, 80)));
    }

    if (selectedRow >= 0)
    {
        m_table->setCurrentCell(selectedRow, ColumnProject);
    }
    else if (m_table->rowCount() > 0)
    {
        m_table->setCurrentCell(0, ColumnProject);
    }
    m_isUpdating = false;

    updateSummary();
    updateButtons();
}

void PDFBidLogDialog::updateSummary()
{
    const int year = m_yearComboBox->currentData().toInt();
    QString text = pdf::PDFBidLog::getSummaryText(m_log.getSummary(year));
    if (m_log.entries.empty())
    {
        text = tr("The log is empty. A job is added, when it is saved in the estimator.");
    }

    // Bids, which need attention now
    const std::vector<const pdf::PDFBidLogEntry*> dueSoon = m_log.getDueSoon(m_today);
    if (!dueSoon.empty())
    {
        QStringList names;
        for (const pdf::PDFBidLogEntry* entry : dueSoon)
        {
            names << tr("%1 (%2)").arg(entry->project, pdf::PDFBidLog::getDueText(*entry, m_today));
        }
        text += QStringLiteral("\n") + tr("Due soon: %1").arg(names.join(QStringLiteral(", ")));
    }

    m_summaryLabel->setText(text);
}

void PDFBidLogDialog::updateButtons()
{
    const pdf::PDFBidLogEntry* entry = m_log.findEntry(getEntryId(m_table->currentRow()));
    m_removeButton->setEnabled(entry != nullptr);
    m_openJobButton->setEnabled(entry && !entry->jobFile.isEmpty());
    m_exportButton->setEnabled(!m_log.entries.empty());
}

void PDFBidLogDialog::onItemChanged(int row, int column)
{
    if (m_isUpdating)
    {
        return;
    }

    pdf::PDFBidLogEntry* entry = m_log.findEntry(getEntryId(row));
    QTableWidgetItem* item = m_table->item(row, column);
    if (!entry || !item)
    {
        return;
    }

    const pdf::PDFBidLogEntry oldEntry = *entry;
    const QString text = item->text().trimmed();
    switch (column)
    {
        case ColumnProject:
            // A bid without a name can't be found again
            if (!text.isEmpty())
            {
                entry->project = text;
            }
            break;

        case ColumnClient:
            entry->client = text;
            break;

        case ColumnDue:
        case ColumnSent:
        case ColumnDecided:
        {
            QDate& date = column == ColumnDue ? entry->dueDate : (column == ColumnSent ? entry->sentDate : entry->decidedDate);
            if (text.isEmpty())
            {
                date = QDate();
            }
            else
            {
                // The text of the due date can carry the days left, "1/15/2027 (due in 3 days)"
                const QDate typedDate = PDFBidLogDialogHelper::parseDate(text.section(QLatin1Char('('), 0, 0), m_today);
                if (typedDate.isValid())
                {
                    date = typedDate;
                }
            }
            break;
        }

        case ColumnAmount:
        {
            pdf::PDFReal amount = 0.0;
            if (PDFBidLogDialogHelper::parseAmount(text, amount))
            {
                entry->amount = amount;
            }
            break;
        }

        case ColumnNotes:
            entry->notes = text;
            break;

        default:
            break;
    }

    m_isModified = m_isModified || !(*entry == oldEntry);

    // The cells are written as the log has them (a refused text returns to the old value);
    // the table is filled after the editor of the cell is closed
    QMetaObject::invokeMethod(this, &PDFBidLogDialog::fillTable, Qt::QueuedConnection);
}

void PDFBidLogDialog::onStatusChanged(const QString& id, int statusIndex)
{
    if (statusIndex < 0 || statusIndex >= int(pdf::PDFBidStatus::LastStatus))
    {
        return;
    }

    if (m_log.setStatus(id, pdf::PDFBidStatus(statusIndex), m_today))
    {
        m_isModified = true;

        // The combo box, which sent the signal, is deleted by the new table
        QMetaObject::invokeMethod(this, &PDFBidLogDialog::fillTable, Qt::QueuedConnection);
    }
}

void PDFBidLogDialog::addBid()
{
    pdf::PDFBidLogEntry entry;
    entry.project = tr("New bid");
    entry.updatedDate = m_today;
    const QString id = m_log.addEntry(entry);
    m_isModified = true;

    // The new bid is open, it is listed by the open and by all bids of all years
    if (getFilter() != Filter::Open && getFilter() != Filter::All)
    {
        setFilter(Filter::Open);
    }
    m_yearComboBox->setCurrentIndex(0);
    fillTable();

    for (int row = 0; row < m_table->rowCount(); ++row)
    {
        if (getEntryId(row) == id)
        {
            m_table->setCurrentCell(row, ColumnProject);
            m_table->editItem(m_table->item(row, ColumnProject));
            break;
        }
    }
}

void PDFBidLogDialog::removeSelectedBid()
{
    const pdf::PDFBidLogEntry* entry = m_log.findEntry(getEntryId(m_table->currentRow()));
    if (!entry)
    {
        return;
    }

    if (QMessageBox::question(this, tr("Bid Log"), tr("Remove the bid '%1' from the log? The job and its files are not touched.").arg(entry->project)) != QMessageBox::Yes)
    {
        return;
    }

    m_log.removeEntry(entry->id);
    m_isModified = true;
    fillTable();
}

void PDFBidLogDialog::onOpenJobClicked()
{
    const pdf::PDFBidLogEntry* entry = m_log.findEntry(getEntryId(m_table->currentRow()));
    if (!entry || entry->jobFile.isEmpty())
    {
        return;
    }

    if (!QFileInfo::exists(entry->jobFile))
    {
        QMessageBox::warning(this, tr("Bid Log"), tr("The job '%1' is no longer there.").arg(QDir::toNativeSeparators(entry->jobFile)));
        return;
    }

    m_jobFileToOpen = entry->jobFile;
    accept();
}

bool PDFBidLogDialog::exportCsv(const QString& fileName, QString* errorMessage) const
{
    // The byte order mark tells Excel, that the file is UTF-8
    const QByteArray data = QByteArray("\xEF\xBB\xBF") + pdf::PDFMarkupsList::createCsv(m_log.createTable()).toUtf8();
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }
        return false;
    }
    return true;
}

void PDFBidLogDialog::onExportClicked()
{
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Bid Log"), tr("Bid Log") + QStringLiteral(".csv"), tr("CSV files (*.csv)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!exportCsv(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Bid Log"), errorMessage);
    }
}

}   // namespace pdfviewer
