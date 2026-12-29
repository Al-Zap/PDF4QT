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

#ifndef PDFESTIMATELIBRARYDIALOG_H
#define PDFESTIMATELIBRARYDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfestimate.h"
#include "pdfpricelist.h"

#include <QDialog>

#include <set>
#include <array>

class QLabel;
class QSpinBox;
class QCheckBox;
class QLineEdit;
class QComboBox;
class QTabWidget;
class QListWidget;
class QPushButton;
class QTextEdit;
class QTableWidget;
class QDoubleSpinBox;

namespace pdfviewer
{

/// Editor of the price library: cost items (material, labor, equipment, ...
/// with their unit costs), assemblies (what a fixture type or a measured length
/// costs) and the rates of the estimate (sales tax, overhead and profit)
class PDF4QTLIBGUILIBSHARED_EXPORT PDFEstimateLibraryDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFEstimateLibraryDialog(pdf::PDFEstimateLibrary library, QWidget* parent);
    virtual ~PDFEstimateLibraryDialog() override;

    const pdf::PDFEstimateLibrary& getLibrary() const { return m_library; }

    /// Returns the library to be saved into the file: changes saved there by another program
    /// (editor, estimator, another user of a shared rate file) since the dialog was opened are
    /// merged with the changes of the dialog (see PDFEstimateLibrary::merge)
    /// \param fileName File, into which the library will be saved (empty = default file)
    pdf::PDFEstimateLibrary getLibraryToSave(const QString& fileName) const;

    /// Checks, that the library of the file can be read, before it is edited. An error is shown,
    /// a missing file chosen by the user can be found, or the library of this computer used.
    /// Returns false, if the library can't be used.
    /// \param parent Parent of the messages
    /// \param fileName File of the library (empty = default file)
    /// \param hint What to do with a damaged file (optional)
    static bool checkLibraryFile(QWidget* parent, const QString& fileName, const QString& hint = QString());

    /// Chooses the file of the price library (empty = the file next to the tool chest).
    /// The library of an existing file replaces the library of the dialog, a new file
    /// gets the library of the dialog. The choice is stored, when the dialog is accepted.
    void setLibraryFile(const QString& fileName);

    /// Returns the chosen library file (empty = the file next to the tool chest)
    const QString& getLibraryFile() const { return m_libraryFile; }

    virtual void accept() override;

    /// Returns true, if the library or the choice of its file were changed in the dialog
    bool isModified() const;

    /// Asks to keep the changes, when there are any (Escape, Cancel, close button)
    virtual void reject() override;

    /// Adds a new cost item and returns its id
    QString addItem(const QString& name = QString(), pdf::PDFCostCategory category = pdf::PDFCostCategory::Material, const QString& unit = QString(), pdf::PDFReal unitCost = 0.0);

    /// Removes the cost item (also from the assemblies)
    void removeItem(int row);

    /// Returns the names of the assemblies, which use the cost item of the row
    QStringList getAssembliesOfItem(int row) const;

    /// Adds a new assembly, selects it and returns its id
    QString addAssembly(const QString& name, pdf::PDFAssemblyBasis basis = pdf::PDFAssemblyBasis::Count, const QString& unit = QString());

    /// Removes the assembly
    void removeAssembly(int row);

    /// Selects the assembly (and shows the page of the assemblies)
    void selectAssembly(const QString& id);

    /// Shows the assembly of the line of the estimate with the item of the line selected.
    /// A line without an assembly gets a new assembly for its takeoff item (count, length
    /// or area in its unit).
    /// \param line Line of the estimate
    /// \param showPrice Show the cost item of the line on the page of the cost items,
    ///        ready for its price to be typed
    void showEstimateLine(const pdf::PDFEstimateLine& line, bool showPrice = false);

    /// Shows the cost item on the page of the cost items with the focus in its unit cost.
    /// Returns false, if the library has no such item.
    bool selectItem(const QString& itemId);

    /// Adds the cost item to the selected assembly
    void addComponent(const QString& itemId, pdf::PDFReal quantity = 1.0);

    /// Removes the item of the selected assembly
    void removeComponent(int row);

    /// Adds the items and assemblies of the example library. Items and assemblies, whose
    /// names are in the library already, are not added again.
    void addExample();

