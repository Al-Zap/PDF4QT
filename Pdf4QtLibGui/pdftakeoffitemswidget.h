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

#ifndef PDFTAKEOFFITEMSWIDGET_H
#define PDFTAKEOFFITEMSWIDGET_H

#include "pdfviewerglobal.h"
#include "pdfdocument.h"
#include "pdftakeoffitems.h"
#include "pdftakeofftemplate.h"

#include <QDialog>
#include <QStyledItemDelegate>
#include <QWidget>

#include <functional>
#include <map>
#include <set>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QShowEvent;
class QTableWidget;
class QTimer;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace pdf
{
class PDFPlaceMarkupTool;
struct PDFEstimateLibrary;
}

namespace pdfviewer
{
class PDFProgramController;

/// Editor of one takeoff item: name, folder, kind, style, assembly of the price library
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTakeoffItemDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Creates the dialog
    /// \param item Edited item
    /// \param folders Existing folders (offered in the folder box)
    /// \param estimateLibrary Price library (its assemblies are offered)
    /// \param kindEditable The kind can be changed (not for an item used by the markups)
    /// \param parent Parent widget
    explicit PDFTakeoffItemDialog(const pdf::PDFTakeoffItem& item,
                                  const QStringList& folders,
                                  const pdf::PDFEstimateLibrary& estimateLibrary,
                                  bool kindEditable,
                                  QWidget* parent);
    virtual ~PDFTakeoffItemDialog() override;

    /// Returns the item edited by the user
    pdf::PDFTakeoffItem getItem() const;

    virtual void accept() override;

    /// Adds a row of a property to the table of the properties
    void addProperty(const pdf::PDFTakeoffProperty& property);

    QTableWidget* getPropertiesTable() const { return m_propertiesTable; }
    QCheckBox* getRunCheckBox() const { return m_runCheckBox; }

    QLineEdit* getSlopeEdit() const { return m_slopeEdit; }
    QLineEdit* getDepthEdit() const { return m_depthEdit; }
    QComboBox* getDepthUnitComboBox() const { return m_depthUnitComboBox; }
    QLineEdit* getWidthEdit() const { return m_widthEdit; }
    QComboBox* getWidthUnitComboBox() const { return m_widthUnitComboBox; }

private:
    void updateWidgets();
    void updateColorButton();
    pdf::PDFTakeoffPropertyList getProperties() const;

    /// Returns the row of the property in the table (case and spaces ignored), or -1
    int findPropertyRow(const QString& propertyName) const;

    /// Writes the value of a quick field (slope, depth, width) into its row of the table
    void writeQuickField(const QString& propertyName, QLineEdit* valueEdit, QComboBox* unitComboBox);

    /// Reads the quick fields from the rows of the table
    void readQuickFields();

    /// Updates the label describing the slope and the volume of the item
    void updateSlopeVolumeLabel();

    pdf::PDFTakeoffItem m_item;
    QLineEdit* m_nameEdit;
    QComboBox* m_folderComboBox;
    QComboBox* m_kindComboBox;
    QPushButton* m_colorButton;
    QDoubleSpinBox* m_lineWidthSpinBox;
    QComboBox* m_shapeComboBox;
    QDoubleSpinBox* m_markerSizeSpinBox;
    QComboBox* m_assemblyComboBox;
    QCheckBox* m_runCheckBox;
    QLineEdit* m_descriptionEdit;
    QLineEdit* m_slopeEdit;
    QLineEdit* m_depthEdit;
    QComboBox* m_depthUnitComboBox;
    QLineEdit* m_widthEdit;
    QComboBox* m_widthUnitComboBox;
    QLabel* m_slopeVolumeLabel;
    QTableWidget* m_propertiesTable;
    QColor m_color;
    bool m_updatingQuickFields = false;
};

/// Editor of a value of a property with a pick list: the cell of the table has the
/// values of the pick list in the role \ref ChoicesRole, the editor is a combo box
/// with an empty value (the value of the item) and the values of the pick list.
/// Cells without a pick list are edited as text.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTakeoffPickListDelegate : public QStyledItemDelegate
{
    Q_OBJECT

private:
    using BaseClass = QStyledItemDelegate;

public:
    /// Role of the values of the pick list (QStringList)
    static constexpr int ChoicesRole = Qt::UserRole + 10;

    explicit PDFTakeoffPickListDelegate(QObject* parent);

    virtual QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    virtual void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    virtual void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
};

