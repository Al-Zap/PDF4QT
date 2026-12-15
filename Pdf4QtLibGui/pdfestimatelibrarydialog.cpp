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

#include "pdfestimatelibrarydialog.h"
#include "pdfpricelistimportdialog.h"
#include "pdfwidgetutils.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QSettings>
#include <QTabWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QListWidget>
#include <QMessageBox>
#include <QFileDialog>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QStandardPaths>
#include <QDialogButtonBox>

namespace pdfviewer
{

/// Helper functions of the editor of the price library
class PDFEstimateLibraryDialogHelper
{
public:
    PDFEstimateLibraryDialogHelper() = delete;

    enum ItemColumn
    {
        ItemColumnName,
        ItemColumnCategory,
        ItemColumnUnit,
        ItemColumnUnitCost,
        ItemColumnCatalogNumber,
        ItemColumnSupplier,
        ItemColumnPriceDate,
        ItemColumnCount
    };

    enum ComponentColumn
    {
        ComponentColumnItem,
        ComponentColumnQuantity,
        ComponentColumnUnit,
        ComponentColumnUnitCost,
        ComponentColumnExtended,
        ComponentColumnCount
    };

    /// Creates a spin box of an amount of money
    static QDoubleSpinBox* createMoneySpinBox(QWidget* parent);

    /// Creates a read only cell of a table
    static QTableWidgetItem* createReadOnlyCell(const QString& text);

    /// Returns the units offered for the basis
    static QStringList getUnits(pdf::PDFAssemblyBasis basis);

    /// Returns the tooltip of the price of the item (supplier, date and the earlier prices)
    static QString getPriceToolTip(const pdf::PDFCostItem& item);