    /// Adds the items, crews, labor factors and assemblies of another library, the ones
    /// already in the library (same id) are replaced. Assemblies of another id, whose name
    /// is already used by an assembly of the same basis, are not added, because the takeoff
    /// of the name would be priced twice.
    /// \param library Imported library
    /// \param useSettings Use also the settings of the library (pricing, tax, overhead and
    ///        profit, small job rules, quote wording, wire sizes) in place of the own ones
    /// \returns Names of the assemblies, which were not added
    QStringList importLibrary(const pdf::PDFEstimateLibrary& library, bool useSettings = false);

    /// Returns true, if the settings, which are not items, crews or assemblies, are the same
    static bool hasSameSettings(const pdf::PDFEstimateLibrary& left, const pdf::PDFEstimateLibrary& right);

    /// Adds a crew and returns its id
    QString addCrew(const QString& name, pdf::PDFReal rate);

    /// Removes the crew (its cost items get the default crew)
    void removeCrew(int row);

    /// Adds a labor factor and returns its id
    QString addLaborFactor(const QString& name, pdf::PDFReal percent, bool wholeJob = false);

    /// Removes the labor factor
    void removeLaborFactor(int row);

    /// Imports the labor units of a CSV file (see PDFEstimateLibrary::importLaborUnits).
    /// Returns false and the error message, if the file has no labor units.
    bool importLaborUnits(const QString& fileName, QString* message);

    /// Returns the selected assembly, or nullptr
    const pdf::PDFAssembly* getSelectedAssembly() const;

    /// Applies the import of a price list (prices of the matched items, new items)
    /// and returns the number of the changed or added items
    int importPriceList(const pdf::PDFPriceListImportResult& result, const pdf::PDFPriceListImportSettings& settings);

    /// Opens the import of a price list of a supplier (file dialog, columns, matched items)
    void startPriceListImport();

    /// Shows only the items, whose price is older than the number of days (or not dated)
    void setOldPricesFilter(bool enabled, int days);

    /// Sets the custom columns of the markups list (name and unit), which can
    /// price an assembly (basis "Per column total")
    void setColumns(const std::vector<std::pair<QString, QString>>& columns);

    QTabWidget* getTabWidget() const { return m_tabWidget; }
    QTableWidget* getItemsTable() const { return m_itemsTable; }
    QListWidget* getAssembliesList() const { return m_assembliesList; }
    QTableWidget* getComponentsTable() const { return m_componentsTable; }
    QLineEdit* getAssemblyNameEdit() const { return m_assemblyNameEdit; }
    QLineEdit* getAliasesEdit() const { return m_aliasesEdit; }
    QComboBox* getBasisComboBox() const { return m_basisComboBox; }
    QComboBox* getUnitComboBox() const { return m_unitComboBox; }
    QComboBox* getColumnComboBox() const { return m_columnComboBox; }
    QLabel* getUnitPriceLabel() const { return m_unitPriceLabel; }
    QDoubleSpinBox* getTaxSpinBox() const { return m_taxSpinBox; }
    QDoubleSpinBox* getMarkupSpinBox() const { return m_markupSpinBox; }
    QTableWidget* getCrewsTable() const { return m_crewsTable; }
    QTableWidget* getLaborFactorsTable() const { return m_factorsTable; }
    QComboBox* getDefaultCrewComboBox() const { return m_defaultCrewComboBox; }
    QCheckBox* getOldPricesCheckBox() const { return m_oldPricesCheckBox; }
    QSpinBox* getOldPricesDaysSpinBox() const { return m_oldPricesDaysSpinBox; }
    QLineEdit* getItemsFilterEdit() const { return m_itemsFilterEdit; }
    QLineEdit* getAssembliesFilterEdit() const { return m_assembliesFilterEdit; }

protected:
    virtual void keyPressEvent(QKeyEvent* event) override;

private:
    pdf::PDFAssembly* getSelectedAssemblyMutable();
    void updateItemsTable();
    void updateAssembliesList();
    void updateAssembliesFilter(bool selectVisible);
    void updateAssemblyEditor();
    void updateComponentsTable();
    void updateUnitPrice();
    void updateOfferedItems();
    void updateOfferedItem(int row);
    static QString getOfferedItemText(const pdf::PDFCostItem& item);
    void updateItemPriceCells(int row);
    void updateRates();
    void createQuotePage();
    void updateQuotePage();
    void updateLibraryFileLabel();
    void updateOldPrices();
    void onImportPriceListClicked();
    void updateUnitComboBox();
    void updateLaborPage();
    void onCrewCellChanged(int row, int column);
    void onFactorCellChanged(int row, int column);
    void onImportLaborUnitsClicked();
    QString getExtendedText(const pdf::PDFAssemblyComponent& component) const;
    QString getAssemblyText(const pdf::PDFAssembly& assembly) const;
    void onItemCellChanged(int row, int column);
    void onAssemblySelectionChanged();
    void onAssemblyNameEdited(const QString& text);
    void onAliasesEdited(const QString& text);
    void onBasisChanged(int index);
    void onUnitEdited(const QString& text);
    void onColumnEdited(const QString& text);
    void onImportClicked();
    bool hasAssemblyOfName(const pdf::PDFAssembly& assembly) const;
    void onExportClicked();

