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

#include "pdfpricelistimportdialog.h"
#include "pdfwidgetutils.h"
#include "pdfutils.h"

#include <QDir>
#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QLineEdit>
#include <QSettings>
#include <QFileInfo>
#include <QGroupBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QFileDialog>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QStandardPaths>
#include <QDialogButtonBox>

namespace pdfviewer
{

/// Helper functions of the price list import dialog
class PDFPriceListImportDialogHelper
{
public:
    PDFPriceListImportDialogHelper() = delete;

    enum PreviewColumn
    {
        PreviewColumnRow,
        PreviewColumnStatus,
        PreviewColumnCatalogNumber,
        PreviewColumnDescription,
        PreviewColumnItem,
        PreviewColumnOldPrice,
        PreviewColumnNewPrice,
        PreviewColumnNote,
        PreviewColumnCount
    };

    /// Returns the name of the column of the sheet (A, B, ..., AA) with its caption
    static QString getColumnText(int column, const QString& caption);

    /// Returns the background color of the status in the preview
    static QColor getStatusColor(pdf::PDFPriceListChange::Status status);
};

QString PDFPriceListImportDialogHelper::getColumnText(int column, const QString& caption)
{
    QString name;
    for (int value = column + 1; value > 0; value = (value - 1) / 26)
    {
        name.prepend(QChar('A' + (value - 1) % 26));
    }
    return caption.isEmpty() ? name : QString("%1: %2").arg(name, caption.simplified().left(40));
}

QColor PDFPriceListImportDialogHelper::getStatusColor(pdf::PDFPriceListChange::Status status)
{
    switch (status)
    {
        case pdf::PDFPriceListChange::Status::Updated:
            return QColor(255, 236, 179);
        case pdf::PDFPriceListChange::Status::New:
            return QColor(200, 230, 201);
        case pdf::PDFPriceListChange::Status::UnitMismatch:
        case pdf::PDFPriceListChange::Status::Duplicate:
        case pdf::PDFPriceListChange::Status::Invalid:
            return QColor(255, 205, 210);
        default:
            break;
    }
    return QColor();
}

PDFPriceListImportDialog::PDFPriceListImportDialog(const pdf::PDFEstimateLibrary& library, QWidget* parent) :
    BaseClass(parent),
    m_library(library)
{
    setObjectName("priceListImportDialog");
    setWindowTitle(tr("Import Price List"));

    QSettings settings;
    settings.beginGroup("PriceListImport");

    m_fileEdit = new QLineEdit(this);
    m_fileEdit->setObjectName("priceListFileEdit");
    m_fileEdit->setReadOnly(true);
    m_fileEdit->setPlaceholderText(tr("Supplier quote or price list (.xlsx or .csv)"));
    QPushButton* browseButton = new QPushButton(tr("Browse..."), this);
    browseButton->setObjectName("priceListBrowseButton");

    m_sheetComboBox = new QComboBox(this);
    m_sheetComboBox->setObjectName("priceListSheetComboBox");
    m_headerRowSpinBox = new QSpinBox(this);
    m_headerRowSpinBox->setObjectName("priceListHeaderRowSpinBox");
    m_headerRowSpinBox->setRange(0, 1000000);
    m_headerRowSpinBox->setSpecialValueText(tr("None"));
    m_headerRowSpinBox->setToolTip(tr("Row of the column captions (rows above it are skipped)"));

    QHBoxLayout* fileLayout = new QHBoxLayout();
    fileLayout->addWidget(m_fileEdit, 1);
    fileLayout->addWidget(browseButton);

    QFormLayout* sourceLayout = new QFormLayout();
    sourceLayout->addRow(tr("File:"), fileLayout);
    sourceLayout->addRow(tr("Sheet:"), m_sheetComboBox);
    sourceLayout->addRow(tr("Header row:"), m_headerRowSpinBox);

    // Columns of the list
    QGroupBox* columnsGroupBox = new QGroupBox(tr("Columns"), this);
    QGridLayout* columnsLayout = new QGridLayout(columnsGroupBox);
    for (int i = 0; i < int(pdf::PDFPriceListColumn::LastColumn); ++i)
    {
        QComboBox* comboBox = new QComboBox(columnsGroupBox);
        comboBox->setObjectName(QString("priceListColumnComboBox%1").arg(i));
        comboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        comboBox->setMinimumContentsLength(14);
        m_columnComboBoxes[i] = comboBox;
        columnsLayout->addWidget(new QLabel(pdf::PDFPriceListImport::getColumnName(pdf::PDFPriceListColumn(i)) + ":", columnsGroupBox), i / 3, (i % 3) * 2);
        columnsLayout->addWidget(comboBox, i / 3, (i % 3) * 2 + 1);
        connect(comboBox, &QComboBox::currentIndexChanged, this, [this]() { readSettings(); updatePreview(); });
    }
    columnsLayout->setColumnStretch(1, 1);
    columnsLayout->setColumnStretch(3, 1);
    columnsLayout->setColumnStretch(5, 1);

    // Prices
    m_supplierEdit = new QLineEdit(this);
    m_supplierEdit->setObjectName("priceListSupplierEdit");
    m_supplierEdit->setPlaceholderText(tr("Supplier of the prices, e.g. Graybar"));
    m_supplierEdit->setText(settings.value("supplier").toString());
    m_dateEdit = new QDateEdit(QDate::currentDate(), this);
    m_dateEdit->setObjectName("priceListDateEdit");
    m_dateEdit->setCalendarPopup(true);
    m_dateEdit->setToolTip(tr("Date of the quote, used for the rows without their own date"));
    m_addNewItemsCheckBox = new QCheckBox(tr("Add rows not in the library as new items:"), this);
    m_addNewItemsCheckBox->setObjectName("priceListAddNewItemsCheckBox");
    m_addNewItemsCheckBox->setChecked(settings.value("addNewItems", false).toBool());
    m_categoryComboBox = new QComboBox(this);
    m_categoryComboBox->setObjectName("priceListCategoryComboBox");
    for (int i = 0; i < int(pdf::PDFCostCategory::LastCategory); ++i)
    {
        m_categoryComboBox->addItem(pdf::PDFEstimator::getCategoryName(pdf::PDFCostCategory(i)), i);
    }

    QHBoxLayout* newItemsLayout = new QHBoxLayout();
    newItemsLayout->addWidget(m_addNewItemsCheckBox);
    newItemsLayout->addWidget(m_categoryComboBox);
    newItemsLayout->addStretch();

    m_priceKindComboBox = new QComboBox(this);
    m_priceKindComboBox->setObjectName("priceListPriceKindComboBox");
    m_priceKindComboBox->addItem(tr("Costs"), false);
    m_priceKindComboBox->addItem(tr("Sell prices (all-in unit prices)"), true);
    m_priceKindComboBox->setCurrentIndex(settings.value("sellPrices", false).toBool() ? 1 : 0);
    m_priceKindComboBox->setToolTip(tr("Prices of a supplier quote are costs, a rate sheet of your company has the sell prices"));

    QFormLayout* pricesLayout = new QFormLayout();
    pricesLayout->addRow(tr("Prices are:"), m_priceKindComboBox);
    pricesLayout->addRow(tr("Supplier:"), m_supplierEdit);
    pricesLayout->addRow(tr("Price date:"), m_dateEdit);
    pricesLayout->addRow(newItemsLayout);

    // Preview
    m_previewTable = new QTableWidget(this);
    m_previewTable->setObjectName("priceListPreviewTable");
    m_previewTable->setColumnCount(PDFPriceListImportDialogHelper::PreviewColumnCount);
    m_previewTable->setHorizontalHeaderLabels({ tr("Row"), tr("Status"), tr("Catalog Number"), tr("Description"), tr("Cost Item"), tr("Old Price"), tr("New Price"), tr("Note") });
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_previewTable->verticalHeader()->hide();
    m_previewTable->setWordWrap(false);
    m_previewTable->horizontalHeader()->setSectionResizeMode(PDFPriceListImportDialogHelper::PreviewColumnDescription, QHeaderView::Stretch);
    m_previewTable->horizontalHeader()->setSectionResizeMode(PDFPriceListImportDialogHelper::PreviewColumnNote, QHeaderView::Stretch);
    const int characterWidth = fontMetrics().averageCharWidth();
    m_previewTable->setColumnWidth(PDFPriceListImportDialogHelper::PreviewColumnRow, characterWidth * 6);
    m_previewTable->setColumnWidth(PDFPriceListImportDialogHelper::PreviewColumnStatus, characterWidth * 17);
    m_previewTable->setColumnWidth(PDFPriceListImportDialogHelper::PreviewColumnCatalogNumber, characterWidth * 18);
    m_previewTable->setColumnWidth(PDFPriceListImportDialogHelper::PreviewColumnItem, characterWidth * 18);
    m_previewTable->setColumnWidth(PDFPriceListImportDialogHelper::PreviewColumnOldPrice, characterWidth * 13);
    m_previewTable->setColumnWidth(PDFPriceListImportDialogHelper::PreviewColumnNewPrice, characterWidth * 13);

    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName("priceListSummaryLabel");
    m_summaryLabel->setWordWrap(true);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_importButton = buttonBox->addButton(tr("Import Prices"), QDialogButtonBox::AcceptRole);
    m_importButton->setObjectName("priceListImportButton");

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addLayout(sourceLayout);
    layout->addWidget(columnsGroupBox);
    layout->addLayout(pricesLayout);
    layout->addWidget(m_previewTable, 1);
    layout->addWidget(m_summaryLabel);
    layout->addWidget(buttonBox);

    connect(browseButton, &QPushButton::clicked, this, &PDFPriceListImportDialog::onBrowseClicked);
    connect(m_sheetComboBox, &QComboBox::currentIndexChanged, this, &PDFPriceListImportDialog::onSheetChanged);
    connect(m_headerRowSpinBox, &QSpinBox::valueChanged, this, [this]() { updateColumnComboBoxes(); readSettings(); updatePreview(); });
    connect(m_supplierEdit, &QLineEdit::textChanged, this, [this]() { readSettings(); updatePreview(); });
    connect(m_dateEdit, &QDateEdit::dateChanged, this, [this]() { readSettings(); updatePreview(); });
    connect(m_addNewItemsCheckBox, &QCheckBox::toggled, this, [this]() { readSettings(); updatePreview(); });
    connect(m_categoryComboBox, &QComboBox::currentIndexChanged, this, [this]() { readSettings(); });
    connect(m_priceKindComboBox, &QComboBox::currentIndexChanged, this, [this]() { readSettings(); updatePreview(); });
    connect(buttonBox, &QDialogButtonBox::accepted, this, [this]()
    {
        QSettings lastSettings;
        lastSettings.beginGroup("PriceListImport");
        lastSettings.setValue("supplier", m_supplierEdit->text().trimmed());
        lastSettings.setValue("addNewItems", m_addNewItemsCheckBox->isChecked());
        lastSettings.setValue("sellPrices", m_priceKindComboBox->currentData().toBool());
        accept();
    });
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFPriceListImportDialog::reject);

