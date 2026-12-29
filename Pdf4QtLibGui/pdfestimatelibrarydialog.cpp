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
#include "pdfexpression.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QSettings>
#include <QKeyEvent>
#include <QTabWidget>
#include <QTextEdit>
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

#include <map>

namespace pdfviewer
{

/// Helper functions of the editor of the price library
/// Spin box of a unit cost: up to four decimals can be typed (wire of $0.152 per foot),
/// only the used ones are shown
class PDFUnitCostSpinBox : public QDoubleSpinBox
{
public:
    explicit PDFUnitCostSpinBox(QWidget* parent) :
        QDoubleSpinBox(parent)
    {
        setDecimals(4);
    }

    virtual QString textFromValue(double value) const override
    {
        return locale().toString(value, 'f', pdf::PDFPriceListImport::getUnitCostDecimals(value));
    }
};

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
        ItemColumnLaborHours,
        ItemColumnCrew,
        ItemColumnCatalogNumber,
        ItemColumnSupplier,
        ItemColumnPriceDate,
        ItemColumnSellPrice,
        ItemColumnPlaceholder,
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
        ComponentColumnLaborHours,
        ComponentColumnCount
    };

    /// Creates a spin box of an amount of money
    static QDoubleSpinBox* createMoneySpinBox(QWidget* parent);

    /// Creates a spin box of a unit cost (up to four decimals)
    static QDoubleSpinBox* createUnitCostSpinBox(QWidget* parent);

    /// Sets the look of a spin box of money in a table
    static void setupMoneySpinBox(QDoubleSpinBox* spinBox);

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
    spinBox->setDecimals(2);
    setupMoneySpinBox(spinBox);
    return spinBox;
}

QDoubleSpinBox* PDFEstimateLibraryDialogHelper::createUnitCostSpinBox(QWidget* parent)
{
    QDoubleSpinBox* spinBox = new PDFUnitCostSpinBox(parent);
    setupMoneySpinBox(spinBox);
    return spinBox;
}

