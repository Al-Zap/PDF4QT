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

#include "pdfrequestforquotedialog.h"
#include "pdfpricelist.h"
#include "pdfsendmail.h"
#include "pdfutils.h"
#include "pdfwidgetutils.h"

#include <QUrl>
#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QLineEdit>
#include <QSettings>
#include <QUrlQuery>
#include <QBoxLayout>
#include <QClipboard>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QApplication>
#include <QTableWidget>
#include <QPlainTextEdit>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QRegularExpression>

#include <cmath>

namespace pdfviewer
{

/// Helper functions of the dialog of the request for quote
class PDFRequestForQuoteDialogHelper
{
public:
    PDFRequestForQuoteDialogHelper() = delete;

    static constexpr const char* SETTINGS_GROUP = "RequestForQuote";

    /// Data of the supplier combo box: all suppliers, lines without a supplier, a supplier
    enum SupplierFilter
    {
        AllSuppliers,
        NoSupplier,
        OneSupplier
    };

    static PDFRequestForQuoteDialog::MailFunction& getMailFunction()
    {
        static PDFRequestForQuoteDialog::MailFunction function;
        return function;
    }

    /// Returns the name of a file made from the text (without the characters refused in file names)
    static QString getFileName(QString text)
    {
        static const QRegularExpression expression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]+"));
        text.replace(expression, QStringLiteral(" "));
        text = text.simplified();
        while (text.endsWith(QLatin1Char('.')))
        {
            text.chop(1);
        }
        return text.isEmpty() ? QStringLiteral("Request for Quote") : text.left(120);
    }

    /// Quantity as it is typed in the table
    static QString formatQuantity(pdf::PDFReal quantity)
    {
        return pdf::PDFRequestForQuote::formatQuantity(quantity);
    }
};