    readSettings();
    updatePreview();

    pdf::PDFWidgetUtils::style(this);

    // The wheel does not change the columns and the settings of the import
    for (QAbstractSpinBox* spinBox : findChildren<QAbstractSpinBox*>())
    {
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(spinBox);
    }
    for (QComboBox* comboBox : findChildren<QComboBox*>())
    {
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(comboBox);
    }
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(900, 620)));
}

PDFPriceListImportDialog::~PDFPriceListImportDialog() = default;

bool PDFPriceListImportDialog::loadFile(const QString& fileName, QString* errorMessage)
{
    std::vector<pdf::PDFPriceListSheet> sheets;
    if (!pdf::PDFPriceListImport::readFile(fileName, sheets, errorMessage))
    {
        return false;
    }

    m_fileEdit->setText(QDir::toNativeSeparators(fileName));

    // A supplier quote is often named after the supplier, offer it when nothing is typed
    if (m_supplierEdit->text().trimmed().isEmpty())
    {
        m_supplierEdit->setText(QFileInfo(fileName).completeBaseName());
    }

    setSheets(std::move(sheets));
    return true;
}

void PDFPriceListImportDialog::setSheets(std::vector<pdf::PDFPriceListSheet> sheets)
{
    m_sheets = std::move(sheets);

    // The first sheet, whose columns are found, is selected
    int selectedSheet = 0;
    for (int i = 0; i < int(m_sheets.size()); ++i)
    {
        if (pdf::PDFPriceListImport::detectSettings(m_sheets[i]).headerRow >= 0)
        {
            selectedSheet = i;
            break;
        }
    }

    {
        pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
        m_sheetComboBox->clear();
        for (const pdf::PDFPriceListSheet& sheet : m_sheets)
        {
            m_sheetComboBox->addItem(sheet.name.isEmpty() ? tr("Sheet") : sheet.name);
        }
        m_sheetComboBox->setEnabled(m_sheets.size() > 1);
        m_sheetComboBox->setCurrentIndex(m_sheets.empty() ? -1 : selectedSheet);
    }

    onSheetChanged();
}