/// Dialog of the own values of the properties of the selected markups (inputs):
/// a trench deeper than the depth of its item, a pole base of another diameter.
/// An empty own value means the value of the item.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTakeoffInputsDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    /// Creates the dialog
    /// \param itemName Name of the takeoff item
    /// \param properties Properties of the item
    /// \param inputs Own values of the markups (of the properties, whose own
    ///        values are the same in all markups)
    /// \param differentNames Properties, whose own values differ between the markups
    /// \param markupCount Number of the edited markups
    /// \param parent Parent widget
    explicit PDFTakeoffInputsDialog(const QString& itemName,
                                    const pdf::PDFTakeoffPropertyList& properties,
                                    const pdf::PDFTakeoffPropertyList& inputs,
                                    const QStringList& differentNames,
                                    int markupCount,
                                    QWidget* parent);
    virtual ~PDFTakeoffInputsDialog() override;

    /// Returns the changed own values (an empty value removes the own value)
    pdf::PDFTakeoffPropertyList getChangedInputs() const;

    QTableWidget* getTable() const { return m_table; }

    /// Replaces the text above the table (the dialog edits the job values of a plan set)
    void setDescription(const QString& text);

    virtual void accept() override;

private:
    pdf::PDFTakeoffPropertyList m_properties;
    QLabel* m_label = nullptr;
    QStringList m_originalValues;
    QTableWidget* m_table;
};

/// Dialog choosing a takeoff item of the library (Change Takeoff Item)
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTakeoffItemPickDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFTakeoffItemPickDialog(const pdf::PDFTakeoffItemLibrary& library, const QString& selectedItemId, QWidget* parent);
    virtual ~PDFTakeoffItemPickDialog() override;

    /// Returns the id of the chosen item
    QString getItemId() const;

    /// Selects the item (the search text is cleared, if the item is hidden by it)
    void setItemId(const QString& itemId);

private:
    void updateTree();

    pdf::PDFTakeoffItemLibrary m_library;
    QLineEdit* m_searchEdit;
    QTreeWidget* m_treeWidget;
    QPushButton* m_okButton;
};