void PDFEstimateLibraryDialogHelper::setupMoneySpinBox(QDoubleSpinBox* spinBox)
{
    spinBox->setRange(0.0, 1.0e9);
    spinBox->setGroupSeparatorShown(true);
    spinBox->setFrame(false);
    spinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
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
    m_itemsTable->setHorizontalHeaderLabels({ tr("Name"), tr("Category"), tr("Unit"), tr("Unit Cost"), tr("Labor hr / Unit"), tr("Crew"), tr("Catalog No."), tr("Source"), tr("Price Date"), tr("Sell Price"), tr("Placeholder") });
    m_itemsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_itemsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_itemsTable->verticalHeader()->hide();
    m_itemsTable->horizontalHeader()->setSectionResizeMode(PDFEstimateLibraryDialogHelper::ItemColumnName, QHeaderView::Stretch);
    const int characterWidth = fontMetrics().averageCharWidth();
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnCategory, characterWidth * 16);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnUnit, characterWidth * 8);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnUnitCost, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnLaborHours, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnCrew, characterWidth * 18);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnCatalogNumber, characterWidth * 20);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnSupplier, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnPriceDate, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnSellPrice, characterWidth * 14);
    m_itemsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ItemColumnPlaceholder, characterWidth * 12);
    m_itemsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ItemColumnSupplier)->setToolTip(tr("Supplier, quote or rate sheet, which the price comes from"));
    m_itemsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ItemColumnSellPrice)->setToolTip(tr("Sell price of one unit (all-in unit price), used when the estimate is priced by the sell prices. Empty = cost plus overhead and profit."));
    m_itemsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ItemColumnPlaceholder)->setToolTip(tr("The price is a placeholder. A final quote is refused, while it uses a placeholder price. Entering a price clears the mark."));
    m_itemsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ItemColumnLaborHours)->setToolTip(tr("Labor unit - hours to install one unit of the item. The estimate adds the labor of its crew."));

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

    m_itemsFilterEdit = new QLineEdit(itemsPage);
    m_itemsFilterEdit->setObjectName("costItemsFilterEdit");
    m_itemsFilterEdit->setPlaceholderText(tr("Find a cost item (name, category, catalog number, source)"));
    m_itemsFilterEdit->setClearButtonEnabled(true);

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
    itemsLayout->addWidget(m_itemsFilterEdit);
    itemsLayout->addWidget(m_itemsTable);
    itemsLayout->addLayout(itemsButtonsLayout);

    // Page of the assemblies
    QWidget* assembliesPage = new QWidget(m_tabWidget);
    m_assembliesList = new QListWidget(assembliesPage);
    m_assembliesList->setObjectName("assembliesList");
    m_assembliesList->setMinimumWidth(characterWidth * 28);
    m_assembliesFilterEdit = new QLineEdit(assembliesPage);
    m_assembliesFilterEdit->setObjectName("assembliesFilterEdit");
    m_assembliesFilterEdit->setPlaceholderText(tr("Find an assembly"));
    m_assembliesFilterEdit->setToolTip(tr("Shows the assemblies with the text in their name or in the other names they price"));
    m_assembliesFilterEdit->setClearButtonEnabled(true);
    QPushButton* addAssemblyButton = new QPushButton(tr("New"), assembliesPage);
    addAssemblyButton->setObjectName("addAssemblyButton");
    QPushButton* removeAssemblyButton = new QPushButton(tr("Delete"), assembliesPage);
    removeAssemblyButton->setObjectName("removeAssemblyButton");

    QHBoxLayout* assemblyButtonsLayout = new QHBoxLayout();
    assemblyButtonsLayout->addWidget(addAssemblyButton);
    assemblyButtonsLayout->addWidget(removeAssemblyButton);
    assemblyButtonsLayout->addStretch();

    QVBoxLayout* assemblyListLayout = new QVBoxLayout();
    assemblyListLayout->addWidget(m_assembliesFilterEdit);
    assemblyListLayout->addWidget(m_assembliesList);
    assemblyListLayout->addLayout(assemblyButtonsLayout);

    m_assemblyEditor = new QWidget(assembliesPage);
    m_assemblyNameEdit = new QLineEdit(m_assemblyEditor);
    m_assemblyNameEdit->setObjectName("assemblyNameEdit");
    m_assemblyNameEdit->setPlaceholderText(tr("Fixture type or subject, e.g. SL1 or Trench"));
    m_aliasesEdit = new QLineEdit(m_assemblyEditor);
    m_aliasesEdit->setObjectName("assemblyAliasesEdit");
    m_aliasesEdit->setPlaceholderText(tr("Other names of the takeoff, separated by semicolons, e.g. A; Length Measurement"));
    m_aliasesEdit->setToolTip(tr("Takeoff rows of these names (fixture types or subjects of the markups) are priced by the assembly too"));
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
    assemblyFormLayout->addRow(tr("Also prices:"), m_aliasesEdit);
    assemblyFormLayout->addRow(tr("Priced:"), m_basisComboBox);
    assemblyFormLayout->addRow(tr("Column:"), m_columnComboBox);
    assemblyFormLayout->addRow(tr("Unit:"), m_unitComboBox);

    m_componentsTable = new QTableWidget(m_assemblyEditor);
    m_componentsTable->setObjectName("assemblyComponentsTable");
    m_componentsTable->setColumnCount(PDFEstimateLibraryDialogHelper::ComponentColumnCount);
    m_componentsTable->setHorizontalHeaderLabels({ tr("Item"), tr("Qty per Unit"), tr("Unit"), tr("Unit Cost"), tr("Extended"), tr("Waste %"), tr("Formula (per markup)"), tr("Labor hr") });
    m_componentsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_componentsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_componentsTable->verticalHeader()->hide();
    m_componentsTable->horizontalHeader()->setSectionResizeMode(PDFEstimateLibraryDialogHelper::ComponentColumnItem, QHeaderView::Stretch);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnQuantity, characterWidth * 14);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnUnit, characterWidth * 6);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost, characterWidth * 12);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnExtended, characterWidth * 12);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnWaste, characterWidth * 10);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnFormula, characterWidth * 28);
    m_componentsTable->setColumnWidth(PDFEstimateLibraryDialogHelper::ComponentColumnLaborHours, characterWidth * 10);
    m_componentsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setToolTip(tr("Price of the item in one unit of the assembly, with its waste and its labor"));
    m_componentsTable->horizontalHeaderItem(PDFEstimateLibraryDialogHelper::ComponentColumnLaborHours)->setToolTip(tr("Labor unit of the item in this assembly (empty = labor unit of the cost item)"));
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

    // Page of the labor: crews and difficulty factors
    QWidget* laborPage = new QWidget(m_tabWidget);
    m_crewsTable = new QTableWidget(laborPage);
    m_crewsTable->setObjectName("crewsTable");
    m_crewsTable->setColumnCount(3);
    m_crewsTable->setHorizontalHeaderLabels({ tr("Crew"), tr("Rate per Hour"), tr("Placeholder") });
    m_crewsTable->horizontalHeaderItem(2)->setToolTip(tr("Example rate, which is not yours yet. A quote with it is not final, changing the rate removes the mark."));
    m_crewsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_crewsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_crewsTable->verticalHeader()->hide();
    m_crewsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_crewsTable->setColumnWidth(1, characterWidth * 16);
    m_crewsTable->setColumnWidth(2, characterWidth * 14);
    QPushButton* addCrewButton = new QPushButton(tr("Add Crew"), laborPage);
    addCrewButton->setObjectName("addCrewButton");
    QPushButton* removeCrewButton = new QPushButton(tr("Delete Crew"), laborPage);
    removeCrewButton->setObjectName("removeCrewButton");
    m_defaultCrewComboBox = new QComboBox(laborPage);
    m_defaultCrewComboBox->setObjectName("defaultCrewComboBox");
    m_defaultCrewComboBox->setToolTip(tr("Crew of the cost items, which have no crew of their own"));

    QHBoxLayout* crewButtonsLayout = new QHBoxLayout();
    crewButtonsLayout->addWidget(addCrewButton);
    crewButtonsLayout->addWidget(removeCrewButton);
    crewButtonsLayout->addSpacing(characterWidth * 3);
    crewButtonsLayout->addWidget(new QLabel(tr("Default crew:"), laborPage));
    crewButtonsLayout->addWidget(m_defaultCrewComboBox, 1);

    m_factorsTable = new QTableWidget(laborPage);
    m_factorsTable->setObjectName("laborFactorsTable");
    m_factorsTable->setColumnCount(3);
    m_factorsTable->setHorizontalHeaderLabels({ tr("Difficulty Factor"), tr("Added Labor %"), tr("Whole Job") });
    m_factorsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_factorsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_factorsTable->verticalHeader()->hide();
    m_factorsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_factorsTable->setColumnWidth(1, characterWidth * 16);
    m_factorsTable->setColumnWidth(2, characterWidth * 12);
    QPushButton* addFactorButton = new QPushButton(tr("Add Factor"), laborPage);
    addFactorButton->setObjectName("addLaborFactorButton");
    QPushButton* removeFactorButton = new QPushButton(tr("Delete Factor"), laborPage);
    removeFactorButton->setObjectName("removeLaborFactorButton");
    QPushButton* importLaborButton = new QPushButton(tr("Import Labor Units..."), laborPage);
    importLaborButton->setObjectName("importLaborUnitsButton");
    importLaborButton->setToolTip(tr("Import labor units from a CSV file with the columns Item, Unit, Hours (optional Per, for example 100 for hours per 100 ft, and Crew)"));

    QHBoxLayout* factorButtonsLayout = new QHBoxLayout();
    factorButtonsLayout->addWidget(addFactorButton);
    factorButtonsLayout->addWidget(removeFactorButton);
    factorButtonsLayout->addStretch();
    factorButtonsLayout->addWidget(importLaborButton);

    QLabel* laborHintLabel = new QLabel(tr("Labor units (hours per unit) are set on the cost items or in the assemblies, the estimate adds the hours times the rate of the crew. "
                                           "A factor of the whole job multiplies all labor (night work). Other factors are used by takeoff items and markups, "
                                           "whose property \"Labor Factor\" names them (Hand Dig, Night Work) or gives the multiplier (1.25)."), laborPage);
    laborHintLabel->setWordWrap(true);

    QVBoxLayout* laborLayout = new QVBoxLayout(laborPage);
    laborLayout->addWidget(laborHintLabel);
    laborLayout->addWidget(m_crewsTable, 1);
    laborLayout->addLayout(crewButtonsLayout);
    laborLayout->addWidget(m_factorsTable, 1);
    laborLayout->addLayout(factorButtonsLayout);

    m_tabWidget->addTab(assembliesPage, tr("Assemblies"));
    m_tabWidget->addTab(itemsPage, tr("Cost Items"));
    m_tabWidget->addTab(laborPage, tr("Labor"));
    createQuotePage();

    connect(addCrewButton, &QPushButton::clicked, this, [this]()
    {
        addCrew(tr("New Crew"), 0.0);
        const int row = m_crewsTable->rowCount() - 1;
        m_crewsTable->setCurrentCell(row, 0);
        m_crewsTable->editItem(m_crewsTable->item(row, 0));
    });
    connect(removeCrewButton, &QPushButton::clicked, this, [this]() { removeCrew(m_crewsTable->currentRow()); });
    connect(addFactorButton, &QPushButton::clicked, this, [this]()
    {
        addLaborFactor(tr("New Factor"), 10.0);
        const int row = m_factorsTable->rowCount() - 1;
        m_factorsTable->setCurrentCell(row, 0);
        m_factorsTable->editItem(m_factorsTable->item(row, 0));
    });
    connect(removeFactorButton, &QPushButton::clicked, this, [this]() { removeLaborFactor(m_factorsTable->currentRow()); });
    connect(importLaborButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onImportLaborUnitsClicked);
    connect(m_crewsTable, &QTableWidget::cellChanged, this, &PDFEstimateLibraryDialog::onCrewCellChanged);
    connect(m_factorsTable, &QTableWidget::cellChanged, this, &PDFEstimateLibraryDialog::onFactorCellChanged);
    connect(m_defaultCrewComboBox, &QComboBox::currentIndexChanged, this, [this](int)
    {
        if (!m_updating)
        {
            m_library.defaultCrewId = m_defaultCrewComboBox->currentData().toString();
            updateComponentsTable();
            updateAssembliesList();
        }
    });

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

    m_pricingComboBox = new QComboBox(this);
    m_pricingComboBox->setObjectName("pricingComboBox");
    m_pricingComboBox->addItem(tr("Cost + tax + overhead and profit"), int(pdf::PDFEstimatePricing::Cost));
    m_pricingComboBox->addItem(tr("Sell prices (all-in)"), int(pdf::PDFEstimatePricing::Sell));
    m_pricingComboBox->setToolTip(tr("Sell prices are all-in unit prices: no tax and no overhead and profit are added. "
                                     "Items without a sell price are priced by their cost plus overhead and profit."));
    connect(m_pricingComboBox, &QComboBox::currentIndexChanged, this, [this](int)
    {
        if (!m_updating)
        {
            m_library.pricing = pdf::PDFEstimatePricing(m_pricingComboBox->currentData().toInt());
            updateRates();
            updateComponentsTable();
            updateAssembliesList();
        }
    });

    // File of the price library (a private rate file can be kept anywhere, for example in a shared folder)
    m_libraryFile = pdf::PDFEstimateLibrary::getChosenLibraryFile();
    m_libraryFileLabel = new QLabel(this);
    m_libraryFileLabel->setObjectName("libraryFileLabel");
    m_libraryFileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPushButton* libraryFileButton = new QPushButton(tr("Use Library File..."), this);
    libraryFileButton->setObjectName("libraryFileButton");
    libraryFileButton->setToolTip(tr("Keep the price library in a file of your choice (your private rate file, for example in a shared folder). All programs use it."));
    m_defaultLibraryFileButton = new QPushButton(tr("Default File"), this);
    m_defaultLibraryFileButton->setObjectName("defaultLibraryFileButton");
    m_defaultLibraryFileButton->setToolTip(tr("Keep the price library next to the tool chest again"));
    connect(libraryFileButton, &QPushButton::clicked, this, [this]()
    {
        const QString fileName = QFileDialog::getSaveFileName(this, tr("Price Library File"), pdf::PDFEstimateLibrary::getDefaultFileName(), tr("Price library (*.json)"),
                                                              nullptr, QFileDialog::DontConfirmOverwrite);
        if (!fileName.isEmpty())
        {
            setLibraryFile(fileName);
        }
    });
    connect(m_defaultLibraryFileButton, &QPushButton::clicked, this, [this]() { setLibraryFile(QString()); });

    QHBoxLayout* fileLayout = new QHBoxLayout();
    fileLayout->addWidget(new QLabel(tr("Library file:"), this));
    fileLayout->addWidget(m_libraryFileLabel, 1);
    fileLayout->addWidget(libraryFileButton);
    fileLayout->addWidget(m_defaultLibraryFileButton);

    QHBoxLayout* ratesLayout = new QHBoxLayout();
    ratesLayout->addWidget(new QLabel(tr("Prices:"), this));
    ratesLayout->addWidget(m_pricingComboBox);
    ratesLayout->addSpacing(characterWidth * 3);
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
    layout->addLayout(fileLayout);
    layout->addWidget(buttonBox);
    updateRates();
    updateLibraryFileLabel();

    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFEstimateLibraryDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFEstimateLibraryDialog::reject);
    connect(exampleButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::addExample);
    connect(importButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onImportClicked);
    connect(exportButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onExportClicked);
    connect(addItemButton, &QPushButton::clicked, this, [this]()
    {
        // The new item has no name yet, a filter would hide it
        m_itemsFilterEdit->clear();
        m_oldPricesCheckBox->setChecked(false);
        addItem();
        const int row = m_itemsTable->rowCount() - 1;
        m_itemsTable->setCurrentCell(row, PDFEstimateLibraryDialogHelper::ItemColumnName);
        m_itemsTable->editItem(m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnName));
    });
    connect(removeItemButton, &QPushButton::clicked, this, [this]()
    {
        const int row = m_itemsTable->currentRow();
        const QStringList assemblies = getAssembliesOfItem(row);
        if (!assemblies.isEmpty() &&
            QMessageBox::question(this, tr("Delete Item"),
                                  tr("'%1' is a part of %n assembly(ies). Their prices will no longer include it:", nullptr, int(assemblies.size())).arg(m_library.items[row].name) +
                                  QStringLiteral("\n\n") + assemblies.mid(0, 15).join(QChar('\n')) + (assemblies.size() > 15 ? QStringLiteral("\n...") : QString()) +
                                  QStringLiteral("\n\n") + tr("Do you want to delete the item?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        {
            return;
        }
        removeItem(row);
    });
    connect(importPriceListButton, &QPushButton::clicked, this, &PDFEstimateLibraryDialog::onImportPriceListClicked);
    connect(m_oldPricesCheckBox, &QCheckBox::toggled, this, &PDFEstimateLibraryDialog::updateOldPrices);
    connect(m_oldPricesDaysSpinBox, &QSpinBox::valueChanged, this, [this](int days)
    {
        QSettings daysSettings;
        daysSettings.setValue("PriceListImport/oldPriceDays", days);
        updateOldPrices();
    });
    connect(m_itemsFilterEdit, &QLineEdit::textChanged, this, &PDFEstimateLibraryDialog::updateOldPrices);
    connect(m_assembliesFilterEdit, &QLineEdit::textChanged, this, [this]() { updateAssembliesFilter(true); });
    connect(addAssemblyButton, &QPushButton::clicked, this, [this]()
    {
        m_assembliesFilterEdit->clear();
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
    connect(m_aliasesEdit, &QLineEdit::textEdited, this, &PDFEstimateLibraryDialog::onAliasesEdited);
    connect(m_basisComboBox, &QComboBox::currentIndexChanged, this, &PDFEstimateLibraryDialog::onBasisChanged);
    connect(m_unitComboBox, &QComboBox::currentTextChanged, this, &PDFEstimateLibraryDialog::onUnitEdited);
    connect(m_columnComboBox, &QComboBox::currentTextChanged, this, &PDFEstimateLibraryDialog::onColumnEdited);
    connect(m_taxSpinBox, &QDoubleSpinBox::valueChanged, this, [this](double value) { m_library.materialTaxPercent = value; });
    connect(m_markupSpinBox, &QDoubleSpinBox::valueChanged, this, [this](double value)
    {
        m_library.markupPercent = value;
        if (!m_updating && m_library.pricing == pdf::PDFEstimatePricing::Sell)
        {
            // Items without a sell price are priced by their cost with the markup
            updateComponentsTable();
            updateAssembliesList();
        }
    });

    updateLaborPage();
    updateItemsTable();
    updateAssembliesList();
    if (m_assembliesList->count() > 0)
    {
        m_assembliesList->setCurrentRow(0);
    }
    updateAssemblyEditor();

    pdf::PDFWidgetUtils::style(this);

    // The wheel over a rate or a choice scrolls the page, it does not change the prices
    for (QAbstractSpinBox* spinBox : findChildren<QAbstractSpinBox*>())
    {
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(spinBox);
    }
    for (QComboBox* comboBox : findChildren<QComboBox*>())
    {
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(comboBox);
    }

    // Captions of the columns are not cut off
    for (QTableWidget* table : { m_itemsTable, m_componentsTable, m_crewsTable, m_factorsTable })
    {
        const QHeaderView* header = table->horizontalHeader();
        for (int column = 0; column < table->columnCount(); ++column)
        {
            if (header->sectionResizeMode(column) == QHeaderView::Interactive)
            {
                table->setColumnWidth(column, qMax(table->columnWidth(column), header->sectionSizeHint(column)));
            }
        }
    }

    // The table of the cost items has many columns, the name of the item needs its place
    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(1180, 680)));

    // Changes of the library are compared with the library as it was opened
    m_originalLibrary = m_library;
    m_baseLibrary = m_library;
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

    // The new item is shown, a filter must not hide it
    const int row = m_itemsTable->rowCount() - 1;
    if (row >= 0 && m_itemsTable->isRowHidden(row))
    {
        m_itemsFilterEdit->clear();
        m_oldPricesCheckBox->setChecked(false);
    }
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

QStringList PDFEstimateLibraryDialog::getAssembliesOfItem(int row) const
{
    QStringList result;
    if (row >= 0 && size_t(row) < m_library.items.size())
    {
        const QString& itemId = m_library.items[row].id;
        for (const pdf::PDFAssembly& assembly : m_library.assemblies)
        {
            if (std::any_of(assembly.components.cbegin(), assembly.components.cend(), [&itemId](const pdf::PDFAssemblyComponent& component) { return component.itemId == itemId; }))
            {
                result << assembly.name;
            }
        }
    }
    return result;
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

void PDFEstimateLibraryDialog::showEstimateLine(const pdf::PDFEstimateLine& line, bool showPrice)
{
    if (!line.assemblyId.isEmpty())
    {
        selectAssembly(line.assemblyId);

        // The item of the line in its assembly
        if (const pdf::PDFAssembly* assembly = getSelectedAssembly())
        {
            for (size_t i = 0; i < assembly->components.size() && int(i) < m_componentsTable->rowCount(); ++i)
            {
                if (assembly->components[i].itemId == line.itemId)
                {
                    m_componentsTable->setCurrentCell(int(i), PDFEstimateLibraryDialogHelper::ComponentColumnItem);
                    break;
                }
            }
        }

        if (showPrice)
        {
            selectItem(line.itemId);
        }
        return;
    }

    pdf::PDFAssemblyBasis basis = pdf::PDFAssemblyBasis::Count;
    QString unit;
    pdf::PDFReal converted = 0.0;
    if (line.kind == pdf::PDFMarkupKind::Length)
    {
        basis = pdf::PDFAssemblyBasis::Length;
        unit = pdf::PDFEstimator::convertLength(1.0, line.takeoffUnit, QStringLiteral("m"), converted) ? line.takeoffUnit : QString();
    }
    else if (line.kind == pdf::PDFMarkupKind::Area)
    {
        basis = pdf::PDFAssemblyBasis::Area;
        unit = pdf::PDFEstimator::convertArea(1.0, line.takeoffUnit, QStringLiteral("sq m"), converted) ? line.takeoffUnit : QString();
    }
    addAssembly(line.takeoffLabel, basis, unit);

    // The assembly is offered by the program, the user is not asked about it when the dialog is cancelled
    m_originalLibrary = m_library;
}

bool PDFEstimateLibraryDialog::selectItem(const QString& itemId)
{
    auto it = std::find_if(m_library.items.cbegin(), m_library.items.cend(), [&itemId](const pdf::PDFCostItem& item) { return item.id == itemId; });
    if (itemId.isEmpty() || it == m_library.items.cend())
    {
        return false;
    }

    // A filter could hide the item
    m_itemsFilterEdit->clear();
    m_oldPricesCheckBox->setChecked(false);

    const int row = int(std::distance(m_library.items.cbegin(), it));
    m_tabWidget->setCurrentIndex(1);
    m_itemsTable->setCurrentCell(row, PDFEstimateLibraryDialogHelper::ItemColumnUnitCost);
    m_itemsTable->scrollToItem(m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnName), QAbstractItemView::PositionAtCenter);

    // The price can be typed at once
    if (QDoubleSpinBox* costSpinBox = qobject_cast<QDoubleSpinBox*>(m_itemsTable->cellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnUnitCost)))
    {
        costSpinBox->setFocus();
        costSpinBox->selectAll();
    }
    return true;
}

void PDFEstimateLibraryDialog::selectAssembly(const QString& id)
{
    auto it = std::find_if(m_library.assemblies.cbegin(), m_library.assemblies.cend(), [&id](const pdf::PDFAssembly& assembly) { return assembly.id == id; });
    if (it != m_library.assemblies.cend())
    {
        // The search could hide the assembly
        const int row = int(std::distance(m_library.assemblies.cbegin(), it));
        if (m_assembliesList->item(row) && m_assembliesList->item(row)->isHidden())
        {
            m_assembliesFilterEdit->clear();
        }

        m_tabWidget->setCurrentIndex(0);
        m_assembliesList->setCurrentRow(row);
        m_assembliesList->scrollToItem(m_assembliesList->item(row));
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

    // The same price as in the unit price of the assembly (labor without the waste, sell prices)
    pdf::PDFAssembly assembly;
    assembly.components.push_back(component);
    return pdf::PDFEstimator::formatCurrency(m_library.getUnitPrice(assembly));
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

    // Crews of the example: a crew of the same name is used, other crews are added
    for (const pdf::PDFLaborCrew& crew : example.crews)
    {
        auto it = std::find_if(m_library.crews.cbegin(), m_library.crews.cend(), [&crew](const pdf::PDFLaborCrew& existingCrew) { return existingCrew.name.compare(crew.name, Qt::CaseInsensitive) == 0; });
        QString crewId = crew.id;
        if (it != m_library.crews.cend())
        {
            crewId = it->id;
        }
        else
        {
            m_library.crews.push_back(crew);
        }
        for (pdf::PDFCostItem& item : example.items)
        {
            if (item.crewId == crew.id || (item.crewId.isEmpty() && crew.id == example.defaultCrewId && !m_library.defaultCrewId.isEmpty()))
            {
                item.crewId = crewId;
            }
        }
    }
    if (m_library.defaultCrewId.isEmpty() || !m_library.findCrew(m_library.defaultCrewId))
    {
        auto it = std::find_if(m_library.crews.cbegin(), m_library.crews.cend(), [&](const pdf::PDFLaborCrew& crew) { return crew.name == example.findCrew(example.defaultCrewId)->name; });
        m_library.defaultCrewId = it != m_library.crews.cend() ? it->id : QString();
    }
    for (const pdf::PDFLaborFactor& factor : example.laborFactors)
    {
        if (!m_library.findLaborFactorByName(factor.name))
        {
            m_library.laborFactors.push_back(factor);
        }
    }
    updateLaborPage();

    // Items of the same name and unit are used with the prices of the user
    std::map<QString, QString> existingItemIds;
    for (pdf::PDFCostItem& item : example.items)
    {
        auto it = std::find_if(m_library.items.cbegin(), m_library.items.cend(), [&item](const pdf::PDFCostItem& existingItem)
        {
            return existingItem.name.trimmed().compare(item.name, Qt::CaseInsensitive) == 0 && existingItem.unit.trimmed().compare(item.unit, Qt::CaseInsensitive) == 0;
        });
        if (it != m_library.items.cend())
        {
            existingItemIds[item.id] = it->id;
        }
        else
        {
            m_library.items.push_back(std::move(item));
        }
    }
    for (pdf::PDFAssembly& assembly : example.assemblies)
    {
        if (hasAssemblyOfName(assembly))
        {
            continue;
        }
        for (pdf::PDFAssemblyComponent& component : assembly.components)
        {
            if (auto it = existingItemIds.find(component.itemId); it != existingItemIds.cend())
            {
                component.itemId = it->second;
            }
        }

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

bool PDFEstimateLibraryDialog::hasAssemblyOfName(const pdf::PDFAssembly& assembly) const
{
    return std::any_of(m_library.assemblies.cbegin(), m_library.assemblies.cend(), [&assembly](const pdf::PDFAssembly& existingAssembly)
    {
        return existingAssembly.id != assembly.id && existingAssembly.basis == assembly.basis && existingAssembly.column == assembly.column && existingAssembly.matchesLabel(assembly.name.trimmed());
    });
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
        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnSellPrice, new QTableWidgetItem(item.hasSellPrice() ? QLocale().toString(item.sellPrice, 'f', pdf::PDFPriceListImport::getUnitCostDecimals(item.sellPrice)) : QString()));
        QTableWidgetItem* placeholderCell = new QTableWidgetItem();
        placeholderCell->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        placeholderCell->setCheckState(item.placeholder ? Qt::Checked : Qt::Unchecked);
        m_itemsTable->setItem(row, PDFEstimateLibraryDialogHelper::ItemColumnPlaceholder, placeholderCell);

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
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(categoryComboBox);
        m_itemsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnCategory, categoryComboBox);

        QDoubleSpinBox* costSpinBox = PDFEstimateLibraryDialogHelper::createUnitCostSpinBox(m_itemsTable);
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
                it->placeholder = false;
                const int itemRow = int(std::distance(m_library.items.begin(), it));
                updateItemPriceCells(itemRow);
                updateOfferedItem(itemRow);
                updateComponentsTable();
                updateAssembliesList();
            }
        });
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(costSpinBox);
        m_itemsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnUnitCost, costSpinBox);

        QDoubleSpinBox* laborSpinBox = new QDoubleSpinBox(m_itemsTable);
        laborSpinBox->setRange(0.0, 1.0e6);
        laborSpinBox->setDecimals(4);
        laborSpinBox->setFrame(false);
        laborSpinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
        laborSpinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        laborSpinBox->setValue(item.laborHours);
        connect(laborSpinBox, &QDoubleSpinBox::valueChanged, this, [this, itemId](double value)
        {
            auto it = std::find_if(m_library.items.begin(), m_library.items.end(), [&itemId](const pdf::PDFCostItem& costItem) { return costItem.id == itemId; });
            if (it != m_library.items.end())
            {
                it->laborHours = value;
                updateComponentsTable();
                updateAssembliesList();
            }
        });
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(laborSpinBox);
        m_itemsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnLaborHours, laborSpinBox);

        QComboBox* crewComboBox = new QComboBox(m_itemsTable);
        crewComboBox->setFrame(false);
        crewComboBox->addItem(tr("(Default crew)"), QString());
        for (const pdf::PDFLaborCrew& crew : m_library.crews)
        {
            crewComboBox->addItem(crew.name, crew.id);
        }
        crewComboBox->setCurrentIndex(qMax(0, crewComboBox->findData(item.crewId)));
        connect(crewComboBox, &QComboBox::currentIndexChanged, this, [this, itemId, crewComboBox](int)
        {
            auto it = std::find_if(m_library.items.begin(), m_library.items.end(), [&itemId](const pdf::PDFCostItem& costItem) { return costItem.id == itemId; });
            if (it != m_library.items.end())
            {
                it->crewId = crewComboBox->currentData().toString();
                updateComponentsTable();
                updateAssembliesList();
            }
        });
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(crewComboBox);
        m_itemsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ItemColumnCrew, crewComboBox);
    }

    if (currentRow >= 0 && currentRow < m_itemsTable->rowCount())
    {
        m_itemsTable->setCurrentCell(currentRow, 0);
    }

    updateOldPrices();

    updateOfferedItems();
}