    /// Returns the text of the date of the price
    static QString getPriceDateText(const QDate& date);
};

QString PDFEstimateLibraryDialogHelper::getPriceDateText(const QDate& date)
{
    return date.isValid() ? QLocale().toString(date, QLocale::ShortFormat) : PDFEstimateLibraryDialog::tr("Unknown");
}

QString PDFEstimateLibraryDialogHelper::getPriceToolTip(const pdf::PDFCostItem& item)
{
    QStringList lines;
    QString current = PDFEstimateLibraryDialog::tr("%1 since %2").arg(pdf::PDFPriceListImport::formatUnitCost(item.unitCost), getPriceDateText(item.priceDate));
    if (!item.supplier.isEmpty())
    {
        current += QString(" (%1)").arg(item.supplier);
    }
    lines << current;

    if (!item.priceHistory.empty())
    {
        lines << PDFEstimateLibraryDialog::tr("Earlier prices:");
        for (auto it = item.priceHistory.crbegin(); it != item.priceHistory.crend(); ++it)
        {
            QString line = QString("  %1  %2").arg(getPriceDateText(it->date), pdf::PDFPriceListImport::formatUnitCost(it->unitCost));
            if (!it->supplier.isEmpty())
            {
                line += QString(" (%1)").arg(it->supplier);
            }
            lines << line;
        }
    }

    return lines.join('\n');
}

QDoubleSpinBox* PDFEstimateLibraryDialogHelper::createMoneySpinBox(QWidget* parent)
{
    QDoubleSpinBox* spinBox = new QDoubleSpinBox(parent);
    spinBox->setRange(0.0, 1.0e9);
    spinBox->setDecimals(2);
    spinBox->setGroupSeparatorShown(true);
    spinBox->setFrame(false);
    spinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return spinBox;
}

QTableWidgetItem* PDFEstimateLibraryDialogHelper::createReadOnlyCell(const QString& text)
{
    QTableWidgetItem* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

QStringList PDFEstimateLibraryDialogHelper::getUnits(pdf::PDFAssemblyBasis basis)
{
    switch (basis)
    {
        case pdf::PDFAssemblyBasis::Length:
            return { QStringLiteral("ft"), QStringLiteral("yd"), QStringLiteral("m") };
        case pdf::PDFAssemblyBasis::Area:
            return { QStringLiteral("sq ft"), QStringLiteral("sq yd"), QStringLiteral("sq m") };
        default:
            break;
    }

    return { };
}

PDFEstimateLibraryDialog::PDFEstimateLibraryDialog(pdf::PDFEstimateLibrary library, QWidget* parent) :
    BaseClass(parent),
    m_library(std::move(library))
{
    setObjectName("estimateLibraryDialog");
    setWindowTitle(tr("Price Library"));

    m_tabWidget = new QTabWidget(this);
    m_tabWidget->setObjectName("estimateLibraryTabWidget");

    // Page of the cost items
    QWidget* itemsPage = new QWidget(m_tabWidget);
    m_itemsTable = new QTableWidget(itemsPage);
    m_itemsTable->setObjectName("costItemsTable");
    m_itemsTable->setColumnCount(PDFEstimateLibraryDialogHelper::ItemColumnCount);
    m_itemsTable->setHorizontalHeaderLabels({ tr("Name"), tr("Category"), tr("Unit"), tr("Unit Cost"), tr("Catalog No."), tr("Supplier"), tr("Price Date") });
    m_itemsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_itemsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_itemsTable->verticalHeader()->hide();
    m_itemsTable->horizontalHeader()->setSectionResizeMode(PDFEstimateLibraryDialogHelper::ItemColumnName, QHeaderView::Stretch);
    const int characterWidth = fontMetrics().averageCharWidth();
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnCategory, characterWidth * 16);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnUnit, characterWidth * 8);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnUnitCost, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnCatalogNumber, characterWidth * 20);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnSupplier, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnPriceDate, characterWidth * 14);

    QPushButton* addItemButton = new QPushButton(tr("Add Item"), itemsPage);
    addItemButton->setObjectName("addCostItemButton");
    QPushButton* removeItemButton = new QPushButton(tr("Delete Item"), itemsPage);
    removeItemButton->setObjectName("removeCostItemButton");
    QPushButton* importPriceListButton = new QPushButton(tr("Import Price List..."), itemsPage);
    importPriceListButton->setObjectName("importPriceListButton");
    importPriceListButton->setToolTip(tr("Update the unit costs from a supplier quote or price list (Excel or CSV), matched by the catalog numbers of the items"));
    QLabel* itemsHintLabel = new QLabel(tr("Materials, labor (cost per hour), equipment and subcontracts with their unit costs. Assemblies use them. "
                                           "A price list of a supplier updates the items by their catalog numbers; the earlier prices are kept (hover over a price)."), itemsPage);
    itemsHintLabel->setWordWrap(true);

    QSettings settings;
    m_oldPricesCheckBox = new QCheckBox(tr("Only prices older than"), itemsPage);
    m_oldPricesCheckBox->setObjectName("oldPricesCheckBox");
    m_oldPricesCheckBox->setToolTip(tr("Show only the items, whose price is older than the number of days or has no date"));
    m_oldPricesDaysSpinBox = new QSpinBox(itemsPage);
    m_oldPricesDaysSpinBox->setObjectName("oldPricesDaysSpinBox");
    m_oldPricesDaysSpinBox->setRange(1, 3650);
    m_oldPricesDaysSpinBox->setSuffix(tr(" days"));
    m_oldPricesDaysSpinBox->setValue(settings.value("PriceListImport/oldPriceDays", 90).toInt());

    QHBoxLayout* itemsButtonsLayout = new QHBoxLayout();
    itemsButtonsLayout->addWidget(addItemButton);
    itemsButtonsLayout->addWidget(removeItemButton);
    itemsButtonsLayout->addWidget(importPriceListButton);
    itemsButtonsLayout->addStretch();
    itemsButtonsLayout->addWidget(m_oldPricesCheckBox);
    itemsButtonsLayout->addWidget(m_oldPricesDaysSpinBox);

    QVBoxLayout* itemsLayout = new QVBoxLayout(itemsPage);
    itemsLayout->addWidget(itemsHintLabel);
    itemsLayout->addWidget(m_itemsTable);
    itemsLayout->addLayout(itemsButtonsLayout);

    // Page of the assemblies
    QWidget* assembliesPage = new QWidget(m_tabWidget);
    m_assembliesList = new QListWidget(assembliesPage);
    m_assembliesList->setObjectName("assembliesList");
    m_assembliesList->setMinimumWidth(characterWidth * 28);
    QPushButton* addAssemblyButton = new QPushButton(tr("New"), assembliesPage);
    addAssemblyButton->setObjectName("addAssemblyButton");
    QPushButton* removeAssemblyButton = new QPushButton(tr("Delete"), assembliesPage);
    removeAssemblyButton->setObjectName("removeAssemblyButton");

    QHBoxLayout* assemblyButtonsLayout = new QHBoxLayout();
    assemblyButtonsLayout->addWidget(addAssemblyButton);
    assemblyButtonsLayout->addWidget(removeAssemblyButton);
    assemblyButtonsLayout->addStretch();

    QVBoxLayout* assemblyListLayout = new QVBoxLayout();
    assemblyListLayout->addWidget(m_assembliesList);
    assemblyListLayout->addLayout(assemblyButtonsLayout);

    m_assemblyEditor = new QWidget(assembliesPage);
    m_assemblyNameEdit = new QLineEdit(m_assemblyEditor);
    m_assemblyNameEdit->setObjectName("assemblyNameEdit");
    m_assemblyNameEdit->setPlaceholderText(tr("Fixture type or subject, e.g. SL1 or Trench"));
    m_basisComboBox = new QComboBox(m_assemblyEditor);
    m_basisComboBox->setObjectName("assemblyBasisComboBox");
    for (int i = 0; i < int(pdf::PDFAssemblyBasis::LastBasis); ++i)
    {
        m_basisComboBox->addItem(pdf::PDFEstimator::getBasisName(pdf::PDFAssemblyBasis(i)), i);
    }
    m_unitComboBox = new QComboBox(m_assemblyEditor);
    m_unitComboBox->setObjectName("assemblyUnitComboBox");
    m_unitComboBox->setEditable(true);
    m_columnComboBox = new QComboBox(m_assemblyEditor);
    m_columnComboBox->setObjectName("assemblyColumnComboBox");
    m_columnComboBox->setEditable(true);
    m_columnComboBox->setToolTip(tr("Custom column of the Markups List, whose total is the quantity (for example Trench Volume)"));

    QLabel* assemblyHintLabel = new QLabel(tr("The name is matched with the fixture type of the counted fixtures or with the subject of the measurements in the takeoff."), m_assemblyEditor);
    assemblyHintLabel->setWordWrap(true);

    QFormLayout* assemblyFormLayout = new QFormLayout();
    assemblyFormLayout->addRow(tr("Name:"), m_assemblyNameEdit);
    assemblyFormLayout->addRow(tr("Priced:"), m_basisComboBox);
    assemblyFormLayout->addRow(tr("Column:"), m_columnComboBox);
    assemblyFormLayout->addRow(tr("Unit:"), m_unitComboBox);

    m_componentsTable = new QTableWidget(m_assemblyEditor);
    m_componentsTable->setObjectName("assemblyComponentsTable");
    m_componentsTable->setColumnCount(PDFEstimateLibraryDialogHelper::ComponentColumnCount);
    m_componentsTable->setHorizontalHeaderLabels({ tr("Item"), tr("Qty per Unit"), tr("Unit"), tr("Unit Cost"), tr("Extended") });
    m_componentsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_componentsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_componentsTable->verticalHeader()->hide();
    m_componentsTable->horizontalHeader()->setSectionResizeMode(PDFEstimateLibraryDialogHelper::ComponentColumnItem, QHeaderView::Stretch);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnQuantity, characterWidth * 14);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnUnit, characterWidth * 6);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost, characterWidth * 12);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnExtended, characterWidth * 12);

    m_addComponentComboBox = new QComboBox(m_assemblyEditor);
    m_addComponentComboBox->setObjectName("addComponentComboBox");
    m_addComponentComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_addComponentComboBox->setMinimumContentsLength(20);
    QPushButton* addComponentButton = new QPushButton(tr("Add to Assembly"), m_assemblyEditor);
    addComponentButton->setObjectName("addComponentButton");
    QPushButton* removeComponentButton = new QPushButton(tr("Remove"), m_assemblyEditor);
    removeComponentButton->setObjectName("removeComponentButton");

    QHBoxLayout* componentButtonsLayout = new QHBoxLayout();
    componentButtonsLayout->addWidget(m_addComponentComboBox, 1);
    componentButtonsLayout->addWidget(addComponentButton);
    componentButtonsLayout->addWidget(removeComponentButton);

    m_unitPriceLabel = new QLabel(m_assemblyEditor);
    m_unitPriceLabel->setObjectName("assemblyUnitPriceLabel");
    QFont boldFont = m_unitPriceLabel->font();
    boldFont.setBold(true);
    m_unitPriceLabel->setFont(boldFont);

    QVBoxLayout* assemblyEditorLayout = new QVBoxLayout(m_assemblyEditor);
    assemblyEditorLayout->setContentsMargins(0, 0, 0, 0);
    assemblyEditorLayout->addLayout(assemblyFormLayout);
    assemblyEditorLayout->addWidget(assemblyHintLabel);
    assemblyEditorLayout->addWidget(m_componentsTable, 1);
    assemblyEditorLayout->addLayout(componentButtonsLayout);
    assemblyEditorLayout->addWidget(m_unitPriceLabel);

    QHBoxLayout* assembliesLayout = new QHBoxLayout(assembliesPage);
    assembliesLayout->addLayout(assemblyListLayout);
    assembliesLayout->addWidget(m_assemblyEditor, 1);

    m_tabWidget->addTab(assembliesPage, tr("Assemblies"));
    m_tabWidget->addTab(itemsPage, tr("Cost Items"));

    // Rates of the estimate
    m_taxSpinBox = new QDoubleSpinBox(this);
    m_taxSpinBox->setObjectName("materialTaxSpinBox");
    m_taxSpinBox->setRange(0.0, 100.0);
    m_taxSpinBox->setDecimals(3);
    m_taxSpinBox->setSuffix(tr(" %"));
    m_taxSpinBox->setValue(m_library.materialTaxPercent);
    m_markupSpinBox = new QDoubleSpinBox(this);
    m_markupSpinBox->setObjectName("markupSpinBox");
    m_markupSpinBox->setRange(0.0, 1000.0);
    m_markupSpinBox->setDecimals(2);
    m_markupSpinBox->setSuffix(tr(" %"));
    m_markupSpinBox->setValue(m_library.markupPercent);

    QHBoxLayout* ratesLayout = new QHBoxLayout();
    ratesLayout->addWidget(new QLabel(tr("Sales tax on material:"), this));
    ratesLayout->addWidget(m_taxSpinBox);
    ratesLayout->addSpacing(characterWidth * 3);
    ratesLayout->addWidget(new QLabel(tr("Overhead and profit:"), this));
    ratesLayout->addWidget(m_markupSpinBox);
    ratesLayout->addStretch();

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* exampleButton = buttonBox->addButton(tr("Add Example"), QDialogButtonBox::ResetRole);
    exampleButton->setObjectName("addExampleButton");
    exampleButton->setToolTip(tr("Add example items and assemblies of a site lighting contractor (pole light, wall pack, pull box, trench). Replace the placeholder prices by your own."));
    QPushButton* importButton = buttonBox->addButton(tr("Import..."), QDialogButtonBox::ResetRole);
    QPushButton* exportButton = buttonBox->addButton(tr("Export..."), QDialogButtonBox::ResetRole);

    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->addWidget(m_tabWidget, 1);
    layout->addLayout(ratesLayout);
    layout->addWidget(buttonBox);

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFEstimateLibraryDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFEstimateLibraryDialog::reject);
    connect(exampleButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::addExample);
    connect(importButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onImportClicked);
    connect(exportButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onExportClicked);
    connect(addItemButton, &QPushButton::clicked, this, [this]()
    {
        addItem();
        const int row = m_itemsTable->rowCount() - 1;
        m_itemsTable->setCurrentCell(row, PDFEstimateLibraryDialogHelper::ItemColumnName);
        m_itemsTable->editItem(m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnName));
    });
    connect(removeItemButton, &QPushButton::clicked, this, [this]() { removeItem(m_itemsTable->currentRow()); });
    connect(importPriceListButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onImportPriceListClicked);
    connect(m_oldPricesCheckBox, &QCheckBox::toggled, this, &PDFEstimateLibraryDialog::updateOldPrices);
    connect(m_oldPricesDaysSpinBox, &QSpinBox::valueChanged, this, [this](int days)
    {
        QSettings daysSettings;
        daysSettings.setValue("PriceListImport/oldPriceDays", days);
        updateOldPrices();
    });
    connect(addAssemblyButton, &QPushButton::clicked, this, [this]()
    {
        addAssembly(tr("New Assembly"));
        m_assemblyNameEdit->setFocus();
        m_assemblyNameEdit->selectAll();
    });
    connect(removeAssemblyButton, &QPushButton::clicked, this, [this]() { removeAssembly(m_assembliesList->currentRow()); });
    connect(addComponentButton, &QPushButton::clicked, this, [this]() { addComponent(m_addComponentComboBox->currentData().toString()); });
    connect(removeComponentButton, &QPushButton::clicked, this, [this]() { removeComponent(m_componentsTable->currentRow()); });
    connect(m_itemsTable, &QTableWidget::cellChanged, this, &PDFEstimateLibraryDialog::onItemCellChanged);
    connect(m_assembliesList, &QListWidget::currentRowChanged, this, &PDFEstimateLibraryDialog::onAssemblySelectionChanged);
    connect(m_assemblyNameEdit, &QLineEdit::textEdited, this, &PDFEstimateLibraryDialog::onAssemblyNameEdited);
    connect(m_basisComboBox, &QComboBox::currentIndexChanged, this, &PDFEstimateLibraryDialog::onBasisChanged);
    connect(m_unitComboBox, &QComboBox::currentTextChanged, this, &PDFEstimateLibraryDialog::onUnitEdited);
    connect(m_columnComboBox, &QComboBox::currentTextChanged, this, &PDFEstimateLibraryDialog::onColumnEdited);
    connect(m_taxSpinBox, &QDoubleSpinBox::valueChanged, this, [this](double value) { m_library.materialTaxPercent = value; });
    connect(m_markupSpinBox, &QDoubleSpinBox::valueChanged, this, [this](double value) { m_library.markupPercent = value; });

    updateItemsTable();
    updateAssembliesList();
    if (m_assembliesList->count() > 0)
    {
        m_assembliesList->setCurrentRow(0);
    }
    updateAssemblyEditor();

    pdf::PDFWidgetUtils::style(this);
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(820, 540)));
}