/// Panel of the takeoff items (ribbon Measure > Takeoff > Takeoff Items): the library
/// of the items in folders, picking of the item, which is drawn next (count items
/// place markers by each click, length and area items start the measuring tools
/// and the new measurements get the item), Change Takeoff Item of the selected
/// markups, items created from the takeoff of the document.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFTakeoffItemsWidget : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    /// Creates the panel
    /// \param programController Program controller
    /// \param parent Parent widget
    /// \param libraryFileName File of the takeoff items (empty means the default file of the user)
    /// \param estimateLibraryFileName File of the price library (empty means the default file of the user)
    explicit PDFTakeoffItemsWidget(PDFProgramController* programController,
                                   QWidget* parent,
                                   QString libraryFileName = QString(),
                                   QString estimateLibraryFileName = QString());
    virtual ~PDFTakeoffItemsWidget() override;

    /// Wide enough for the names of the items in the folders
    virtual QSize sizeHint() const override;

    void setDocument(const pdf::PDFModifiedDocument& document);

    /// Sets the actions of the measuring tools of length and area items (Dimensions plugin).
    /// The first action of each kind starts, when an item of the kind is drawn, the other
    /// actions are further ways to draw the item (rectangle, cutouts, dynamic fill, arc...),
    /// the item stays active, when the user switches between them.
    void setMeasureActions(std::vector<QAction*> lengthActions, std::vector<QAction*> areaActions);

    /// Returns the actions, which draw the items of the kind (the first one is the default)
    const std::vector<QAction*>& getMeasureActions(pdf::PDFTakeoffItemKind kind) const;

    /// Returns the library of the items
    const pdf::PDFTakeoffItemLibrary& getLibrary() const { return m_library; }

    /// Replaces the library and saves it
    void setLibrary(pdf::PDFTakeoffItemLibrary library);

    /// Returns the active item (being drawn), or nullptr
    const pdf::PDFTakeoffItem* getActiveItem() const;

    /// Starts the drawing of the item: a count item places a marker by each click,
    /// a length or an area item starts the measuring tool, whose measurements get
    /// the item. Returns false, if the item can't be drawn.
    bool activateItem(const QString& itemId);

    /// Stops the drawing of the active item
    void deactivate();

    /// Returns the tool placing the markers of the count items
    pdf::PDFPlaceMarkupTool* getCountTool() const { return m_countTool; }

    /// Filter of the modifications of the document: new markups drawn while
    /// an item is active get the item
    pdf::PDFModifiedDocument filterModifiedDocument(const pdf::PDFDocument* oldDocument, pdf::PDFModifiedDocument document) const;

    /// Assigns the item of the library to the annotations of the document (one
    /// step of the undo). Returns the count of the annotations, which got the item.
    int assignItem(const std::vector<pdf::PDFObjectReference>& annotations, const QString& itemId);

    /// Sets the own values of the properties of the markups (see PDFTakeoffItems::setInputs,
    /// one step of the undo). Returns the count of the changed markups.
    int setInputs(const std::vector<pdf::PDFObjectReference>& annotations, const pdf::PDFTakeoffPropertyList& inputs);

    /// Edits the own values of the properties of the markups in a dialog. Returns
    /// false, if the markups have no item with properties or the dialog was cancelled.
    bool editInputs(const std::vector<pdf::PDFObjectReference>& annotations);

    /// Removes the takeoff item from the annotations
    int clearItem(const std::vector<pdf::PDFObjectReference>& annotations);

    /// Asks for an item and assigns it to the selected markups
    void changeItemOfSelection();

    /// Creates items of the takeoff of the document (fixture types, measured
    /// lengths and areas without an item, items used by the document but missing in
    /// the library) and assigns them to the markups.
    /// \param ask A confirmation is asked
    /// \returns Count of the new items of the library
    int importFromDocument(bool ask);

    /// Opens the editor of a new item in the folder. Returns the id of the new item, or an empty string.
    QString newItem(const QString& folder);

    /// Opens the editor of the item; the markups of the item follow the changes. Returns true, if the item was changed.
    bool editItem(const QString& itemId);

    /// Changes the item in the library and in its markups of the document (no dialog)
    void updateItem(const pdf::PDFTakeoffItem& item);

    /// Removes the item from the library (the markups keep it)
    void removeItem(const QString& itemId);

    /// Selects the markups of the item in the document. Returns their count.
    int selectItemMarkups(const QString& itemId);

    /// Adds the commands for the annotations into the context menu
    void fillContextMenu(QMenu* menu, const std::vector<pdf::PDFObjectReference>& annotations);

    /// Action, which changes the takeoff item of the selected markups
    QAction* getAssignAction() const { return m_assignAction; }

    /// Id of the item of the current row of the tree (empty for a folder)
    QString getCurrentItemId() const;

    /// Makes the row of the item current
    void setCurrentItemId(const QString& itemId);

    /// Returns the directory of the takeoff templates of the user (next to the file of the takeoff items)
    QString getTemplateDirectory() const;

    /// Loads the template into the takeoff items and into the price library of the
    /// user and saves both (see PDFTakeoffTemplateManager::apply)
    /// \param takeoffTemplate Template
    /// \param update Things already in the libraries get the values of the template
    pdf::PDFTakeoffTemplateApplyResult loadTemplate(const pdf::PDFTakeoffTemplate& takeoffTemplate, bool update);

    /// Shows the starter libraries and the job templates; the chosen template is loaded
    void showTemplates();

    /// Saves the libraries of the user as a job template (the dialog of the name and the folders is shown)
    bool saveAsTemplate();

    /// Imports the items of a file into the library of the user: a file of the
    /// takeoff items (*.json) or a spreadsheet (*.xlsx, *.csv) with a row for each
    /// item (see PDFTakeoffItemLibrary::fromTable). Items imported again from the
    /// same table are updated, not added twice.
    /// \param fileName File
    /// \param message Result (count of the items) or the error
    /// \returns true, if the items were imported
    bool importLibraryFile(const QString& fileName, QString* message);

    /// Exports the library of the user into a file of the takeoff items (*.json),
    /// an Excel workbook (*.xlsx) or a CSV file (*.csv) by the suffix of the file
    bool exportLibraryFile(const QString& fileName, QString* errorMessage) const;

    /// Returns the tree of the items (used by the tests)
    QTreeWidget* getTreeWidget() const { return m_treeWidget; }

    /// Returns the widget shown instead of the tree, when the library is empty (used by the tests)
    QWidget* getEmptyLibraryWidget() const { return m_emptyLibraryWidget; }

    /// Returns the buttons of the ways to draw the active item (used by the tests)
    QWidget* getDrawModesWidget() const { return m_drawModesWidget; }

    /// Column of the kinds of the tree (hidden in the panel, the icon shows the kind)
    static constexpr int KindColumn = 1;

    /// Column of the quantities of the tree (count, length or area of the markups of the item)
    static constexpr int QuantityColumn = 2;

    /// Quantities of the takeoff items in the document: sums over the markups
    /// of each item, multiplied by their typical multipliers (as in the takeoff summary)
    struct ItemQuantity
    {
        int count = 0;                      ///< Count of the markups multiplied by their typical multipliers
        int markupCount = 0;                ///< Count of the drawn markups
        bool hasMultiplier = false;         ///< A markup has a typical multiplier other than 1
        std::set<pdf::PDFInteger> pages;    ///< Pages (sheets) of the markups
        std::map<QString, pdf::PDFReal> lengths;   ///< Total lengths by their units
        std::map<QString, pdf::PDFReal> areas;     ///< Total areas by their units
    };

    /// Collects the quantities of the items from the markups of the document and
    /// shows them in the tree (done automatically after each change of the markups)
    void updateQuantities();

    /// Returns the text of the quantity of the item ("14", "727 ft", "1,250 sq ft"),
    /// empty when the document has no markup of the item
    QString getQuantityText(const QString& itemId) const;