QString PDFEstimateLibraryDialog::getOfferedItemText(const pdf::PDFCostItem& item)
{
    return QString("%1 (%2 / %3)").arg(item.name, pdf::PDFPriceListImport::formatUnitCost(item.unitCost), item.unit);
}

void PDFEstimateLibraryDialog::updateOfferedItems()
{
    // Items offered for the assembly
    const QString currentItemId = m_addComponentComboBox->currentData().toString();
    m_addComponentComboBox->clear();
    for (const pdf::PDFCostItem& item : m_library.items)
    {
        m_addComponentComboBox->addItem(getOfferedItemText(item), item.id);
    }
    const int currentItemIndex = m_addComponentComboBox->findData(currentItemId);
    if (currentItemIndex >= 0)
    {
        m_addComponentComboBox->setCurrentIndex(currentItemIndex);
    }
}

void PDFEstimateLibraryDialog::updateOfferedItem(int row)
{
    if (row >= 0 && row < m_addComponentComboBox->count() && size_t(row) < m_library.items.size())
    {
        m_addComponentComboBox->setItemText(row, getOfferedItemText(m_library.items[row]));
    }
}

QString PDFEstimateLibraryDialog::getAssemblyText(const pdf::PDFAssembly& assembly) const
{
    return tr("%1 - %2").arg(assembly.name, pdf::PDFEstimator::formatUnitPrice(m_library, assembly));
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

    updateAssembliesFilter(false);
}