PDFRequestForQuoteDialog::PDFRequestForQuoteDialog(const pdf::PDFRequestForQuoteLines& lines, const pdf::PDFRequestForQuoteSettings& settings, QWidget* parent) :
    BaseClass(parent),
    m_lines(lines),
    m_supplierComboBox(new QComboBox(this)),
    m_needsPriceCheckBox(new QCheckBox(tr("Only items without a current price"), this)),
    m_priceAgeSpinBox(new QSpinBox(this)),
    m_table(new QTableWidget(this)),
    m_noticeLabel(new QLabel(this)),
    m_statusLabel(new QLabel(this)),
    m_supplierEdit(new QLineEdit(this)),
    m_projectEdit(new QLineEdit(this)),
    m_locationEdit(new QLineEdit(this)),
    m_dueDateCheckBox(new QCheckBox(tr("Quote needed by"), this)),
    m_dueDateEdit(new QDateEdit(this)),
    m_deliveryEdit(new QLineEdit(this)),
    m_companyEdit(new QLineEdit(this)),
    m_contactEdit(new QPlainTextEdit(this)),
    m_notesEdit(new QPlainTextEdit(this)),
    m_roundUpCheckBox(new QCheckBox(tr("Round the quantities up to whole units"), this)),
    m_copyButton(new QPushButton(tr("Copy Text"), this)),
    m_mailButton(new QPushButton(tr("E-mail..."), this)),
    m_saveButton(new QPushButton(tr("Save As..."), this)),
    m_settings(settings)
{
    setWindowTitle(tr("Request for Quote"));
    setObjectName("PDFRequestForQuoteDialog");

    // Texts of the last request, which are the same in every job
    QSettings dialogSettings;
    dialogSettings.beginGroup(PDFRequestForQuoteDialogHelper::SETTINGS_GROUP);
    if (m_settings.company.trimmed().isEmpty())
    {
        m_settings.company = dialogSettings.value("company").toString();
    }
    // The job has only the name of the estimator, the contact of the last request has the phone and the e-mail too
    const QString lastContact = dialogSettings.value("contact").toString();
    if (m_settings.contact.trimmed().isEmpty() || lastContact.simplified().startsWith(m_settings.contact.simplified(), Qt::CaseInsensitive))
    {
        m_settings.contact = lastContact;
    }
    if (m_settings.notes.trimmed().isEmpty())
    {
        m_settings.notes = dialogSettings.value("notes").toString();
    }
    m_settings.roundUpQuantities = dialogSettings.value("roundUpQuantities", m_settings.roundUpQuantities).toBool();
    const bool needsPriceOnly = dialogSettings.value("needsPriceOnly", false).toBool();
    const int priceAgeDays = dialogSettings.value("priceAgeDays", pdf::PDFRequestForQuote::DEFAULT_PRICE_AGE_DAYS).toInt();
    dialogSettings.endGroup();

    if (!m_settings.requestDate.isValid())
    {
        m_settings.requestDate = QDate::currentDate();
    }

    QLabel* hintLabel = new QLabel(tr("Material of the bid to send to a supplier for prices. Pick the supplier, uncheck what is not needed and change a quantity by "
                                      "typing it. When the supplier fills the prices into the Excel file, read it by Import Price List of the price library."), this);
    hintLabel->setWordWrap(true);

    // Filter
    m_supplierComboBox->setObjectName("supplierComboBox");
    m_supplierComboBox->addItem(tr("All suppliers"), PDFRequestForQuoteDialogHelper::AllSuppliers);
    const QStringList suppliers = pdf::PDFRequestForQuote::getSuppliers(m_lines);
    for (const QString& supplier : suppliers)
    {
        m_supplierComboBox->addItem(supplier, PDFRequestForQuoteDialogHelper::OneSupplier);
    }
    const bool hasLinesWithoutSupplier = std::any_of(m_lines.cbegin(), m_lines.cend(), [](const pdf::PDFRequestForQuoteLine& line) { return line.supplier.trimmed().isEmpty(); });
    if (!suppliers.isEmpty() && hasLinesWithoutSupplier)
    {
        m_supplierComboBox->addItem(tr("(items without a supplier)"), PDFRequestForQuoteDialogHelper::NoSupplier);
    }
    m_supplierComboBox->setToolTip(tr("Items, whose price in the price library is from the supplier"));

    m_needsPriceCheckBox->setObjectName("needsPriceCheckBox");
    m_needsPriceCheckBox->setChecked(needsPriceOnly);
    m_needsPriceCheckBox->setToolTip(tr("Items without a price, with a placeholder price or with a price older than the number of days"));
    m_priceAgeSpinBox->setObjectName("priceAgeSpinBox");
    m_priceAgeSpinBox->setRange(0, 3650);
    m_priceAgeSpinBox->setValue(priceAgeDays);
    m_priceAgeSpinBox->setPrefix(tr("older than "));
    m_priceAgeSpinBox->setSuffix(tr(" days"));
    m_priceAgeSpinBox->setSpecialValueText(tr("any age"));
    m_priceAgeSpinBox->setToolTip(tr("A price older than this is asked again (0 = only missing and placeholder prices)"));

    QHBoxLayout* filterLayout = new QHBoxLayout();
    filterLayout->addWidget(new QLabel(tr("Items of:"), this));
    filterLayout->addWidget(m_supplierComboBox, 1);
    filterLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_x(this, 12));
    filterLayout->addWidget(m_needsPriceCheckBox);
    filterLayout->addWidget(m_priceAgeSpinBox);

    // Lines
    m_table->setObjectName("linesTable");
    m_table->setColumnCount(ColumnCount);
    m_table->setHorizontalHeaderLabels({ tr("Item"), tr("Catalog Number"), tr("Quantity"), tr("Unit"), tr("Supplier"), tr("Last Price"), tr("Price Date") });
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(ColumnDescription, QHeaderView::Stretch);
    m_statusLabel->setObjectName("statusLabel");
    m_noticeLabel->setObjectName("noticeLabel");
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->setStyleSheet(QStringLiteral("QLabel { color: #c00000; font-weight: bold; }"));
    m_noticeLabel->hide();

    // Header of the request
    m_supplierEdit->setObjectName("supplierEdit");
    m_supplierEdit->setText(m_settings.supplier);
    m_supplierEdit->setPlaceholderText(tr("Supplier the request goes to"));
    m_projectEdit->setObjectName("projectEdit");
    m_projectEdit->setText(m_settings.projectName);
    m_locationEdit->setObjectName("locationEdit");
    m_locationEdit->setText(m_settings.projectAddress.simplified());
    m_dueDateCheckBox->setObjectName("dueDateCheckBox");
    m_dueDateCheckBox->setChecked(m_settings.dueDate.isValid());
    m_dueDateEdit->setObjectName("dueDateEdit");
    m_dueDateEdit->setCalendarPopup(true);
    m_dueDateEdit->setDate(m_settings.dueDate.isValid() ? m_settings.dueDate : QDate::currentDate().addDays(7));
    m_dueDateEdit->setEnabled(m_dueDateCheckBox->isChecked());
    connect(m_dueDateCheckBox, &QCheckBox::toggled, m_dueDateEdit, &QWidget::setEnabled);
    m_deliveryEdit->setObjectName("deliveryEdit");
    m_deliveryEdit->setText(m_settings.delivery);
    m_deliveryEdit->setPlaceholderText(tr("Where and when the material is needed"));
    m_companyEdit->setObjectName("companyEdit");
    m_companyEdit->setText(m_settings.company);
    m_contactEdit->setObjectName("contactEdit");
    m_contactEdit->setPlainText(m_settings.contact);
    m_contactEdit->setPlaceholderText(tr("Your name, phone and e-mail"));
    m_contactEdit->setTabChangesFocus(true);
    m_notesEdit->setObjectName("notesEdit");
    m_notesEdit->setPlainText(m_settings.notes);
    m_notesEdit->setPlaceholderText(tr("Notes for the supplier, such as freight to the jobsite or approved equals"));
    m_notesEdit->setTabChangesFocus(true);
    const int textHeight = fontMetrics().lineSpacing() * 3 + pdf::PDFWidgetUtils::scaleDPI_y(this, 12);
    m_contactEdit->setFixedHeight(textHeight);
    m_notesEdit->setFixedHeight(textHeight);
    m_roundUpCheckBox->setObjectName("roundUpCheckBox");
    m_roundUpCheckBox->setChecked(m_settings.roundUpQuantities);

    QHBoxLayout* dueLayout = new QHBoxLayout();
    dueLayout->addWidget(m_dueDateEdit);
    dueLayout->addStretch(1);

    QFormLayout* leftLayout = new QFormLayout();
    leftLayout->addRow(tr("To:"), m_supplierEdit);
    leftLayout->addRow(tr("Project:"), m_projectEdit);
    leftLayout->addRow(tr("Location:"), m_locationEdit);
    leftLayout->addRow(m_dueDateCheckBox, dueLayout);
    leftLayout->addRow(tr("Delivery:"), m_deliveryEdit);

    QFormLayout* rightLayout = new QFormLayout();
    rightLayout->addRow(tr("From:"), m_companyEdit);
    rightLayout->addRow(tr("Send the quote to:"), m_contactEdit);
    rightLayout->addRow(tr("Notes:"), m_notesEdit);

    QHBoxLayout* headerLayout = new QHBoxLayout();
    headerLayout->addLayout(leftLayout, 1);
    headerLayout->addSpacing(pdf::PDFWidgetUtils::scaleDPI_x(this, 12));
    headerLayout->addLayout(rightLayout, 1);

    // Buttons
    m_copyButton->setObjectName("copyButton");
    m_copyButton->setToolTip(tr("Copy the request as a text to paste into an e-mail"));
    m_mailButton->setObjectName("mailButton");
    m_mailButton->setToolTip(tr("Open a new e-mail with the request (with the PDF and Excel files attached, when the mail program takes them)"));
    m_saveButton->setObjectName("saveButton");
    m_saveButton->setToolTip(tr("Save the request as a PDF letter, or as an Excel or CSV file, which the supplier fills the prices into"));

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttonBox->addButton(m_copyButton, QDialogButtonBox::ActionRole);
    buttonBox->addButton(m_mailButton, QDialogButtonBox::ActionRole);
    buttonBox->addButton(m_saveButton, QDialogButtonBox::ActionRole);

    // Enter in a cell finishes the typing, it does not press a button
    for (QPushButton* button : findChildren<QPushButton*>())
    {
        button->setAutoDefault(false);
        button->setDefault(false);
    }
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_copyButton, &QPushButton::clicked, this, &PDFRequestForQuoteDialog::copyText);
    connect(m_mailButton, &QPushButton::clicked, this, &PDFRequestForQuoteDialog::sendMail);
    connect(m_saveButton, &QPushButton::clicked, this, &PDFRequestForQuoteDialog::onSaveClicked);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(hintLabel);
    layout->addWidget(m_noticeLabel);
    layout->addLayout(filterLayout);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_statusLabel);
    layout->addWidget(m_roundUpCheckBox);
    layout->addLayout(headerLayout);
    layout->addWidget(buttonBox);

    fillTable();
    applyFilter();

    // The wheel must not pick another supplier or another due date by chance
    pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(m_supplierComboBox);
    pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(m_priceAgeSpinBox);
    pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(m_dueDateEdit);

    connect(m_supplierComboBox, &QComboBox::currentIndexChanged, this, &PDFRequestForQuoteDialog::onSupplierChanged);
    connect(m_needsPriceCheckBox, &QCheckBox::toggled, this, &PDFRequestForQuoteDialog::applyFilter);
    connect(m_priceAgeSpinBox, &QSpinBox::valueChanged, this, &PDFRequestForQuoteDialog::applyFilter);
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item)
    {
        if (m_isUpdating)
        {
            return;
        }

        const int row = item->row();
        if (row < 0 || row >= int(m_lines.size()))
        {
            return;
        }

        pdf::PDFRequestForQuoteLine& line = m_lines[row];
        if (item->column() == ColumnDescription)
        {
            line.included = item->checkState() == Qt::Checked;
        }
        else if (item->column() == ColumnQuantity)
        {
            // A quantity, which is not a positive number, is refused and the old one stays
            pdf::PDFReal quantity = 0.0;
            if (pdf::PDFStringUtils::parseNumber(item->text(), quantity) && quantity > 0.0 && std::isfinite(quantity))
            {
                line.quantity = quantity;
            }
            m_isUpdating = true;
            item->setText(PDFRequestForQuoteDialogHelper::formatQuantity(line.quantity));
            m_isUpdating = false;
        }
        updateStatus();
    });

    pdf::PDFWidgetUtils::style(this);
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(920, 640)));
}

