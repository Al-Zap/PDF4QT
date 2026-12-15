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
#include "pdfwidgetutils.h"
#include "pdfutils.h"
#include "pdfexpression.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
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
        ItemColumnCount
    };

    enum ComponentColumn
    {
        ComponentColumnItem,
        ComponentColumnQuantity,
        ComponentColumnUnit,
        ComponentColumnUnitCost,
        ComponentColumnExtended,
        ComponentColumnWaste,
        ComponentColumnFormula,
        ComponentColumnCount
    };

    /// Creates a spin box of an amount of money
    static QDoubleSpinBox* createMoneySpinBox(QWidget* parent);

    /// Creates a read only cell of a table
    static QTableWidgetItem* createReadOnlyCell(const QString& text);

    /// Returns the units offered for the basis
    static QStringList getUnits(pdf::PDFAssemblyBasis basis);
};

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
    m_itemsTable->setHorizontalHeaderLabels({ tr("Name"), tr("Category"), tr("Unit"), tr("Unit Cost") });
    m_itemsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_itemsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_itemsTable->verticalHeader()->hide();
    m_itemsTable->horizontalHeader()->setSectionResizeMode(PDFEstimateLibraryDialogHelper::ItemColumnName, QHeaderView::Stretch);
    const int characterWidth = fontMetrics().averageCharWidth();
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnCategory, characterWidth * 16);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnUnit, characterWidth * 8);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnUnitCost, characterWidth * 14);

    QPushButton* addItemButton = new QPushButton(tr("Add Item"), itemsPage);
    addItemButton->setObjectName("addCostItemButton");
    QPushButton* removeItemButton = new QPushButton(tr("Delete Item"), itemsPage);
    removeItemButton->setObjectName("removeCostItemButton");
    QLabel* itemsHintLabel = new QLabel(tr("Materials, labor (cost per hour), equipment and subcontracts with their unit costs. Assemblies use them."), itemsPage);
    itemsHintLabel->setWordWrap(true);

    QHBoxLayout* itemsButtonsLayout = new QHBoxLayout();
    itemsButtonsLayout->addWidget(addItemButton);
    itemsButtonsLayout->addWidget(removeItemButton);
    itemsButtonsLayout->addStretch();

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
    m_componentsTable->setHorizontalHeaderLabels({ tr("Item"), tr("Qty per Unit"), tr("Unit"), tr("Unit Cost"), tr("Extended"), tr("Waste %"), tr("Formula (per markup)") });
    m_componentsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_componentsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_componentsTable->verticalHeader()->hide();
    m_componentsTable->horizontalHeader()->setSectionResizeMode(PDFEstimateLibraryDialogHelper::ComponentColumnItem, QHeaderView::Stretch);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnQuantity, characterWidth * 14);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnUnit, characterWidth * 6);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost, characterWidth * 12);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnExtended, characterWidth * 12);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnWaste, characterWidth * 8);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnFormula, characterWidth * 28);
    m_componentsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ComponentColumnFormula)->setToolTip(
        tr("Quantity of the item for each markup instead of the quantity per unit, for example Ceil([Length] / 10) or "
           "[Length] * [Width] * [Depth] / 27. It can use Qty (quantity of the assembly), Length, Area, Perimeter, Count, "
           "the properties of the takeoff item and the custom columns."));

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

QString PDFEstimateLibraryDialog::getExtendedText(const pdf::PDFAssemblyComponent& component) const
{
    const pdf::PDFCostItem* costItem = m_library.findItem(component.itemId);
    if (!costItem)
    {
        return QString();
    }

    if (component.hasFormula())
    {
        return tr("by formula");
    }

    return pdf::PDFEstimator::formatCurrency(costItem->unitCost * component.quantity * component.getWasteFactor());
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
        costSpinBox->setValue(item.unitCost);
        connect(costSpinBox, &QDoubleSpinBox::valueChanged, this, [this, itemId](double value)
        {
            auto it = std::find_if(m_library.items.begin(), m_library.items.end(), [&itemId](const pdf::PDFCostItem& costItem) { return costItem.id == itemId; });
            if (it != m_library.items.end())
            {
                it->unitCost = value;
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

    // Items offered for the assembly
    const QString currentItemId = m_addComponentComboBox->currentData().toString();
    m_addComponentComboBox->clear();
    for (const pdf::PDFCostItem& item : m_library.items)
    {
        m_addComponentComboBox->addItem(QString("%1 (%2 / %3)").arg(item.name, pdf::PDFEstimator::formatCurrency(item.unitCost), item.unit), item.id);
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
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost)->setText(costItem ? pdf::PDFEstimator::formatCurrency(costItem->unitCost) : QString());
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(getExtendedText(selectedAssembly->components[row]));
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
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(getExtendedText(selectedAssembly->components[row]));
                updateUnitPrice();
            }
        });
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnQuantity, quantitySpinBox);

        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnit, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? item->unit : QString()));
        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? pdf::PDFEstimator::formatCurrency(item->unitCost) : QString()));
        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended, PDFEstimateLibraryDialogHelper::createReadOnlyCell(getExtendedText(component)));

        QDoubleSpinBox* wasteSpinBox = new QDoubleSpinBox(m_componentsTable);
        wasteSpinBox->setFrame(false);
        wasteSpinBox->setRange(0.0, 1000.0);
        wasteSpinBox->setDecimals(1);
        wasteSpinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
        wasteSpinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        wasteSpinBox->setValue(component.wastePercent);
        connect(wasteSpinBox, &QDoubleSpinBox::valueChanged, this, [this, row](double value)
        {
            pdf::PDFAssembly* selectedAssembly = getSelectedAssemblyMutable();
            if (selectedAssembly && size_t(row) < selectedAssembly->components.size())
            {
                selectedAssembly->components[row].wastePercent = value;
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(getExtendedText(selectedAssembly->components[row]));
                updateUnitPrice();
            }
        });
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnWaste, wasteSpinBox);

        QLineEdit* formulaEdit = new QLineEdit(component.formula, m_componentsTable);
        formulaEdit->setFrame(false);
        formulaEdit->setPlaceholderText(tr("Qty x quantity per unit"));
        connect(formulaEdit, &QLineEdit::textEdited, this, [this, row, formulaEdit, quantitySpinBox](const QString& text)
        {
            pdf::PDFAssembly* selectedAssembly = getSelectedAssemblyMutable();
            if (selectedAssembly && size_t(row) < selectedAssembly->components.size())
            {
                pdf::PDFAssemblyComponent& editedComponent = selectedAssembly->components[row];
                editedComponent.formula = text.trimmed();
                const pdf::PDFExpression expression = pdf::PDFExpression::parse(editedComponent.formula);
                formulaEdit->setToolTip(editedComponent.hasFormula() && !expression.isValid() ? expression.getError() : QString());
                formulaEdit->setStyleSheet(editedComponent.hasFormula() && !expression.isValid() ? QStringLiteral("color: red") : QString());
                quantitySpinBox->setEnabled(!editedComponent.hasFormula());
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(getExtendedText(editedComponent));
                updateUnitPrice();
            }
        });
        quantitySpinBox->setEnabled(!component.hasFormula());
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnFormula, formulaEdit);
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

}   // namespace pdfviewer