PDFEstimateLibraryDialog::~PDFEstimateLibraryDialog() = default;

QString PDFEstimateLibraryDialog::addItem(const QString& name, pdf::PDFCostCategory category, const QString& unit, pdf::PDFReal unitCost)
{
    pdf::PDFCostItem item;
    item.id = pdf::PDFEstimateLibrary::createId();
    item.name = name.isEmpty() ? tr("New Item") : name;
    item.category = category;
    item.unit = unit.isEmpty() ? pdf::PDFEstimator::getDefaultUnit(pdf::PDFAssemblyBasis::Count) : unit;
    item.unitCost = unitCost;
    m_library.items.push_back(item);

    updateItemsTable();
    updateComponentsTable();
    return item.id;
}

void PDFEstimateLibraryDialog::removeItem(int row)
{
    if (row < 0 || size_t(row) >= m_library.items.size())
    {
        return;
    }

    m_library.removeItem(m_library.items[row].id);
    updateItemsTable();
    updateAssembliesList();
    updateComponentsTable();
}

QString PDFEstimateLibraryDialog::addAssembly(const QString& name, pdf::PDFAssemblyBasis basis, const QString& unit)
{
    pdf::PDFAssembly assembly;
    assembly.id = pdf::PDFEstimateLibrary::createId();
    assembly.name = name;
    assembly.basis = basis;
    assembly.unit = (basis == pdf::PDFAssemblyBasis::Count) ? QString() : (unit.isEmpty() ? pdf::PDFEstimator::getDefaultUnit(basis) : unit);
    m_library.assemblies.push_back(assembly);

    updateAssembliesList();
    selectAssembly(assembly.id);
    return assembly.id;
}