int PDFPriceListImportDialog::getAppliedCount() const
{
    return int(std::count_if(m_result.changes.cbegin(), m_result.changes.cend(), [](const pdf::PDFPriceListChange& change) { return change.isApplied(); }));
}

void PDFPriceListImportDialog::onBrowseClicked()
{
    QSettings settings;
    settings.beginGroup("PriceListImport");
    const QString directory = settings.value("directory", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Price List"), directory, tr("Price lists (*.xlsx *.xlsm *.csv *.txt);;Excel workbooks (*.xlsx *.xlsm);;CSV files (*.csv *.txt);;All files (*.*)"));
    if (fileName.isEmpty())
    {
        return;
    }

    settings.setValue("directory", QFileInfo(fileName).absolutePath());

    QString errorMessage;
    if (!loadFile(fileName, &errorMessage))
    {
        QMessageBox::critical(this, tr("Import Price List"), errorMessage);
    }
}

void PDFPriceListImportDialog::onSheetChanged()
{
    if (m_updating)
    {
        return;
    }

    const pdf::PDFPriceListSheet* sheet = getSheet();
    const pdf::PDFPriceListImportSettings detected = sheet ? pdf::PDFPriceListImport::detectSettings(*sheet) : pdf::PDFPriceListImportSettings();

    {
        pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
        m_headerRowSpinBox->setMaximum(sheet ? int(sheet->rows.size()) : 0);
        m_headerRowSpinBox->setValue(detected.headerRow + 1);
        updateColumnComboBoxes();
        for (int i = 0; i < int(pdf::PDFPriceListColumn::LastColumn); ++i)
        {
            const int index = m_columnComboBoxes[i]->findData(detected.columns[i]);
            m_columnComboBoxes[i]->setCurrentIndex(qMax(index, 0));
        }
    }

    readSettings();
    updatePreview();
}

void PDFPriceListImportDialog::updateColumnComboBoxes()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const pdf::PDFPriceListSheet* sheet = getSheet();
    const int headerRow = m_headerRowSpinBox->value() - 1;

    int columnCount = 0;
    if (sheet)
    {
        const int sampleRows = qMin(int(sheet->rows.size()), headerRow + 50);
        for (int row = 0; row < sampleRows; ++row)
        {
            columnCount = qMax(columnCount, int(sheet->rows[row].size()));
        }
    }

    for (QComboBox* comboBox : m_columnComboBoxes)
    {
        const int currentColumn = comboBox->currentData().isValid() ? comboBox->currentData().toInt() : -1;
        comboBox->clear();
        comboBox->addItem(tr("(none)"), -1);
        for (int column = 0; column < columnCount; ++column)
        {
            const QString caption = (sheet && headerRow >= 0 && headerRow < int(sheet->rows.size()) && column < sheet->rows[headerRow].size()) ? sheet->rows[headerRow][column] : QString();
            comboBox->addItem(PDFPriceListImportDialogHelper::getColumnText(column, caption), column);
        }
        comboBox->setCurrentIndex(qMax(comboBox->findData(currentColumn), 0));
    }
}