void PDFEstimateLibraryDialog::updateAssembliesFilter(bool selectVisible)
{
    const QString filter = m_assembliesFilterEdit->text().trimmed();
    const int currentRow = m_assembliesList->currentRow();
    int firstVisibleRow = -1;
    bool isCurrentVisible = false;
    for (int row = 0; row < m_assembliesList->count() && size_t(row) < m_library.assemblies.size(); ++row)
    {
        const pdf::PDFAssembly& assembly = m_library.assemblies[row];
        bool isVisible = filter.isEmpty() || assembly.name.contains(filter, Qt::CaseInsensitive) ||
                         assembly.aliases.join(QLatin1Char(';')).contains(filter, Qt::CaseInsensitive);

        // The assembly being edited stays in the list, also while it is renamed
        if (!isVisible && row == currentRow && !selectVisible)
        {
            isVisible = true;
        }

        m_assembliesList->item(row)->setHidden(!isVisible);
        if (isVisible && firstVisibleRow < 0)
        {
            firstVisibleRow = row;
        }
        isCurrentVisible = isCurrentVisible || (isVisible && row == currentRow);
    }

    if (selectVisible && !isCurrentVisible && firstVisibleRow >= 0)
    {
        m_assembliesList->setCurrentRow(firstVisibleRow);
    }
}