void PDFEstimateLibraryDialog::removeAssembly(int row)
{
    if (row < 0 || size_t(row) >= m_library.assemblies.size())
    {
        return;
    }

    m_library.assemblies.erase(std::next(m_library.assemblies.begin(), row));
    updateAssembliesList();
    m_assembliesList->setCurrentRow(qMin(row, m_assembliesList->count() - 1));
    updateAssemblyEditor();
}

void PDFEstimateLibraryDialog::selectAssembly(const QString& id)
{
    auto it = std::find_if(m_library.assemblies.cbegin(), m_library.assemblies.cend(), [&id](const pdf::PDFAssembly& assembly) { return assembly.id == id; });
    if (it != m_library.assemblies.cend())
    {
        m_tabWidget->setCurrentIndex(0);
        m_assembliesList->setCurrentRow(int(std::distance(m_library.assemblies.cbegin(), it)));
        updateAssemblyEditor();
    }
}

void PDFEstimateLibraryDialog::addComponent(const QString& itemId, pdf::PDFReal quantity)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (!assembly || !m_library.findItem(itemId))
    {
        return;
    }

    assembly->components.push_back(pdf::PDFAssemblyComponent{ itemId, quantity });
    updateComponentsTable();
    m_componentsTable->setCurrentCell(m_componentsTable->rowCount() - 1, PDFEstimateLibraryDialogHelper::ComponentColumnQuantity);
}

