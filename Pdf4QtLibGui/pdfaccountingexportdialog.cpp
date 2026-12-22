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

#include "pdfaccountingexportdialog.h"
#include "pdfwidgetutils.h"

#include <QLabel>
#include <QLocale>
#include <QDateEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSettings>
#include <QFileInfo>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QDialogButtonBox>

namespace pdfviewer
{

PDFAccountingExportDialog::PDFAccountingExportDialog(const pdf::PDFWorksheetResult& result, const pdf::PDFWorksheetJob& job, QWidget* parent) :
    BaseClass(parent),
    m_result(result),
    m_job(job)
{
    setWindowTitle(tr("Export to Accounting"));

    m_formatComboBox = new QComboBox(this);
    m_formatComboBox->setObjectName("accountingFormatComboBox");
    for (int i = 0; i < int(pdf::PDFAccountingFormat::LastFormat); ++i)
    {
        m_formatComboBox->addItem(pdf::PDFAccountingExport::getFormatName(pdf::PDFAccountingFormat(i)), i);
    }

    m_descriptionLabel = new QLabel(this);
    m_descriptionLabel->setObjectName("accountingDescriptionLabel");
    m_descriptionLabel->setWordWrap(true);

    m_customerEdit = new QLineEdit(this);
    m_customerEdit->setObjectName("accountingCustomerEdit");
    m_customerEdit->setPlaceholderText(pdf::PDFAccountingExport::getCustomer(job, pdf::PDFAccountingExportSettings()));
    m_customerEdit->setToolTip(tr("Customer (job) of the estimate in the accounting program - the client of the job when empty"));

    m_numberEdit = new QLineEdit(this);
    m_numberEdit->setObjectName("accountingNumberEdit");

    m_dateEdit = new QDateEdit(QDate::currentDate(), this);
    m_dateEdit->setObjectName("accountingDateEdit");
    m_dateEdit->setCalendarPopup(true);

    m_incomeAccountEdit = new QLineEdit(this);
    m_incomeAccountEdit->setObjectName("accountingIncomeAccountEdit");
    m_incomeAccountEdit->setToolTip(tr("Income account of the items (must exist in the chart of accounts)"));

    m_expenseAccountEdit = new QLineEdit(this);
    m_expenseAccountEdit->setObjectName("accountingExpenseAccountEdit");
    m_expenseAccountEdit->setToolTip(tr("Expense (cost of goods sold) account of the items"));

    m_costCodeEdit = new QLineEdit(this);
    m_costCodeEdit->setObjectName("accountingCostCodeEdit");
    m_costCodeEdit->setPlaceholderText(tr("Phase, otherwise the takeoff item"));
    m_costCodeEdit->setToolTip(tr("Cost code of all lines, for example 16 - Electrical. When empty, the phase of the line or its takeoff item is the cost code."));

    m_markupsAsLinesCheckBox = new QCheckBox(tr("Markups, tax, contingency and bond as separate lines (lines at cost)"), this);
    m_markupsAsLinesCheckBox->setObjectName("accountingMarkupsAsLinesCheckBox");
    m_markupsAsLinesCheckBox->setToolTip(tr("When unchecked, the markups are spread into the prices of the lines, so the customer sees the selling prices"));

    m_previewTable = new QTableWidget(0, 5, this);
    m_previewTable->setObjectName("accountingPreviewTable");
    m_previewTable->setHorizontalHeaderLabels({ tr("Item"), tr("Description"), tr("Quantity"), tr("Unit Price"), tr("Amount") });
    m_previewTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_previewTable->verticalHeader()->hide();
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setSelectionMode(QAbstractItemView::NoSelection);

    m_totalLabel = new QLabel(this);
    m_totalLabel->setObjectName("accountingTotalLabel");

    QFormLayout* formLayout = new QFormLayout();
    formLayout->addRow(tr("Export to:"), m_formatComboBox);
    formLayout->addRow(QString(), m_descriptionLabel);
    formLayout->addRow(tr("Customer:"), m_customerEdit);
    formLayout->addRow(tr("Estimate number:"), m_numberEdit);
    formLayout->addRow(tr("Date:"), m_dateEdit);
    formLayout->addRow(tr("Income account:"), m_incomeAccountEdit);
    formLayout->addRow(tr("Expense account:"), m_expenseAccountEdit);
    formLayout->addRow(tr("Cost code:"), m_costCodeEdit);
    formLayout->addRow(QString(), m_markupsAsLinesCheckBox);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton* exportButton = buttonBox->addButton(tr("Export..."), QDialogButtonBox::AcceptRole);
    exportButton->setObjectName("accountingExportButton");
    exportButton->setDefault(true);
    connect(exportButton, &QPushButton::clicked, this, &PDFAccountingExportDialog::onExport);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(formLayout);
    layout->addWidget(m_previewTable, 1);
    layout->addWidget(m_totalLabel);
    layout->addWidget(buttonBox);

    QSettings settings;
    settings.beginGroup(QStringLiteral("AccountingExport"));
    setSettings(pdf::PDFAccountingExportSettings::fromJson(QJsonDocument::fromJson(settings.value(QStringLiteral("settings")).toByteArray()).object()));
    settings.endGroup();

    connect(m_formatComboBox, &QComboBox::currentIndexChanged, this, &PDFAccountingExportDialog::updateUi);
    connect(m_customerEdit, &QLineEdit::textChanged, this, &PDFAccountingExportDialog::updateUi);
    connect(m_costCodeEdit, &QLineEdit::textChanged, this, &PDFAccountingExportDialog::updateUi);
    connect(m_markupsAsLinesCheckBox, &QCheckBox::toggled, this, &PDFAccountingExportDialog::updateUi);
    updateUi();

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(760, 600)));
}