    pdf::PDFEstimateLibrary m_library;
    pdf::PDFEstimateLibrary m_originalLibrary;  ///< Library as the dialog was opened
    pdf::PDFEstimateLibrary m_baseLibrary;      ///< Library, from which the changes of the dialog started (the library of the chosen file)
    bool m_updating = false;

    QTabWidget* m_tabWidget = nullptr;
    QTableWidget* m_itemsTable = nullptr;
    QListWidget* m_assembliesList = nullptr;
    QWidget* m_assemblyEditor = nullptr;
    QLineEdit* m_assemblyNameEdit = nullptr;
    QLineEdit* m_aliasesEdit = nullptr;
    QComboBox* m_basisComboBox = nullptr;
    QComboBox* m_unitComboBox = nullptr;
    QComboBox* m_columnComboBox = nullptr;
    std::vector<std::pair<QString, QString>> m_columns;
    QTableWidget* m_componentsTable = nullptr;
    QComboBox* m_addComponentComboBox = nullptr;
    QLabel* m_unitPriceLabel = nullptr;
    QDoubleSpinBox* m_taxSpinBox = nullptr;
    QDoubleSpinBox* m_markupSpinBox = nullptr;
    QComboBox* m_pricingComboBox = nullptr;
    std::array<QTextEdit*, 6> m_wordingEdits = { };
    QDoubleSpinBox* m_minimumChargeSpinBox = nullptr;
    QDoubleSpinBox* m_travelSpinBox = nullptr;
    QDoubleSpinBox* m_mobilizationSpinBox = nullptr;
    QDoubleSpinBox* m_crewDayHoursSpinBox = nullptr;
    QCheckBox* m_roundCrewDaysCheckBox = nullptr;
    QDoubleSpinBox* m_voltageSpinBox = nullptr;
    QComboBox* m_phasesComboBox = nullptr;
    QDoubleSpinBox* m_maxDropSpinBox = nullptr;
    QDoubleSpinBox* m_wattsPerFixtureSpinBox = nullptr;
    QComboBox* m_conductorComboBox = nullptr;
    QComboBox* m_smallestWireComboBox = nullptr;
    QComboBox* m_largestWireComboBox = nullptr;
    QLabel* m_libraryFileLabel = nullptr;
    QPushButton* m_defaultLibraryFileButton = nullptr;
    QString m_libraryFile;
    bool m_libraryFileChanged = false;
    QTableWidget* m_crewsTable = nullptr;
    QTableWidget* m_factorsTable = nullptr;
    QComboBox* m_defaultCrewComboBox = nullptr;
    QCheckBox* m_oldPricesCheckBox = nullptr;
    QSpinBox* m_oldPricesDaysSpinBox = nullptr;
    QLineEdit* m_itemsFilterEdit = nullptr;
    QLineEdit* m_assembliesFilterEdit = nullptr;
    std::set<QString> m_pricedItemIds;  ///< Items, whose price was set in this dialog
};

}   // namespace pdfviewer

#endif // PDFESTIMATELIBRARYDIALOG_H