void PDFEstimateLibraryDialog::removeComponent(int row)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (!assembly || row < 0 || size_t(row) >= assembly->components.size())
    {
        return;
    }

    assembly->components.erase(std::next(assembly->components.begin(), row));
    updateComponentsTable();
}

void PDFEstimateLibraryDialog::addExample()
{
    pdf::PDFEstimateLibrary example = pdf::PDFEstimateLibrary::createExample();
    for (pdf::PDFCostItem& item : example.items)
    {
        m_library.items.push_back(std::move(item));
    }
    for (pdf::PDFAssembly& assembly : example.assemblies)
    {
        m_library.assemblies.push_back(std::move(assembly));
    }

    updateItemsTable();
    updateAssembliesList();
    if (m_assembliesList->currentRow() < 0 && m_assembliesList->count() > 0)
    {
        m_assembliesList->setCurrentRow(0);
    }
    updateAssemblyEditor();
}

const pdf::PDFAssembly* PDFEstimateLibraryDialog::getSelectedAssembly() const
{
    const int row = m_assembliesList->currentRow();
    return (row >= 0 && size_t(row) < m_library.assemblies.size()) ? &m_library.assemblies[row] : nullptr;
}

pdf::PDFAssembly* PDFEstimateLibraryDialog::getSelectedAssemblyMutable()
{
    const int row = m_assembliesList->currentRow();
    return (row >= 0 && size_t(row) < m_library.assemblies.size()) ? &m_library.assemblies[row] : nullptr;
}

void PDFEstimateLibraryDialog::updateItemsTable()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const int currentRow = m_itemsTable->currentRow();
    m_itemsTable->setRowCount(int(m_library.items.size()));

    for (int row = 0; row < int(m_library.items.size()); ++row)
    {
        const pdf::PDFCostItem& item = m_library.items[row];
        const QString itemId = item.id;

        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnName, new QTableWidgetItem(item.name));
        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnUnit, new QTableWidgetItem(item.unit));
        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnCatalogNumber, new QTableWidgetItem(item.catalogNumber));
        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnSupplier, new QTableWidgetItem(item.supplier));
        QTableWidgetItem* dateCell = PDFEstimateLibraryDialogHelper::createReadOnlyCell(PDFEstimateLibraryDialogHelper::getPriceDateText(item.priceDate));
        dateCell->setToolTip(PDFEstimateLibraryDialogHelper::getPriceToolTip(item));
        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnPriceDate, dateCell);

        QComboBox* categoryComboBox = new QComboBox(m_itemsTable);
        categoryComboBox->setFrame(false);
        for (int i = 0; i < int(pdf::PDFCostCategory::LastCategory); ++i)
        {
            categoryComboBox->addItem(pdf::PDFEstimator::getCategoryName(pdf::PDFCostCategory(i)), i);
        }
        categoryComboBox->setCurrentIndex(int(item.category));
        connect(categoryComboBox, &QComboBox::currentIndexChanged, this, [this, itemId](int index)
        {
            auto it = std::find_if(m_library.items.begin(), m_library.items.end(), [&itemId](const pdf::PDFCostItem& costItem) { return costItem.id == itemId; });
            if (it != m_library.items.end() && index >= 0)
            {
                it->category = pdf::PDFCostCategory(index);
            }
        });
        m_itemsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnCategory, categoryComboBox);

        QDoubleSpinBox* costSpinBox = PDFEstimateLibraryDialogHelper::createMoneySpinBox(m_itemsTable);
        costSpinBox->setDecimals(pdf::PDFPriceListImport::getUnitCostDecimals(item.unitCost));  // wire of $0.152 per foot
        costSpinBox->setValue(item.unitCost);
        costSpinBox->setToolTip(PDFEstimateLibraryDialogHelper::getPriceToolTip(item));
        connect(costSpinBox, &QDoubleSpinBox::valueChanged, this, [this, itemId](double value)
        {
            auto it = std::find_if(m_library.items.begin(), m_library.items.end(), [&itemId](const pdf::PDFCostItem& costItem) { return costItem.id == itemId; });
            if (it != m_library.items.end())
            {
                // The first change of the price in the dialog keeps the earlier price in the
                // history and dates the price today, further changes only correct it
                if (m_pricedItemIds.insert(itemId).second)
                {
                    it->setPrice(value, QDate::currentDate(), it->supplier);
                }
                else
                {
                    it->unitCost = value;
                }
                updateItemPriceCells(int(std::distance(m_library.items.begin(), it)));
                updateComponentsTable();
                updateAssembliesList();
            }
        });
        m_itemsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnUnitCost, costSpinBox);
    }

    if (currentRow >= 0 && currentRow < m_itemsTable->rowCount())
    {
        m_itemsTable->setCurrentCell(currentRow, 0);
    }

    updateOldPrices();

    // Items offered for the assembly
    const QString currentItemId = m_addComponentComboBox->currentData().toString();
    m_addComponentComboBox->clear();
    for (const pdf::PDFCostItem& item : m_library.items)
    {
        m_addComponentComboBox->addItem(QString("%1 (%2 / %3)").arg(item.name, pdf::PDFPriceListImport::formatUnitCost(item.unitCost), item.unit), item.id);
    }
    const int currentItemIndex = m_addComponentComboBox->findData(currentItemId);
    if (currentItemIndex >= 0)
    {
        m_addComponentComboBox->setCurrentIndex(currentItemIndex);
    }
}