void PDFPriceListImportDialog::readSettings()
{
    if (m_updating)
    {
        return;
    }

    m_settings.headerRow = m_headerRowSpinBox->value() - 1;
    for (int i = 0; i < int(pdf::PDFPriceListColumn::LastColumn); ++i)
    {
        m_settings.columns[i] = m_columnComboBoxes[i]->currentData().isValid() ? m_columnComboBoxes[i]->currentData().toInt() : -1;
    }
    m_settings.supplier = m_supplierEdit->text().trimmed();
    m_settings.priceDate = m_dateEdit->date();
    m_settings.addNewItems = m_addNewItemsCheckBox->isChecked();
    m_settings.newItemCategory = pdf::PDFCostCategory(qMax(m_categoryComboBox->currentIndex(), 0));
    m_settings.sellPrices = m_priceKindComboBox->currentData().toBool();
    m_categoryComboBox->setEnabled(m_settings.addNewItems);
}

void PDFPriceListImportDialog::updatePreview()
{
    if (m_updating)
    {
        return;
    }

    const pdf::PDFPriceListSheet* sheet = getSheet();
    m_result = sheet ? pdf::PDFPriceListImport::createChanges(m_library, *sheet, m_settings) : pdf::PDFPriceListImportResult();

    m_previewTable->setRowCount(int(m_result.changes.size()));
    for (int row = 0; row < int(m_result.changes.size()); ++row)
    {
        const pdf::PDFPriceListChange& change = m_result.changes[row];
        const bool hasItem = change.status == pdf::PDFPriceListChange::Status::Updated || change.status == pdf::PDFPriceListChange::Status::Unchanged;
        const bool hasNewPrice = change.status != pdf::PDFPriceListChange::Status::Invalid && change.status != pdf::PDFPriceListChange::Status::Duplicate;

        QString itemText = change.itemName;
        if (change.itemIds.size() > 1)
        {
            itemText = tr("%1 (+%2 more)").arg(change.itemName).arg(change.itemIds.size() - 1);
        }

        const QStringList texts = {
            QString::number(change.row + 1),
            pdf::PDFPriceListImport::getStatusName(change.status),
            change.catalogNumber,
            change.description,
            itemText,
            hasItem ? pdf::PDFPriceListImport::formatUnitCost(change.oldUnitCost) : QString(),
            hasNewPrice ? pdf::PDFPriceListImport::formatUnitCost(change.unitCost) : QString(),
            change.note
        };

        const QColor color = PDFPriceListImportDialogHelper::getStatusColor(change.status);
        const QColor largeChangeColor(255, 171, 145);
        for (int column = 0; column < texts.size(); ++column)
        {
            QTableWidgetItem* item = new QTableWidgetItem(texts[column]);
            if (column == PDFPriceListImportDialogHelper::PreviewColumnOldPrice || column == PDFPriceListImportDialogHelper::PreviewColumnNewPrice ||
                column == PDFPriceListImportDialogHelper::PreviewColumnRow)
            {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            if (color.isValid() && column == PDFPriceListImportDialogHelper::PreviewColumnStatus)
            {
                item->setBackground(color);
                item->setForeground(Qt::black);
            }
            if (change.isLargeChange && change.isApplied() &&
                (column == PDFPriceListImportDialogHelper::PreviewColumnNewPrice || column == PDFPriceListImportDialogHelper::PreviewColumnNote))
            {
                item->setBackground(largeChangeColor);
                item->setForeground(Qt::black);
            }

            m_previewTable->setItem(row, column, item);
        }
    }

    using Status = pdf::PDFPriceListChange::Status;
    QString summary;
    if (!sheet)
    {
        summary = tr("Choose the price list of the supplier (Excel .xlsx or .csv). Its rows are matched to the cost items by the catalog number, or by the name.");
    }
    else if ((m_settings.getColumn(pdf::PDFPriceListColumn::CatalogNumber) < 0 && m_settings.getColumn(pdf::PDFPriceListColumn::Description) < 0) || m_settings.getColumn(pdf::PDFPriceListColumn::Price) < 0)
    {
        summary = tr("Choose the column of the prices and the column of the catalog numbers (or of the descriptions, which are matched to the names of the cost items).");
    }
    else
    {
        summary = tr("%1 prices changed, %2 new items, %3 same prices, %4 not in the library, %5 skipped.")
                      .arg(m_result.getCount(Status::Updated))
                      .arg(m_result.getCount(Status::New))
                      .arg(m_result.getCount(Status::Unchanged))
                      .arg(m_result.getCount(Status::NotInLibrary))
                      .arg(m_result.getCount(Status::Invalid) + m_result.getCount(Status::Duplicate) + m_result.getCount(Status::UnitMismatch));

        if (m_result.getCount(Status::Updated) == 0 && m_result.getCount(Status::Unchanged) == 0 && m_result.getCount(Status::NotInLibrary) > 0)
        {
            summary += QLatin1Char(' ') + tr("No cost item has a catalog number of the list - type the catalog numbers into the cost items, or add the rows as new items.");
        }

        const int largeChangeCount = int(std::count_if(m_result.changes.cbegin(), m_result.changes.cend(), [](const pdf::PDFPriceListChange& change) { return change.isLargeChange && change.isApplied(); }));
        if (largeChangeCount > 0)
        {
            summary += QLatin1Char(' ') + tr("%n new price(s) are more than 10 times higher or lower than the old ones - check the column of the unit (E, C, M).", nullptr, largeChangeCount);
        }
    }
    m_summaryLabel->setText(summary);
    m_importButton->setEnabled(getAppliedCount() > 0);
}

const pdf::PDFPriceListSheet* PDFPriceListImportDialog::getSheet() const
{
    const int index = m_sheetComboBox->currentIndex();
    return (index >= 0 && index < int(m_sheets.size())) ? &m_sheets[index] : nullptr;
}

}   // namespace pdfviewer