void PDFEstimateLibraryDialog::updateAssemblyEditor()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    const pdf::PDFAssembly* assembly = getSelectedAssembly();
    m_assemblyEditor->setEnabled(assembly != nullptr);

    m_assemblyNameEdit->setText(assembly ? assembly->name : QString());
    m_aliasesEdit->setText(assembly ? assembly->aliases.join(QStringLiteral("; ")) : QString());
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
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost)->setText(costItem ? pdf::PDFPriceListImport::formatUnitCost(costItem->getPrice(m_library.pricing, m_library.markupPercent)) : QString());
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(getExtendedText(selectedAssembly->components[row]));
                updateUnitPrice();
            }
        });
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(itemComboBox);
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
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(quantitySpinBox);
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnQuantity, quantitySpinBox);

        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnit, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? item->unit : QString()));
        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnUnitCost, PDFEstimateLibraryDialogHelper::createReadOnlyCell(item ? pdf::PDFPriceListImport::formatUnitCost(item->getPrice(m_library.pricing, m_library.markupPercent)) : QString()));
        m_componentsTable->setItem(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended, PDFEstimateLibraryDialogHelper::createReadOnlyCell(getExtendedText(component)));

        QDoubleSpinBox* wasteSpinBox = new QDoubleSpinBox(m_componentsTable);
        wasteSpinBox->setFrame(false);
        wasteSpinBox->setRange(0.0, 1000.0);
        wasteSpinBox->setDecimals(2);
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
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(wasteSpinBox);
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

        QLineEdit* laborEdit = new QLineEdit(component.hasLaborHours() ? QString::number(component.laborHours) : QString(), m_componentsTable);
        laborEdit->setFrame(false);
        laborEdit->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        laborEdit->setPlaceholderText(item && item->laborHours > 0.0 ? QString::number(item->laborHours) : QString());
        connect(laborEdit, &QLineEdit::textEdited, this, [this, row](const QString& text)
        {
            pdf::PDFAssembly* selectedAssembly = getSelectedAssemblyMutable();
            if (selectedAssembly && size_t(row) < selectedAssembly->components.size())
            {
                bool ok = false;
                const double value = QLocale().toDouble(text.trimmed(), &ok);
                const double cValue = ok ? value : text.trimmed().toDouble(&ok);
                selectedAssembly->components[row].laborHours = (ok && cValue >= 0.0) ? cValue : qQNaN();
                m_componentsTable->item(row, PDFEstimateLibraryDialogHelper::ComponentColumnExtended)->setText(getExtendedText(selectedAssembly->components[row]));
                updateUnitPrice();
            }
        });
        m_componentsTable->setCellWidget(row, PDFEstimateLibraryDialogHelper::ComponentColumnLaborHours, laborEdit);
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

    QString text = tr("Price per %1: %2").arg(pdf::PDFEstimator::getAssemblyUnit(*assembly), pdf::PDFEstimator::formatCurrency(m_library.getUnitPrice(*assembly)));
    if (assembly->hasFormula())
    {
        text += QStringLiteral(" ") + tr("+ parts by formula");
    }
    const pdf::PDFReal laborHours = m_library.getLaborHours(*assembly);
    if (laborHours > 0.0)
    {
        text += QStringLiteral("    ") + tr("Labor: %1 hr per %2").arg(pdf::PDFEstimator::formatLaborUnit(laborHours), pdf::PDFEstimator::getAssemblyUnit(*assembly));
    }
    m_unitPriceLabel->setText(text);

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

        case PDFEstimateLibraryDialogHelper::ItemColumnSellPrice:
        {
            bool ok = false;
            QString number = text;
            number.remove(QLocale().currencySymbol()).remove(QLatin1Char('$')).remove(QLocale().groupSeparator());
            const double value = QLocale().toDouble(number.trimmed(), &ok);
            if (text.isEmpty())
            {
                item.sellPrice = qQNaN();
            }
            else if (ok && std::isfinite(value) && value >= 0.0)
            {
                item.sellPrice = value;
                item.placeholder = false;
            }
            updateItemPriceCells(row);
            break;
        }

        case PDFEstimateLibraryDialogHelper::ItemColumnPlaceholder:
            item.placeholder = m_itemsTable->item(row, column)->checkState() == Qt::Checked;
            return;

        default:
            return;
    }

    updateOfferedItem(row);
    updateComponentsTable();
    updateAssembliesList();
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

void PDFEstimateLibraryDialog::onAliasesEdited(const QString& text)
{
    pdf::PDFAssembly* assembly = getSelectedAssemblyMutable();
    if (m_updating || !assembly)
    {
        return;
    }

    assembly->aliases.clear();
    for (const QString& alias : text.split(QLatin1Char(';'), Qt::SkipEmptyParts))
    {
        const QString trimmedAlias = alias.trimmed();
        if (!trimmedAlias.isEmpty() && !assembly->matchesLabel(trimmedAlias))
        {
            assembly->aliases << trimmedAlias;
        }
    }
}