QString PDFEstimateLibraryDialog::getAssemblyText(const pdf::PDFAssembly& assembly) const
{
    return tr("%1 - %2 / %3").arg(assembly.name, pdf::PDFEstimator::formatCurrency(m_library.getUnitPrice(assembly)), pdf::PDFEstimator::getAssemblyUnit(assembly));
}

void PDFEstimateLibraryDialog::updateAssembliesList()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const int currentRow = m_assembliesList->currentRow();
    if (m_assembliesList->count() != int(m_library.assemblies.size()))
    {
        m_assembliesList->clear();
        for (const pdf::PDFAssembly& assembly : m_library.assemblies)
        {
            m_assembliesList->addItem(getAssemblyText(assembly));
        }
        m_assembliesList->setCurrentRow(qMin(currentRow, m_assembliesList->count() - 1));
    }
    else
    {
        for (int i = 0; i < m_assembliesList->count(); ++i)
        {
            m_assembliesList->item(i)->setText(getAssemblyText(m_library.assemblies[i]));
        }
    }
}

void PDFEstimateLibraryDialog::updateAssemblyEditor()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const pdf::PDFAssembly* assembly = getSelectedAssembly();
    m_assemblyEditor->setEnabled(assembly != nullptr);

    m_assemblyNameEdit->setText(assembly ? assembly->name : QString());
    m_basisComboBox->setCurrentIndex(assembly ? int(assembly->basis) : 0);
    updateUnitComboBox();
    updateComponentsTable();
}

void PDFEstimateLibraryDialog::updateUnitComboBox()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const pdf::PDFAssembly* assembly = getSelectedAssembly();
    const pdf::PDFAssemblyBasis basis = assembly ? assembly->basis : pdf::PDFAssemblyBasis::Count;

    m_unitComboBox->clear();
    m_unitComboBox->addItems(PDFEstimateLibraryDialogHelper::getUnits(basis));
    m_unitComboBox->setEnabled(basis != pdf::PDFAssemblyBasis::Count);
    m_unitComboBox->setEditText(assembly ? pdf::PDFEstimator::getAssemblyUnit(*assembly) : QString());

    m_columnComboBox->clear();
    for (const auto& [name, unit] : m_columns)
    {
        m_columnComboBox->addItem(name);
    }
    m_columnComboBox->setEnabled(basis == pdf::PDFAssemblyBasis::Column);
    m_columnComboBox->setEditText(assembly && basis == pdf::PDFAssemblyBasis::Column ? assembly->column : QString());
}

void PDFEstimateLibraryDialog::setColumns(const std::vector<std::pair<QString, QString>>& columns)
{
    m_columns = columns;
    updateUnitComboBox();
}

void PDFEstimateLibraryDialog::onColumnEdited(const QString& text)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (m_updating || !assembly || assembly->basis != pdf::PDFAssemblyBasis::Column)
    {
        return;
    }

    assembly->column = text.trimmed();

    // The unit of the column is the unit of the assembly
    for (const auto& [name, unit] : m_columns)
    {
        if (name.compare(assembly->column, Qt::CaseInsensitive) == 0 && !unit.isEmpty())
        {
            assembly->unit = unit;
            pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
            m_unitComboBox->setEditText(unit);
            break;
        }
    }

    updateUnitPrice();
}