PDFAccountingExportDialog::~PDFAccountingExportDialog()
{

}

pdf::PDFAccountingExportSettings PDFAccountingExportDialog::getSettings() const
{
    pdf::PDFAccountingExportSettings settings;
    settings.format = pdf::PDFAccountingFormat(m_formatComboBox->currentData().toInt());
    settings.customer = m_customerEdit->text().trimmed();
    settings.estimateNumber = m_numberEdit->text().trimmed();
    settings.date = m_dateEdit->date();
    settings.incomeAccount = m_incomeAccountEdit->text().trimmed();
    settings.expenseAccount = m_expenseAccountEdit->text().trimmed();
    settings.costCode = m_costCodeEdit->text().trimmed();
    settings.markupsAsLines = m_markupsAsLinesCheckBox->isChecked();
    return settings;
}

void PDFAccountingExportDialog::setSettings(const pdf::PDFAccountingExportSettings& settings)
{
    m_formatComboBox->setCurrentIndex(qMax(0, m_formatComboBox->findData(int(settings.format))));
    m_customerEdit->setText(settings.customer);
    m_numberEdit->setText(settings.estimateNumber);
    m_dateEdit->setDate(settings.date.isValid() ? settings.date : QDate::currentDate());
    m_incomeAccountEdit->setText(settings.incomeAccount);
    m_expenseAccountEdit->setText(settings.expenseAccount);
    m_costCodeEdit->setText(settings.costCode);
    m_markupsAsLinesCheckBox->setChecked(settings.markupsAsLines);
    updateUi();
}

void PDFAccountingExportDialog::updateUi()
{
    const pdf::PDFAccountingExportSettings settings = getSettings();
    m_descriptionLabel->setText(pdf::PDFAccountingExport::getFormatDescription(settings.format));

    const bool quickBooks = settings.format != pdf::PDFAccountingFormat::Buildertrend;
    m_incomeAccountEdit->setEnabled(quickBooks);
    m_expenseAccountEdit->setEnabled(quickBooks);
    m_costCodeEdit->setEnabled(!quickBooks);
    m_customerEdit->setEnabled(quickBooks && settings.format != pdf::PDFAccountingFormat::QuickBooksOnlineItems);
    m_numberEdit->setEnabled(m_customerEdit->isEnabled());
    m_dateEdit->setEnabled(m_customerEdit->isEnabled());

    QLocale locale;
    const std::vector<pdf::PDFAccountingLine> lines = pdf::PDFAccountingExport::createLines(m_result, settings);
    m_previewTable->setRowCount(int(lines.size()));
    pdf::PDFReal total = 0.0;
    for (int i = 0; i < int(lines.size()); ++i)
    {
        const pdf::PDFAccountingLine& line = lines[i];
        total += line.amount;
        const QString quantity = line.unit.isEmpty() ? locale.toString(line.quantity, 'g', 6) : QStringLiteral("%1 %2").arg(locale.toString(line.quantity, 'f', 2), line.unit);
        const QStringList texts = { line.item, line.description, quantity, locale.toCurrencyString(line.getUnitPrice()), locale.toCurrencyString(line.amount) };
        for (int column = 0; column < texts.size(); ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(texts[column]);
            if (column >= 2)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            m_previewTable->setItem(i, column, item);
        }
    }
    m_previewTable->resizeColumnToContents(0);

    QString totalText = tr("%n line(s), total %1 (bid total %2)", nullptr, int(lines.size())).arg(locale.toCurrencyString(total), locale.toCurrencyString(m_result.total));
    if (m_result.unpricedCount > 0)
    {
        totalText += tr(" - %n takeoff row(s) without a price are not exported.", nullptr, m_result.unpricedCount);
    }
    m_totalLabel->setText(totalText);
}

bool PDFAccountingExportDialog::exportFile(const QString& fileName, QString* errorMessage)
{
    const pdf::PDFAccountingExportSettings settings = getSettings();
    if (!pdf::PDFAccountingExport::writeFile(fileName, m_result, m_job, settings, errorMessage))
    {
        return false;
    }

    // The number and the date belong to one estimate, the rest is remembered
    pdf::PDFAccountingExportSettings remembered = settings;
    remembered.estimateNumber.clear();
    remembered.customer.clear();
    remembered.date = QDate();
    QSettings qsettings;
    qsettings.beginGroup(QStringLiteral("AccountingExport"));
    qsettings.setValue(QStringLiteral("settings"), QJsonDocument(remembered.toJson()).toJson(QJsonDocument::Compact));
    qsettings.endGroup();
    return true;
}

void PDFAccountingExportDialog::onExport()
{
    const pdf::PDFAccountingFormat format = getSettings().format;
    const QString suffix = pdf::PDFAccountingExport::getFileSuffix(format);
    QString baseName = m_job.projectName.isEmpty() ? tr("Estimate") : m_job.projectName;
    baseName.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    QString fileName = QFileDialog::getSaveFileName(this, tr("Export to Accounting"), baseName + QLatin1Char('.') + suffix, pdf::PDFAccountingExport::getFileFilter(format));
    if (fileName.isEmpty())
    {
        return;
    }
    if (QFileInfo(fileName).suffix().isEmpty())
    {
        fileName += QLatin1Char('.') + suffix;
    }

    QString errorMessage;
    if (!exportFile(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Export to Accounting"), errorMessage);
        return;
    }
    accept();
}

}   // namespace pdfviewer