protected:
    virtual void showEvent(QShowEvent* event) override;

signals:
    void libraryChanged();
    void activeItemChanged();
    void statusMessageRequested(QString message, int time);

private:
    void reloadLibrary();
    void reloadFromFiles();
    pdf::PDFTakeoffItemLibrary loadCurrentLibrary();
    void updateDocumentItems();
    void saveLibrary();
    void updateTree();
    void updateActions();
    void updateActiveLabel();
    void updateDrawModes();
    bool isAnyMeasureActionChecked(pdf::PDFTakeoffItemKind kind) const;
    void applyQuantities();
    const pdf::PDFTakeoffItem* findItem(const QString& itemId) const;
    void onTreeContextMenu(const QPoint& pos);
    void onItemDoubleClicked(QTreeWidgetItem* item, int column);
    void onMeasureActionToggled(bool checked);
    void onCountToolActionToggled(bool checked);
    void createFolder(const QString& parentFolder);
    void renameFolder(const QString& folder);
    void removeFolder(const QString& folder);
    void importLibrary();
    void exportLibrary();
    void loadExample();
    QString getCurrentFolder() const;
    pdf::PDFEstimateLibrary loadEstimateLibrary() const;
    void modifyDocument(const std::function<void(pdf::PDFDocumentBuilder*)>& modification);
    std::vector<pdf::PDFObjectReference> getSelectedAnnotations() const;
    bool isItemUsed(const QString& itemId) const;

    PDFProgramController* m_programController;
    QString m_libraryFileName;
    QString m_estimateLibraryFileName;
    pdf::PDFTakeoffItemLibrary m_library;
    bool m_isLibraryFileValid = true;  ///< False, when the file of the library exists and can't be read
    pdf::PDFTakeoffItemList m_documentItems;   ///< Items used by the document, which the library does not have
    const pdf::PDFDocument* m_document = nullptr;
    std::map<QString, ItemQuantity> m_quantities;   ///< Quantities of the items in the document by the item id
    bool m_quantitiesPending = false;               ///< Quantities must be collected again (the panel was hidden)
    QTimer* m_quantityTimer = nullptr;              ///< Collects the quantities once after a series of changes

    QLineEdit* m_searchEdit;
    QTreeWidget* m_treeWidget;
    QLabel* m_activeLabel;
    QToolButton* m_stopButton;
    QToolButton* m_drawButton;
    QToolButton* m_newButton;
    QToolButton* m_editButton;
    QToolButton* m_removeButton;
    QToolButton* m_moreButton;
    QAction* m_assignAction;
    QAction* m_countToolAction;
    std::vector<QAction*> m_lengthActions;
    std::vector<QAction*> m_areaActions;
    QWidget* m_drawModesWidget;
    QWidget* m_emptyLibraryWidget;
    pdf::PDFPlaceMarkupTool* m_countTool = nullptr;

    QString m_activeItemId;
    bool m_activating = false;
};

}   // namespace pdfviewer

#endif // PDFTAKEOFFITEMSWIDGET_H