void PDFEstimateLibraryDialog::updateComponentsTable()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const pdf::PDFAssembly* assembly = getSelectedAssembly();
    const int componentCount = assembly ? int(assembly->components.size()) : 0;
    const int currentRow = m_componentsTable->currentRow();
    m_componentsTable->setRowCount(componentCount);

    for (int row = 0; row < componentCount; ++row)
    {
        const pdf::PDFAssemblyComponent& component = assembly->components[row];
        const pdf::PDFCostItem* item = m_library.findItem(component.itemId);

        QComboBox* itemComboBox = new QComboBox(m_componentsTable);
        itemComboBox->setFrame(false);
        for (const pdf::PDFCostItem& costItem : m_library.items)
        {
            itemComboBox->addItem(costItem.name, costItem.id);
        }
        itemComboBox->setCurrentIndex(itemComboBox->findData(component.itemId));
        connect(itemComboBox, &QComboBox::currentIndexChanged, this, [this, row, itemComboBox](int)
        {
            pdf::PDFAssembly* selectedAssembly = getSelectedAssemblyMutable();
            if (selectedAssembly && size_t(row) < selectedAssembly->components.size())
            {
                selectedAssembly->components[row].itemId = itemComboBox->currentData().toString();
                const pdf::PDFCostItem* costItem = m_library.findItem(selectedAssembly->components[row].itemId);
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnit)->setText(costItem ? costItem->unit : QString());
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost)->setText(costItem ? pdf::PDFPriceListImport::formatUnitCost(costItem->unitCost) : QString());
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(costItem ? pdf::PDFEstimator::formatCurrency(costItem->unitCost * selectedAssembly->components[row].quantity) : QString());
                updateUnitPrice();
            }
        });
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnItem, itemComboBox);

        QDoubleSpinBox* quantitySpinBox = new QDoubleSpinBox(m_componentsTable);
        quantitySpinBox->setFrame(false);
        quantitySpinBox->setRange(0.0, 1.0e6);
        quantitySpinBox->setDecimals(4);
        quantitySpinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
        quantitySpinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        quantitySpinBox->setValue(component.quantity);
        connect(quantitySpinBox, &QDoubleSpinBox::valueChanged, this, [this, row](double value)
        {
            pdf::PDFAssembly* selectedAssembly = getSelectedAssemblyMutable();
            if (selectedAssembly && size_t(row) < selectedAssembly->components.size())
            {
                selectedAssembly->components[row].quantity = value;
                const pdf::PDFCostItem* costItem = m_library.findItem(selectedAssembly->components[row].itemId);
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(costItem ? pdf::PDFEstimator::formatCurrency(costItem->unitCost * value) : QString());
                updateUnitPrice();
            }
        });
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnQuantity, quantitySpinBox);

        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnit, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? item->unit : QString()));
        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? pdf::PDFPriceListImport::formatUnitCost(item->unitCost) : QString()));
        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? pdf::PDFEstimator::formatCurrency(item->unitCost * component.quantity) : QString()));
    }

    if (currentRow >= 0 && currentRow < componentCount)
    {
        m_componentsTable->setCurrentCell(currentRow, 0);
    }

    updateUnitPrice();
}

void PDFEstimateLibraryDialog::updateUnitPrice()
{
    const pdf::PDFAssembly* assembly = getSelectedAssembly();
    if (!assembly)
    {
        m_unitPriceLabel->clear();
        return;
    }

    m_unitPriceLabel->setText(tr("Price per %1: %2").arg(pdf::PDFEstimator::getAssemblyUnit(*assembly), pdf::PDFEstimator::formatCurrency(m_library.getUnitPrice(*assembly))));

    const int row = m_assembliesList->currentRow();
    if (QListWidgetItem* listItem = m_assembliesList->item(row))
    {
        listItem->setText(getAssemblyText(*assembly));
    }
}

void PDFEstimateLibraryDialog::onItemCellChanged(int row, int column)
{
    if (m_updating || row < 0 || size_t(row) >= m_library.items.size())
    {
        return;
    }

    const QString text = m_itemsTable->item(row, column) ? m_itemsTable->item(row, column)->text().trimmed() : QString();
    pdf::PDFCostItem& item = m_library.items[row];

    switch (column)
    {
        case PDFEstimateLibraryDialogHelper::ItemColumnName:
            if (!text.isEmpty())
            {
                item.name = text;
            }
            break;

        case PDFEstimateLibraryDialogHelper::ItemColumnUnit:
            item.unit = text;
            break;

        case PDFEstimateLibraryDialogHelper::ItemColumnCatalogNumber:
            item.catalogNumber = text;
            return;

        case PDFEstimateLibraryDialogHelper::ItemColumnSupplier:
            item.supplier = text;
            updateItemPriceCells(row);
            return;

        default:
            return;
    }

    updateComponentsTable();
}

void PDFEstimateLibraryDialog::onAssemblySelectionChanged()
{
    if (!m_updating)
    {
        updateAssemblyEditor();
    }
}

void PDFEstimateLibraryDialog::onAssemblyNameEdited(const QString& text)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (m_updating || !assembly)
    {
        return;
    }

    assembly->name = text.trimmed();
    updateUnitPrice();
}

void PDFEstimateLibraryDialog::onBasisChanged(int index)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (m_updating || !assembly || index < 0)
    {
        return;
    }

    assembly->basis = pdf::PDFAssemblyBasis(m_basisComboBox->itemData(index).toInt());
    assembly->unit = (assembly->basis == pdf::PDFAssemblyBasis::Count) ? QString() : pdf::PDFEstimator::getDefaultUnit(assembly->basis);
    if (assembly->basis == pdf::PDFAssemblyBasis::Column && assembly->column.isEmpty() && !m_columns.empty())
    {
        assembly->column = m_columns.front().first;
        assembly->unit = m_columns.front().second;
    }
    updateUnitComboBox();
    updateUnitPrice();
}