void PDFEstimateLibraryDialog::startPriceListImport()
{
    onImportPriceListClicked();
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

    // Rates and rules are not added to the ones of the user, one of them is used
    bool useSettings = false;
    if (!hasSameSettings(library, m_library) && !hasSameSettings(library, pdf::PDFEstimateLibrary()))
    {
        useSettings = hasSameSettings(m_library, pdf::PDFEstimateLibrary()) ||
                      QMessageBox::question(this, tr("Import Price Library"),
                                            tr("The file has other settings than your price library: the way of pricing, sales tax, overhead and profit, "
                                               "small job rules, quote wording or wire sizes.\n\nReplace your settings by the settings of the file?"),
                                            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
    }

    const QStringList skippedAssemblies = importLibrary(library, useSettings);
    if (!skippedAssemblies.isEmpty())
    {
        QMessageBox::information(this, tr("Import Price Library"),
                                 tr("%n assembly(ies) of the file have the name of an assembly of your library and were not imported, because the takeoff would be priced twice:", nullptr, int(skippedAssemblies.size())) +
                                 QStringLiteral("\n\n") + skippedAssemblies.mid(0, 20).join(QChar('\n')) + (skippedAssemblies.size() > 20 ? QStringLiteral("\n...") : QString()));
    }
}

bool PDFEstimateLibraryDialog::hasSameSettings(const pdf::PDFEstimateLibrary& left, const pdf::PDFEstimateLibrary& right)
{
    return left.pricing == right.pricing &&
           left.materialTaxPercent == right.materialTaxPercent &&
           left.markupPercent == right.markupPercent &&
           left.smallJobRules == right.smallJobRules &&
           left.quoteWording == right.quoteWording &&
           left.wireSizing == right.wireSizing;
}

QStringList PDFEstimateLibraryDialog::importLibrary(const pdf::PDFEstimateLibrary& library, bool useSettings)
{
    if (useSettings)
    {
        m_library.pricing = library.pricing;
        m_library.materialTaxPercent = library.materialTaxPercent;
        m_library.markupPercent = library.markupPercent;
        m_library.smallJobRules = library.smallJobRules;
        m_library.quoteWording = library.quoteWording;
        m_library.wireSizing = library.wireSizing;
        updateRates();
    }

    // Items without a crew are installed by the default crew of the file. The default crew of
    // the user can have another rate, so the items get the crew of the file.
    const pdf::PDFLaborCrew* fileCrew = library.getItemCrew(pdf::PDFCostItem());
    const pdf::PDFLaborCrew* userCrew = m_library.getItemCrew(pdf::PDFCostItem());
    const QString crewIdOfItems = (fileCrew && userCrew && fileCrew->id != userCrew->id) ? fileCrew->id : QString();

    // Items and assemblies of the file are added, the ones already in the library (same id) are replaced
    for (const pdf::PDFCostItem& fileItem : library.items)
    {
        pdf::PDFCostItem item = fileItem;
        if (!library.findCrew(item.crewId))
        {
            item.crewId = crewIdOfItems;
        }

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
    for (const pdf::PDFLaborCrew& crew : library.crews)
    {
        auto it = std::find_if(m_library.crews.begin(), m_library.crews.end(), [&crew](const pdf::PDFLaborCrew& existingCrew) { return existingCrew.id == crew.id; });
        if (it != m_library.crews.end())
        {
            *it = crew;
        }
        else
        {
            m_library.crews.push_back(crew);
        }
    }
    if (!userCrew)
    {
        m_library.defaultCrewId = library.defaultCrewId;
    }
    for (const pdf::PDFLaborFactor& factor : library.laborFactors)
    {
        if (!m_library.findLaborFactorByName(factor.name))
        {
            m_library.laborFactors.push_back(factor);
        }
    }
    updateLaborPage();

    QStringList skippedAssemblies;
    for (const pdf::PDFAssembly& assembly : library.assemblies)
    {
        auto it = std::find_if(m_library.assemblies.begin(), m_library.assemblies.end(), [&assembly](const pdf::PDFAssembly& existingAssembly) { return existingAssembly.id == assembly.id; });
        if (it != m_library.assemblies.end())
        {
            *it = assembly;
        }
        else if (hasAssemblyOfName(assembly))
        {
            skippedAssemblies << assembly.name;
        }
        else
        {
            // A label priced by an assembly of the user is not priced by the new assembly too
            pdf::PDFAssembly newAssembly = assembly;
            pdf::PDFAssembly labelAssembly = assembly;
            newAssembly.aliases.removeIf([this, &labelAssembly](const QString& alias)
            {
                labelAssembly.name = alias;
                return hasAssemblyOfName(labelAssembly);
            });
            m_library.assemblies.push_back(std::move(newAssembly));
        }
    }

    updateItemsTable();
    updateAssembliesList();
    updateAssemblyEditor();
    return skippedAssemblies;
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

QString PDFEstimateLibraryDialog::addCrew(const QString& name, pdf::PDFReal rate)
{
    pdf::PDFLaborCrew crew;
    crew.id = pdf::PDFEstimateLibrary::createId();
    crew.name = name;
    crew.rate = rate;
    m_library.crews.push_back(crew);
    if (m_library.defaultCrewId.isEmpty())
    {
        m_library.defaultCrewId = crew.id;
    }

    updateLaborPage();
    updateItemsTable();
    updateComponentsTable();
    updateAssembliesList();
    return crew.id;
}

void PDFEstimateLibraryDialog::removeCrew(int row)
{
    if (row < 0 || size_t(row) >= m_library.crews.size())
    {
        return;
    }

    m_library.removeCrew(m_library.crews[row].id);
    updateLaborPage();
    updateItemsTable();
    updateComponentsTable();
    updateAssembliesList();
}

QString PDFEstimateLibraryDialog::addLaborFactor(const QString& name, pdf::PDFReal percent, bool wholeJob)
{
    pdf::PDFLaborFactor factor;
    factor.id = pdf::PDFEstimateLibrary::createId();
    factor.name = name;
    factor.percent = percent;
    factor.wholeJob = wholeJob;
    m_library.laborFactors.push_back(factor);
    updateLaborPage();
    return factor.id;
}

void PDFEstimateLibraryDialog::removeLaborFactor(int row)
{
    if (row < 0 || size_t(row) >= m_library.laborFactors.size())
    {
        return;
    }

    m_library.laborFactors.erase(std::next(m_library.laborFactors.begin(), row));
    updateLaborPage();
}

bool PDFEstimateLibraryDialog::importLaborUnits(const QString& fileName, QString* message)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        if (message)
        {
            *message = tr("Can't open the file '%1'.").arg(QDir::toNativeSeparators(fileName));
        }
        return false;
    }

    int updatedCount = 0;
    int addedCount = 0;
    QString errorMessage;
    QStringList skippedItems;
    const bool isImported = m_library.importLaborUnits(file.readAll(), updatedCount, addedCount, &errorMessage, &skippedItems);
    const QString skippedText = skippedItems.isEmpty() ? QString()
                                                       : QStringLiteral("\n\n") + tr("%n item(s) left out, because their unit differs:", nullptr, int(skippedItems.size())) +
                                                         QStringLiteral("\n") + skippedItems.mid(0, 15).join(QChar('\n')) + (skippedItems.size() > 15 ? QStringLiteral("\n...") : QString());
    if (!isImported)
    {
        if (message)
        {
            *message = errorMessage + skippedText;
        }
        return false;
    }

    if (message)
    {
        *message = tr("Labor units imported: %1 cost items updated, %2 added.").arg(updatedCount).arg(addedCount) + skippedText;
    }

    updateItemsTable();
    updateComponentsTable();
    updateAssembliesList();
    return true;
}

void PDFEstimateLibraryDialog::onImportLaborUnitsClicked()
{
    const QString fileName = QFileDialog::getOpenFileName(this, tr("Import Labor Units"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), tr("CSV file (*.csv *.txt)"));
    if (fileName.isEmpty())
    {
        return;
    }

    QString message;
    if (importLaborUnits(fileName, &message))
    {
        QMessageBox::information(this, tr("Import Labor Units"), message);
        m_tabWidget->setCurrentIndex(1);
    }
    else
    {
        QMessageBox::critical(this, tr("Import Labor Units"), message);
    }
}

void PDFEstimateLibraryDialog::updateLaborPage()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);

    m_crewsTable->setRowCount(int(m_library.crews.size()));
    for (int row = 0; row < int(m_library.crews.size()); ++row)
    {
        const pdf::PDFLaborCrew& crew = m_library.crews[row];
        const QString crewId = crew.id;
        m_crewsTable->setItem(row, 0, new QTableWidgetItem(crew.name));

        QDoubleSpinBox* rateSpinBox = PDFEstimateLibraryDialogHelper::createMoneySpinBox(m_crewsTable);
        rateSpinBox->setValue(crew.rate);
        connect(rateSpinBox, &QDoubleSpinBox::valueChanged, this, [this, crewId](double value)
        {
            auto it = std::find_if(m_library.crews.begin(), m_library.crews.end(), [&crewId](const pdf::PDFLaborCrew& existingCrew) { return existingCrew.id == crewId; });
            if (it != m_library.crews.end())
            {
                it->rate = value;
                it->placeholder = false;
                const int crewRow = int(std::distance(m_library.crews.begin(), it));
                if (QTableWidgetItem* placeholderItem = m_crewsTable->item(crewRow, 2))
                {
                    pdf::PDFTemporaryValueChange<bool> updatingGuard(&m_updating, true);
                    placeholderItem->setCheckState(Qt::Unchecked);
                }
                updateComponentsTable();
                updateAssembliesList();
            }
        });
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(rateSpinBox);
        m_crewsTable->setCellWidget(row, 1, rateSpinBox);

        QTableWidgetItem* placeholderItem = new QTableWidgetItem();
        placeholderItem->setFlags((placeholderItem->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        placeholderItem->setCheckState(crew.placeholder ? Qt::Checked : Qt::Unchecked);
        m_crewsTable->setItem(row, 2, placeholderItem);
    }

    m_defaultCrewComboBox->clear();
    for (const pdf::PDFLaborCrew& crew : m_library.crews)
    {
        m_defaultCrewComboBox->addItem(crew.name, crew.id);
    }
    const pdf::PDFLaborCrew* defaultCrew = m_library.findCrew(m_library.defaultCrewId);
    if (!defaultCrew && !m_library.crews.empty())
    {
        defaultCrew = &m_library.crews.front();
    }
    m_defaultCrewComboBox->setCurrentIndex(defaultCrew ? m_defaultCrewComboBox->findData(defaultCrew->id) : -1);
    m_defaultCrewComboBox->setEnabled(!m_library.crews.empty());

    m_factorsTable->setRowCount(int(m_library.laborFactors.size()));
    for (int row = 0; row < int(m_library.laborFactors.size()); ++row)
    {
        const pdf::PDFLaborFactor& factor = m_library.laborFactors[row];
        const QString factorId = factor.id;
        m_factorsTable->setItem(row, 0, new QTableWidgetItem(factor.name));

        QDoubleSpinBox* percentSpinBox = new QDoubleSpinBox(m_factorsTable);
        percentSpinBox->setRange(-100.0, 1000.0);
        percentSpinBox->setDecimals(1);
        percentSpinBox->setSuffix(tr(" %"));
        percentSpinBox->setFrame(false);
        percentSpinBox->setButtonSymbols(QAbstractSpinBox::NoButtons);
        percentSpinBox->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        percentSpinBox->setValue(factor.percent);
        connect(percentSpinBox, &QDoubleSpinBox::valueChanged, this, [this, factorId](double value)
        {
            auto it = std::find_if(m_library.laborFactors.begin(), m_library.laborFactors.end(), [&factorId](const pdf::PDFLaborFactor& existingFactor) { return existingFactor.id == factorId; });
            if (it != m_library.laborFactors.end())
            {
                it->percent = value;
            }
        });
        pdf::PDFWidgetUtils::ignoreWheelWithoutFocus(percentSpinBox);
        m_factorsTable->setCellWidget(row, 1, percentSpinBox);

        QTableWidgetItem* wholeJobItem = new QTableWidgetItem();
        wholeJobItem->setFlags((wholeJobItem->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsEditable);
        wholeJobItem->setCheckState(factor.wholeJob ? Qt::Checked : Qt::Unchecked);
        m_factorsTable->setItem(row, 2, wholeJobItem);
    }
}

void PDFEstimateLibraryDialog::onCrewCellChanged(int row, int column)
{
    if (m_updating || row < 0 || size_t(row) >= m_library.crews.size())
    {
        return;
    }

    if (column == 2 && m_crewsTable->item(row, column))
    {
        m_library.crews[row].placeholder = m_crewsTable->item(row, column)->checkState() == Qt::Checked;
        return;
    }

    if (column != 0)
    {
        return;
    }

    const QString text = m_crewsTable->item(row, column) ? m_crewsTable->item(row, column)->text().trimmed() : QString();
    if (!text.isEmpty())
    {
        m_library.crews[row].name = text;
        updateLaborPage();
        updateItemsTable();
    }
}

void PDFEstimateLibraryDialog::onFactorCellChanged(int row, int column)
{
    if (m_updating || row < 0 || size_t(row) >= m_library.laborFactors.size())
    {
        return;
    }

    QTableWidgetItem* item = m_factorsTable->item(row, column);
    if (!item)
    {
        return;
    }

    if (column == 0 && !item->text().trimmed().isEmpty())
    {
        m_library.laborFactors[row].name = item->text().trimmed();
    }
    else if (column == 2)
    {
        m_library.laborFactors[row].wholeJob = item->checkState() == Qt::Checked;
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
    if (QTableWidgetItem* sellCell = m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnSellPrice))
    {
        sellCell->setText(item.hasSellPrice() ? QLocale().toString(item.sellPrice, 'f', pdf::PDFPriceListImport::getUnitCostDecimals(item.sellPrice)) : QString());
    }
    if (QTableWidgetItem* placeholderCell = m_itemsTable->item(row, PDFEstimateLibraryDialogHelper::ItemColumnPlaceholder))
    {
        placeholderCell->setCheckState(item.placeholder ? Qt::Checked : Qt::Unchecked);
    }
    updateOldPrices();
}

void PDFEstimateLibraryDialog::createQuotePage()
{
    QWidget* page = new QWidget(m_tabWidget);

    // Standard wording of the quotes
    const std::array<std::pair<QString, QString>, 6> wordingFields = { std::make_pair(QString("quoteIntroEdit"), tr("Introduction:")),
                                                                       std::make_pair(QString("quoteScopeEdit"), tr("Scope of work:")),
                                                                       std::make_pair(QString("quoteInclusionsEdit"), tr("Inclusions (one per line):")),
                                                                       std::make_pair(QString("quoteExclusionsEdit"), tr("Exclusions (one per line):")),
                                                                       std::make_pair(QString("quoteAssumptionsEdit"), tr("Assumptions (one per line):")),
                                                                       std::make_pair(QString("quoteTermsEdit"), tr("Terms and conditions:")) };
    QFormLayout* wordingLayout = new QFormLayout();
    for (size_t i = 0; i < wordingFields.size(); ++i)
    {
        QTextEdit* edit = new QTextEdit(page);
        edit->setObjectName(wordingFields[i].first);
        edit->setAcceptRichText(false);
        edit->setFixedHeight(edit->fontMetrics().lineSpacing() * 4 + pdf::PDFWidgetUtils::scaleDPI_y(this, 12));
        connect(edit, &QTextEdit::textChanged, this, [this]()
        {
            if (m_updating)
            {
                return;
            }
            pdf::PDFQuoteWording& wording = m_library.quoteWording;
            QString* texts[] = { &wording.intro, &wording.scope, &wording.inclusions, &wording.exclusions, &wording.assumptions, &wording.terms };
            for (size_t j = 0; j < m_wordingEdits.size(); ++j)
            {
                *texts[j] = m_wordingEdits[j]->toPlainText();
            }
        });
        m_wordingEdits[i] = edit;
        wordingLayout->addRow(wordingFields[i].second, edit);
    }

    // Rules of small jobs
    auto createAmountSpinBox = [this, page](const QString& objectName, const QString& toolTip)
    {
        QDoubleSpinBox* spinBox = new QDoubleSpinBox(page);
        spinBox->setObjectName(objectName);
        spinBox->setRange(0.0, 1e9);
        spinBox->setDecimals(2);
        spinBox->setPrefix(QLocale().currencySymbol());
        spinBox->setToolTip(toolTip);
        return spinBox;
    };
    m_minimumChargeSpinBox = createAmountSpinBox("minimumChargeSpinBox", tr("The base bid is at least this amount (a Minimum charge line is added). 0 = no minimum."));
    m_travelSpinBox = createAmountSpinBox("travelPerCrewDaySpinBox", tr("Travel charged for each crew-day of the labor of the base bid. 0 = no travel."));
    m_mobilizationSpinBox = createAmountSpinBox("mobilizationChargeSpinBox", tr("Charge of each extra mobilization (the number is set in the estimate worksheet of the job). 0 = none."));
    m_crewDayHoursSpinBox = new QDoubleSpinBox(page);
    m_crewDayHoursSpinBox->setObjectName("crewDayHoursSpinBox");
    m_crewDayHoursSpinBox->setRange(1.0, 24.0);
    m_crewDayHoursSpinBox->setDecimals(1);
    m_crewDayHoursSpinBox->setSuffix(tr(" hr"));
    m_crewDayHoursSpinBox->setToolTip(tr("Hours of a crew-day (crew hours of the labor lines)"));
    m_roundCrewDaysCheckBox = new QCheckBox(tr("Round the labor up to whole crew-days"), page);
    m_roundCrewDaysCheckBox->setObjectName("roundCrewDaysCheckBox");

    auto saveRules = [this]()
    {
        if (m_updating)
        {
            return;
        }
        pdf::PDFSmallJobRules& rules = m_library.smallJobRules;
        rules.minimumCharge = m_minimumChargeSpinBox->value();
        rules.travelPerCrewDay = m_travelSpinBox->value();
        rules.mobilizationCharge = m_mobilizationSpinBox->value();
        rules.crewDayHours = m_crewDayHoursSpinBox->value();
        rules.roundUpToCrewDays = m_roundCrewDaysCheckBox->isChecked();
    };
    for (QDoubleSpinBox* spinBox : { m_minimumChargeSpinBox, m_travelSpinBox, m_mobilizationSpinBox, m_crewDayHoursSpinBox })
    {
        connect(spinBox, &QDoubleSpinBox::valueChanged, this, saveRules);
    }
    connect(m_roundCrewDaysCheckBox, &QCheckBox::toggled, this, saveRules);

    QFormLayout* rulesLayout = new QFormLayout();
    rulesLayout->addRow(tr("Minimum charge:"), m_minimumChargeSpinBox);
    rulesLayout->addRow(tr("Travel per crew-day:"), m_travelSpinBox);
    rulesLayout->addRow(tr("Extra mobilization:"), m_mobilizationSpinBox);
    rulesLayout->addRow(tr("Crew-day:"), m_crewDayHoursSpinBox);
    rulesLayout->addRow(QString(), m_roundCrewDaysCheckBox);

    // Wire sizing of the circuits
    m_voltageSpinBox = new QDoubleSpinBox(page);
    m_voltageSpinBox->setObjectName("wireVoltageSpinBox");
    m_voltageSpinBox->setRange(1.0, 100000.0);
    m_voltageSpinBox->setDecimals(0);
    m_voltageSpinBox->setSuffix(tr(" V"));
    m_phasesComboBox = new QComboBox(page);
    m_phasesComboBox->setObjectName("wirePhasesComboBox");
    m_phasesComboBox->addItem(tr("One phase"), 1);
    m_phasesComboBox->addItem(tr("Three phases"), 3);
    m_maxDropSpinBox = new QDoubleSpinBox(page);
    m_maxDropSpinBox->setObjectName("wireMaxDropSpinBox");
    m_maxDropSpinBox->setRange(0.1, 100.0);
    m_maxDropSpinBox->setDecimals(1);
    m_maxDropSpinBox->setSuffix(QStringLiteral(" %"));
    m_wattsPerFixtureSpinBox = new QDoubleSpinBox(page);
    m_wattsPerFixtureSpinBox->setObjectName("wireWattsPerFixtureSpinBox");
    m_wattsPerFixtureSpinBox->setRange(0.0, 1e6);
    m_wattsPerFixtureSpinBox->setDecimals(0);
    m_wattsPerFixtureSpinBox->setSuffix(tr(" W"));
    m_wattsPerFixtureSpinBox->setToolTip(tr("Load of each fixture of a circuit, whose runs have no property Load (A)"));
    m_conductorComboBox = new QComboBox(page);
    m_conductorComboBox->setObjectName("wireConductorComboBox");
    m_conductorComboBox->addItem(tr("Copper"), false);
    m_conductorComboBox->addItem(tr("Aluminum"), true);
    m_smallestWireComboBox = new QComboBox(page);
    m_smallestWireComboBox->setObjectName("wireSmallestComboBox");
    m_largestWireComboBox = new QComboBox(page);
    m_largestWireComboBox->setObjectName("wireLargestComboBox");
    m_largestWireComboBox->setToolTip(tr("Largest wire you pull: a circuit, which needs more for its voltage drop, gets a warning"));
    for (const pdf::PDFVoltageDrop::WireSize& size : pdf::PDFVoltageDrop::getWireSizes())
    {
        m_smallestWireComboBox->addItem(size.name);
        m_largestWireComboBox->addItem(size.name);
    }

    auto saveWireSizing = [this]()
    {
        if (m_updating)
        {
            return;
        }
        pdf::PDFWireSizingSettings& settings = m_library.wireSizing;
        settings.voltage = m_voltageSpinBox->value();
        settings.phases = m_phasesComboBox->currentData().toInt();
        settings.maxDropPercent = m_maxDropSpinBox->value();
        settings.wattsPerFixture = m_wattsPerFixtureSpinBox->value();
        settings.aluminum = m_conductorComboBox->currentData().toBool();
        settings.smallestSize = m_smallestWireComboBox->currentText();
        settings.largestSize = m_largestWireComboBox->currentText();
    };
    for (QDoubleSpinBox* spinBox : { m_voltageSpinBox, m_maxDropSpinBox, m_wattsPerFixtureSpinBox })
    {
        connect(spinBox, &QDoubleSpinBox::valueChanged, this, saveWireSizing);
    }
    for (QComboBox* comboBox : { m_phasesComboBox, m_conductorComboBox, m_smallestWireComboBox, m_largestWireComboBox })
    {
        connect(comboBox, &QComboBox::currentIndexChanged, this, saveWireSizing);
    }

    QFormLayout* wireLayout = new QFormLayout();
    wireLayout->addRow(tr("Voltage:"), m_voltageSpinBox);
    wireLayout->addRow(tr("Phases:"), m_phasesComboBox);
    wireLayout->addRow(tr("Voltage drop up to:"), m_maxDropSpinBox);
    wireLayout->addRow(tr("Load of a fixture:"), m_wattsPerFixtureSpinBox);
    wireLayout->addRow(tr("Conductors:"), m_conductorComboBox);
    wireLayout->addRow(tr("Smallest wire:"), m_smallestWireComboBox);
    wireLayout->addRow(tr("Largest wire:"), m_largestWireComboBox);

    QLabel* hintLabel = new QLabel(tr("The standard wording fills the empty texts of the quote of each job. The small job rules add their lines to the base bid of the estimate worksheet. "
                                      "The wire sizing is used by Circuits and Wire Sizes of the estimator. "
                                      "All are kept in the price library file, so a private rate file keeps them private."), page);
    hintLabel->setWordWrap(true);

    QVBoxLayout* rightLayout = new QVBoxLayout();
    rightLayout->addWidget(new QLabel(tr("Small jobs"), page));
    rightLayout->addLayout(rulesLayout);
    rightLayout->addWidget(new QLabel(tr("Wire sizing of the circuits"), page));
    rightLayout->addLayout(wireLayout);
    rightLayout->addStretch(1);

    QHBoxLayout* columnsLayout = new QHBoxLayout();
    columnsLayout->addLayout(wordingLayout, 2);
    columnsLayout->addLayout(rightLayout, 1);

    QVBoxLayout* layout = new QVBoxLayout(page);
    layout->addWidget(hintLabel);
    layout->addLayout(columnsLayout, 1);

    m_tabWidget->addTab(page, tr("Quote && Small Jobs"));
}

void PDFEstimateLibraryDialog::updateQuotePage()
{
    if (!m_minimumChargeSpinBox)
    {
        return;
    }

    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
    const pdf::PDFQuoteWording& wording = m_library.quoteWording;
    const QString texts[] = { wording.intro, wording.scope, wording.inclusions, wording.exclusions, wording.assumptions, wording.terms };
    for (size_t i = 0; i < m_wordingEdits.size(); ++i)
    {
        if (m_wordingEdits[i]->toPlainText() != texts[i])
        {
            m_wordingEdits[i]->setPlainText(texts[i]);
        }
    }
    const pdf::PDFSmallJobRules& rules = m_library.smallJobRules;
    m_minimumChargeSpinBox->setValue(rules.minimumCharge);
    m_travelSpinBox->setValue(rules.travelPerCrewDay);
    m_mobilizationSpinBox->setValue(rules.mobilizationCharge);
    m_crewDayHoursSpinBox->setValue(rules.crewDayHours);
    m_roundCrewDaysCheckBox->setChecked(rules.roundUpToCrewDays);

    const pdf::PDFWireSizingSettings& wireSizing = m_library.wireSizing;
    m_voltageSpinBox->setValue(wireSizing.voltage);
    m_phasesComboBox->setCurrentIndex(qMax(0, m_phasesComboBox->findData(wireSizing.phases)));
    m_maxDropSpinBox->setValue(wireSizing.maxDropPercent);
    m_wattsPerFixtureSpinBox->setValue(wireSizing.wattsPerFixture);
    m_conductorComboBox->setCurrentIndex(wireSizing.aluminum ? 1 : 0);
    m_smallestWireComboBox->setCurrentIndex(qMax(0, pdf::PDFVoltageDrop::findWireSize(wireSizing.smallestSize)));
    m_largestWireComboBox->setCurrentIndex(qMax(0, pdf::PDFVoltageDrop::findWireSize(wireSizing.largestSize)));
}

void PDFEstimateLibraryDialog::updateRates()
{
    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
    m_pricingComboBox->setCurrentIndex(qMax(0, m_pricingComboBox->findData(int(m_library.pricing))));
    m_taxSpinBox->setValue(m_library.materialTaxPercent);
    m_markupSpinBox->setValue(m_library.markupPercent);

    // Sell prices are all-in prices, the tax is in them; the markup prices the items without a sell price
    const bool sellPricing = m_library.pricing == pdf::PDFEstimatePricing::Sell;
    m_taxSpinBox->setEnabled(!sellPricing);
    m_markupSpinBox->setToolTip(sellPricing ? tr("Overhead and profit of the items without a sell price (the cost is increased by it)")
                                            : tr("Overhead and profit added to the cost and the tax"));
    updateQuotePage();
}

void PDFEstimateLibraryDialog::updateLibraryFileLabel()
{
    const QString fileName = m_libraryFile.isEmpty() ? pdf::PDFEstimateLibrary::getBuiltInFileName() : m_libraryFile;
    m_libraryFileLabel->setText(QDir::toNativeSeparators(fileName));
    m_defaultLibraryFileButton->setEnabled(!m_libraryFile.isEmpty());
}

void PDFEstimateLibraryDialog::setLibraryFile(const QString& fileName)
{
    const QString newFile = fileName.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(fileName).absoluteFilePath());
    const QString effectiveFile = newFile.isEmpty() ? pdf::PDFEstimateLibrary::getBuiltInFileName() : newFile;

    // An existing library of the file is used, a new file gets the library of the dialog
    if (QFile::exists(effectiveFile))
    {
        QFile file(effectiveFile);
        bool ok = false;
        pdf::PDFEstimateLibrary library;
        if (file.open(QFile::ReadOnly))
        {
            library = pdf::PDFEstimateLibrary::fromJson(file.readAll(), &ok);
        }
        if (!ok)
        {
            QMessageBox::critical(this, tr("Price Library File"), tr("The file '%1' is not a price library.").arg(QDir::toNativeSeparators(effectiveFile)));
            return;
        }
        m_library = std::move(library);
        m_baseLibrary = m_library;
        m_pricedItemIds.clear();
        updateLaborPage();
        updateRates();
        updateItemsTable();
        updateAssembliesList();
        if (m_assembliesList->currentRow() < 0 && m_assembliesList->count() > 0)
        {
            m_assembliesList->setCurrentRow(0);
        }
        updateAssemblyEditor();
    }

    m_libraryFile = newFile;
    m_libraryFileChanged = true;
    updateLibraryFileLabel();
}

void PDFEstimateLibraryDialog::accept()
{
    // An assembly without a name would be dropped with its parts, when the library is read again
    for (pdf::PDFAssembly& assembly : m_library.assemblies)
    {
        if (assembly.name.trimmed().isEmpty())
        {
            const pdf::PDFAssembly* baseAssembly = m_baseLibrary.findAssembly(assembly.id);
            assembly.name = baseAssembly && !baseAssembly->name.trimmed().isEmpty() ? baseAssembly->name : tr("New Assembly");
        }
    }

    if (m_libraryFileChanged && !pdf::PDFEstimateLibrary::setLibraryFile(m_libraryFile))
    {
        QMessageBox::critical(this, tr("Price Library File"), tr("The choice of the price library file can't be saved."));
        return;
    }

    BaseClass::accept();
}

pdf::PDFEstimateLibrary PDFEstimateLibraryDialog::getLibraryToSave(const QString& fileName) const
{
    return pdf::PDFEstimateLibrary::mergeWithFile(m_baseLibrary, m_library, fileName);
}

bool PDFEstimateLibraryDialog::checkLibraryFile(QWidget* parent, const QString& fileName, const QString& hint)
{
    const QString errorMessage = pdf::PDFEstimateLibrary::getFileError(fileName);
    if (errorMessage.isEmpty())
    {
        return true;
    }

    if (!pdf::PDFEstimateLibrary::isChosenLibraryMissing(fileName))
    {
        // An empty library would be edited and written over the prices of the user
        QMessageBox::critical(parent, tr("Price Library"), hint.isEmpty() ? errorMessage : QString("%1\n\n%2").arg(errorMessage, hint));
        return false;
    }

    // The library is opened only by its file, so the file is found here
    QMessageBox messageBox(QMessageBox::Warning, tr("Price Library"),
                           tr("%1\n\nConnect the drive or the folder and try it again, show where the file is now, or use the price library of this computer.").arg(errorMessage),
                           QMessageBox::Cancel, parent);
    QPushButton* locateButton = messageBox.addButton(tr("Find File..."), QMessageBox::AcceptRole);
    locateButton->setObjectName("findLibraryFileButton");
    QPushButton* defaultButton = messageBox.addButton(tr("Use Library of This Computer"), QMessageBox::DestructiveRole);
    defaultButton->setObjectName("useDefaultLibraryButton");
    messageBox.setDefaultButton(QMessageBox::Cancel);
    messageBox.exec();

    if (messageBox.clickedButton() == defaultButton)
    {
        return pdf::PDFEstimateLibrary::setLibraryFile(QString()) && checkLibraryFile(parent, fileName, hint);
    }

    if (messageBox.clickedButton() == locateButton)
    {
        const QString newFileName = QFileDialog::getOpenFileName(parent, tr("Price Library File"), QFileInfo(pdf::PDFEstimateLibrary::getChosenLibraryFile()).absolutePath(), tr("Price library (*.json)"));
        if (newFileName.isEmpty())
        {
            return false;
        }

        const QString newFileError = pdf::PDFEstimateLibrary::getFileError(newFileName);
        if (!newFileError.isEmpty())
        {
            QMessageBox::critical(parent, tr("Price Library"), newFileError);
            return false;
        }
        return pdf::PDFEstimateLibrary::setLibraryFile(newFileName);
    }

    return false;
}

bool PDFEstimateLibraryDialog::isModified() const
{
    return m_libraryFileChanged || !(m_library == m_originalLibrary);
}

void PDFEstimateLibraryDialog::reject()
{
    // Escape, Cancel and the close button of the window would drop the typed prices silently
    if (isModified())
    {
        const QMessageBox::StandardButton button = QMessageBox::question(this, windowTitle(), tr("The price library has been changed. Do you want to keep the changes?"),
                                                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (button == QMessageBox::Save)
        {
            accept();
            return;
        }
        if (button != QMessageBox::Discard)
        {
            return;
        }
    }

    BaseClass::reject();
}

void PDFEstimateLibraryDialog::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        if (event->modifiers().testFlag(Qt::ControlModifier))
        {
            accept();
            return;
        }

        // Enter confirms a typed price or name. It closes the dialog only from a button,
        // otherwise the dialog would close after the first typed price.
        if (!qobject_cast<QAbstractButton*>(focusWidget()) || qobject_cast<QCheckBox*>(focusWidget()))
        {
            event->accept();
            return;
        }
    }

    BaseClass::keyPressEvent(event);
}

void PDFEstimateLibraryDialog::updateOldPrices()
{
    const QDate today = QDate::currentDate();
    const int days = m_oldPricesDaysSpinBox->value();
    const bool filter = m_oldPricesCheckBox->isChecked();
    const QString textFilter = m_itemsFilterEdit->text().trimmed();

    pdf::PDFTemporaryValueChange<bool> guard(&m_updating, true);
    for (int row = 0; row < m_itemsTable->rowCount() && size_t(row) < m_library.items.size(); ++row)
    {
        const pdf::PDFCostItem& item = m_library.items[row];
        const bool isOld = item.isPriceOlderThan(days, today);
        const bool isFound = textFilter.isEmpty() || item.name.contains(textFilter, Qt::CaseInsensitive) ||
                             item.catalogNumber.contains(textFilter, Qt::CaseInsensitive) || item.supplier.contains(textFilter, Qt::CaseInsensitive) ||
                             pdf::PDFEstimator::getCategoryName(item.category).contains(textFilter, Qt::CaseInsensitive);
        m_itemsTable->setRowHidden(row, (filter && !isOld) || !isFound);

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