PDFRequestForQuoteDialog::~PDFRequestForQuoteDialog() = default;

void PDFRequestForQuoteDialog::setNotice(const QString& notice)
{
    m_noticeLabel->setText(notice);
    m_noticeLabel->setVisible(!notice.isEmpty());
}

void PDFRequestForQuoteDialog::fillTable()
{
    m_isUpdating = true;
    m_table->setRowCount(int(m_lines.size()));

    const QLocale locale;
    for (int row = 0; row < int(m_lines.size()); ++row)
    {
        const pdf::PDFRequestForQuoteLine& line = m_lines[row];

        QTableWidgetItem* descriptionItem = new QTableWidgetItem(line.description);
        descriptionItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        descriptionItem->setCheckState(line.included ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(row, ColumnDescription, descriptionItem);

        QTableWidgetItem* quantityItem = new QTableWidgetItem(PDFRequestForQuoteDialogHelper::formatQuantity(line.quantity));
        quantityItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        quantityItem->setToolTip(tr("Quantity of the bid. Type another quantity to ask for it."));
        m_table->setItem(row, ColumnQuantity, quantityItem);

        QString priceText;
        if (line.placeholder)
        {
            priceText = tr("%1 (placeholder)").arg(pdf::PDFPriceListImport::formatUnitCost(line.lastPrice));
        }
        else if (line.lastPrice > 0.0)
        {
            priceText = pdf::PDFPriceListImport::formatUnitCost(line.lastPrice);
        }
        else
        {
            priceText = tr("no price");
        }

        const std::pair<int, QString> texts[] = { { ColumnCatalogNumber, line.catalogNumber },
                                                  { ColumnUnit, line.unit },
                                                  { ColumnSupplier, line.supplier },
                                                  { ColumnLastPrice, priceText },
                                                  { ColumnPriceDate, line.lastPriceDate.isValid() ? locale.toString(line.lastPriceDate, QLocale::ShortFormat) : QString() } };
        for (const auto& text : texts)
        {
            QTableWidgetItem* item = new QTableWidgetItem(text.second);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            if (text.first == ColumnLastPrice)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            m_table->setItem(row, text.first, item);
        }
    }

    for (int column : { ColumnCatalogNumber, ColumnQuantity, ColumnUnit, ColumnSupplier, ColumnLastPrice, ColumnPriceDate })
    {
        m_table->resizeColumnToContents(column);
    }
    m_isUpdating = false;
}

void PDFRequestForQuoteDialog::applyFilter()
{
    const int filter = m_supplierComboBox->currentData().toInt();
    const QString supplier = filter == PDFRequestForQuoteDialogHelper::OneSupplier ? m_supplierComboBox->currentText() : QString();
    pdf::PDFRequestForQuote::selectLines(m_lines,
                                         filter != PDFRequestForQuoteDialogHelper::AllSuppliers,
                                         supplier,
                                         m_needsPriceCheckBox->isChecked(),
                                         m_priceAgeSpinBox->value(),
                                         QDate::currentDate());
    m_priceAgeSpinBox->setEnabled(m_needsPriceCheckBox->isChecked());

    m_isUpdating = true;
    for (int row = 0; row < int(m_lines.size()); ++row)
    {
        m_table->item(row, ColumnDescription)->setCheckState(m_lines[row].included ? Qt::Checked : Qt::Unchecked);
    }
    m_isUpdating = false;
    updateStatus();
}

void PDFRequestForQuoteDialog::onSupplierChanged()
{
    // The request goes to the picked supplier. Items of other suppliers do not go to the supplier
    // picked before, a name typed by the user stays.
    if (m_supplierComboBox->currentData().toInt() == PDFRequestForQuoteDialogHelper::OneSupplier)
    {
        m_pickedSupplier = m_supplierComboBox->currentText();
        m_supplierEdit->setText(m_pickedSupplier);
    }
    else if (!m_pickedSupplier.isEmpty() && m_supplierEdit->text() == m_pickedSupplier)
    {
        m_pickedSupplier.clear();
        m_supplierEdit->clear();
    }
    applyFilter();
}

void PDFRequestForQuoteDialog::updateStatus()
{
    const int includedCount = pdf::PDFRequestForQuote::getIncludedCount(m_lines);
    if (m_lines.empty())
    {
        m_statusLabel->setText(tr("The bid has no material."));
    }
    else
    {
        m_statusLabel->setText(tr("%1 of %2 items are in the request.").arg(includedCount).arg(m_lines.size()));
    }

    for (QPushButton* button : { m_copyButton, m_mailButton, m_saveButton })
    {
        button->setEnabled(includedCount > 0);
    }
}

pdf::PDFRequestForQuoteLines PDFRequestForQuoteDialog::getLines() const
{
    return m_lines;
}

pdf::PDFRequestForQuoteSettings PDFRequestForQuoteDialog::getSettings() const
{
    pdf::PDFRequestForQuoteSettings settings = m_settings;
    settings.supplier = m_supplierEdit->text().trimmed();
    settings.projectName = m_projectEdit->text().trimmed();
    settings.projectAddress = m_locationEdit->text().trimmed();
    settings.dueDate = m_dueDateCheckBox->isChecked() ? m_dueDateEdit->date() : QDate();
    settings.delivery = m_deliveryEdit->text().trimmed();
    settings.company = m_companyEdit->text().trimmed();
    settings.contact = m_contactEdit->toPlainText().trimmed();
    settings.notes = m_notesEdit->toPlainText().trimmed();
    settings.roundUpQuantities = m_roundUpCheckBox->isChecked();
    return settings;
}

bool PDFRequestForQuoteDialog::checkLines()
{
    // A quantity being typed is taken
    if (QWidget* editor = QApplication::focusWidget(); editor && m_table->isAncestorOf(editor) && editor != m_table)
    {
        m_table->setFocus();
    }
    return pdf::PDFRequestForQuote::getIncludedCount(m_lines) > 0;
}

bool PDFRequestForQuoteDialog::saveFile(const QString& fileName, QString* errorMessage)
{
    checkLines();
    if (!pdf::PDFRequestForQuote::writeFile(fileName, m_lines, getSettings(), errorMessage))
    {
        return false;
    }

    saveDialogSettings();
    return true;
}

void PDFRequestForQuoteDialog::onSaveClicked()
{
    const pdf::PDFRequestForQuoteSettings settings = getSettings();

    // "Request for Quote - Project - Supplier" next to the job
    QString name = pdf::PDFRequestForQuote::getSubject(settings);
    if (!settings.supplier.isEmpty())
    {
        name += QStringLiteral(" - ") + settings.supplier;
    }
    name = PDFRequestForQuoteDialogHelper::getFileName(name);

    QSettings dialogSettings;
    dialogSettings.beginGroup(PDFRequestForQuoteDialogHelper::SETTINGS_GROUP);
    const QString lastSuffix = dialogSettings.value("fileSuffix", QStringLiteral("pdf")).toString();
    dialogSettings.endGroup();

    const QString directory = m_defaultFileName.isEmpty() ? QString() : QFileInfo(m_defaultFileName).absolutePath();
    const QStringList filters = { tr("PDF letter (*.pdf)"), tr("Excel workbook for the prices (*.xlsx)"), tr("CSV file (*.csv)"), tr("Text (*.txt)") };
    const QStringList suffixes = { QStringLiteral("pdf"), QStringLiteral("xlsx"), QStringLiteral("csv"), QStringLiteral("txt") };
    QString selectedFilter = filters[qMax(0, int(suffixes.indexOf(lastSuffix)))];
    const QString fileName = pdf::PDFWidgetUtils::getSaveFileName(this, tr("Request for Quote"), QDir(directory).filePath(name + QLatin1Char('.') + suffixes[qMax(0, int(suffixes.indexOf(lastSuffix)))]),
                                                                  filters.join(QStringLiteral(";;")), suffixes, &selectedFilter);
    if (fileName.isEmpty())
    {
        return;
    }

    QString errorMessage;
    if (!saveFile(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Request for Quote"), errorMessage);
        return;
    }

    dialogSettings.beginGroup(PDFRequestForQuoteDialogHelper::SETTINGS_GROUP);
    dialogSettings.setValue("fileSuffix", QFileInfo(fileName).suffix().toLower());
    dialogSettings.endGroup();

    pdf::PDFWidgetUtils::showWrittenFile(this, tr("Request for Quote"), fileName);
}

void PDFRequestForQuoteDialog::copyText()
{
    if (!checkLines())
    {
        return;
    }

    QApplication::clipboard()->setText(pdf::PDFRequestForQuote::createText(m_lines, getSettings()));
    m_statusLabel->setText(tr("The request of %n item(s) is in the clipboard, paste it into an e-mail.", nullptr, pdf::PDFRequestForQuote::getIncludedCount(m_lines)));
    saveDialogSettings();
}

bool PDFRequestForQuoteDialog::sendMail()
{
    if (!checkLines())
    {
        return false;
    }

    const pdf::PDFRequestForQuoteSettings settings = getSettings();
    const QString subject = pdf::PDFRequestForQuote::getSubject(settings);
    const QString text = pdf::PDFRequestForQuote::createText(m_lines, settings);
    saveDialogSettings();

    // Files to attach: the letter to read and the workbook to fill in
    QStringList fileNames;
    if (!m_temporaryDirectory)
    {
        m_temporaryDirectory = std::make_unique<QTemporaryDir>();
    }
    if (m_temporaryDirectory->isValid())
    {
        // "Request for Quote - Project - Supplier", so the requests to more suppliers can be told apart
        const QString baseName = PDFRequestForQuoteDialogHelper::getFileName(settings.supplier.isEmpty() ? subject : subject + QStringLiteral(" - ") + settings.supplier);
        for (const char* suffix : { ".pdf", ".xlsx" })
        {
            const QString fileName = m_temporaryDirectory->filePath(baseName + QLatin1String(suffix));
            if (pdf::PDFRequestForQuote::writeFile(fileName, m_lines, settings, nullptr))
            {
                fileNames << fileName;
            }
        }
    }

    if (const MailFunction& mailFunction = PDFRequestForQuoteDialogHelper::getMailFunction())
    {
        return mailFunction(subject, text, fileNames);
    }

    if (!fileNames.isEmpty() && PDFSendMail::sendMail(this, subject, fileNames, text))
    {
        return true;
    }

    // A mail program, which takes no attachments: the text only. A long text does not fit
    // into the address of the message, so it waits in the clipboard.
    auto createUrl = [&subject](const QString& body)
    {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("subject"), QString::fromLatin1(QUrl::toPercentEncoding(subject)));
        query.addQueryItem(QStringLiteral("body"), QString::fromLatin1(QUrl::toPercentEncoding(body)));
        QUrl url;
        url.setScheme(QStringLiteral("mailto"));
        url.setQuery(query.toString(QUrl::FullyEncoded), QUrl::StrictMode);
        return url;
    };

    QUrl url = createUrl(text);
    const bool isTextInClipboard = url.toEncoded().size() > MAX_MAILTO_LENGTH;
    if (isTextInClipboard)
    {
        QApplication::clipboard()->setText(text);
        url = createUrl(tr("(Paste the request here, it is in the clipboard.)"));
    }

    if (!QDesktopServices::openUrl(url))
    {
        QApplication::clipboard()->setText(text);
        QMessageBox::warning(this, tr("Request for Quote"), tr("No e-mail program could be opened. The request is in the clipboard, paste it into an e-mail."));
        return false;
    }

    if (isTextInClipboard)
    {
        m_statusLabel->setText(tr("The request is in the clipboard, paste it into the e-mail."));
    }
    return true;
}

void PDFRequestForQuoteDialog::setMailFunction(MailFunction function)
{
    PDFRequestForQuoteDialogHelper::getMailFunction() = std::move(function);
}

void PDFRequestForQuoteDialog::saveDialogSettings() const
{
    QSettings dialogSettings;
    dialogSettings.beginGroup(PDFRequestForQuoteDialogHelper::SETTINGS_GROUP);
    dialogSettings.setValue("company", m_companyEdit->text().trimmed());
    dialogSettings.setValue("contact", m_contactEdit->toPlainText().trimmed());
    dialogSettings.setValue("notes", m_notesEdit->toPlainText().trimmed());
    dialogSettings.setValue("roundUpQuantities", m_roundUpCheckBox->isChecked());
    dialogSettings.setValue("needsPriceOnly", m_needsPriceCheckBox->isChecked());
    dialogSettings.setValue("priceAgeDays", m_priceAgeSpinBox->value());
    dialogSettings.endGroup();
}

void PDFRequestForQuoteDialog::done(int result)
{
    saveDialogSettings();
    BaseClass::done(result);
}

}   // namespace pdfviewer