void PDFEstimateLibraryDialog::onUnitEdited(const QString& text)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (m_updating || !assembly || assembly->basis == pdf::PDFAssemblyBasis::Count)
    {
        return;
    }

    assembly->unit = text.trimmed();
    updateUnitPrice();
}

void PDFEstimateLibraryDialog::onImportClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Price Library"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), tr("Price library (*.json)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QFile file(fileName);
    bool ok = false;
    pdf::PDFEstimateLibrary library;
    if (file.open(QFile::ReadOnly))
    {
        library = pdf::PDFEstimateLibrary::fromJson(file.readAll(), &ok);
    }

    if (!ok)
    {
        QMessageBox::critical(this, tr("Import Price Library"), tr("The file '%1' is not a price library.").arg(QDir::toNativeSeparators(fileName)));
        return;
    }

    // Items and assemblies of the file are added, the ones already in the library (same id) are replaced
    for (const pdf::PDFCostItem& item : library.items)
    {
        auto it = std::find_if(m_library.items.begin(), m_library.items.end(), [&item](const pdf::PDFCostItem& existingItem) { return existingItem.id == item.id; });
        if (it != m_library.items.end())
        {
            *it = item;
        }
        else
        {
            m_library.items.push_back(item);
        }
    }
    for (const pdf::PDFAssembly& assembly : library.assemblies)
    {
        auto it = std::find_if(m_library.assemblies.begin(), m_library.assemblies.end(), [&assembly](const pdf::PDFAssembly& existingAssembly) { return existingAssembly.id == assembly.id; });
        if (it != m_library.assemblies.end())
        {
            *it = assembly;
        }
        else
        {
            m_library.assemblies.push_back(assembly);
        }
    }

    updateItemsTable();
    updateAssembliesList();
    updateAssemblyEditor();
}

void PDFEstimateLibraryDialog::onExportClicked()
{
    const QString defaultFileName = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(tr("Price Library.json"));
    const QString fileName = QFileDialog::getSaveFileName(this, tr("Export Price Library"), defaultFileName, tr("Price library (*.json)"));
    if (!fileName.isEmpty() && !pdf::PDFEstimateLibrary::save(m_library, fileName))
    {
        QMessageBox::critical(this, tr("Export Price Library"), tr("Can't write the file '%1'.").arg(QDir::toNativeSeparators(fileName)));
    }
}

int PDFEstimateLibraryDialog::importPriceList(const pdf::PDFPriceListImportResult& result, const pdf::PDFPriceListImportSettings& settings)
{
    const int changedItems = pdf::PDFPriceListImport::apply(m_library, result, settings);
    for (const pdf::PDFPriceListChange& change : result.changes)
    {
        if (change.isApplied())
        {
            // Imported prices are not dated again by a correction in the table
            for (const QString& itemId : change.itemIds)
            {
                m_pricedItemIds.insert(itemId);
            }
        }
    }

    updateItemsTable();
    updateAssembliesList();
    updateComponentsTable();
    updateUnitPrice();
    return changedItems;
}

void PDFEstimateLibraryDialog::setOldPricesFilter(bool enabled, int days)
{
    m_oldPricesDaysSpinBox->setValue(days);
    m_oldPricesCheckBox->setChecked(enabled);
    updateOldPrices();
}

void PDFEstimateLibraryDialog::updateItemPriceCells(int row)
{
    if (row < 0 || row >= m_itemsTable->rowCount() || size_t(row) >= m_library.items.size())
    {
        return;
    }

    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
    const pdf::PDFCostItem& item = m_library.items[row];
    const QString toolTip = PDFEstimateLibraryDialogHelper::getPriceToolTip(item);
    if (QTableWidgetItem* dateCell = m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnPriceDate))
    {
        dateCell->setText(PDFEstimateLibraryDialogHelper::getPriceDateText(item.priceDate));
        dateCell->setToolTip(toolTip);
    }
    if (QWidget* costWidget = m_itemsTable->cellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnUnitCost))
    {
        costWidget->setToolTip(toolTip);
    }
    updateOldPrices();
}

void PDFEstimateLibraryDialog::updateOldPrices()
{
    const QDate today = QDate::currentDate();
    const int days = m_oldPricesDaysSpinBox->value();
    const bool filter = m_oldPricesCheckBox->isChecked();

    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
    for (int row = 0; row < m_itemsTable->rowCount() && size_t(row) < m_library.items.size(); ++row)
    {
        const bool isOld = m_library.items[row].isPriceOlderThan(days, today);
        m_itemsTable->setRowHidden(row, filter && !isOld);

        // Old prices are marked in the column of the date
        if (QTableWidgetItem* dateCell = m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnPriceDate))
        {
            dateCell->setBackground(isOld ? QBrush(QColor(255, 224, 178)) : QBrush());
            dateCell->setForeground(isOld ? QBrush(Qt::black) : QBrush());
        }
    }
}

void PDFEstimateLibraryDialog::onImportPriceListClicked()
{
    PDFPriceListImportDialog dialog(m_library, this);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    const int changedItems = importPriceList(dialog.getResult(), dialog.getSettings());
    m_tabWidget->setCurrentIndex(1);
    QMessageBox::information(this, tr("Import Price List"), tr("%1 cost items were updated or added. The earlier prices are kept in the history of each item.").arg(changedItems));
}

}   // namespace pdfviewer
