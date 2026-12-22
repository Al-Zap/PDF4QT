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

#ifndef PDFTAKEOFFITEMS_H
#define PDFTAKEOFFITEMS_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfmarkupslist.h"
#include "pdfexpression.h"

#include <QColor>
#include <QJsonObject>
#include <QStringList>

#include <map>
#include <set>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;
struct PDFEstimateLibrary;

/// What a takeoff item measures
enum class PDFTakeoffItemKind
{
    Count,      ///< Counted markers (fixtures, poles, boxes, ...)
    Length,     ///< Measured lengths (trench, conduit, wire, curb, ...)
    Area,       ///< Measured areas (paving, restoration, sod, ...)
    LastKind
};

/// Shape of the markers of a count item (the same shapes as the fixture count has)
enum class PDFTakeoffMarkerShape
{
    Circle,
    Square,
    Diamond,
    Triangle,
    LastShape
};

/// Takeoff item: a named thing, which is taken off the drawings, picked before
/// the drawing starts (for example "Site Lighting / Poles / SL1" or "Trench 24 in").
/// Every markup drawn for the item gets its name, its style and the link to its
/// assembly of the price library.
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffItem
{
    QString id;
    QString name;
    QString folder;             ///< Folder path, parts separated by '/' ("Site Lighting/Poles"), empty for the root
    QString description;
    PDFTakeoffItemKind kind = PDFTakeoffItemKind::Count;
    QColor color = QColor(Qt::red);
    PDFReal lineWidth = 1.5;    ///< Width of the lines of the markups (pt)
    PDFTakeoffMarkerShape shape = PDFTakeoffMarkerShape::Circle;    ///< Shape of the markers of a count item
    PDFReal markerSize = 12.0;  ///< Size of the markers of a count item (pt)
    QString assemblyId;         ///< Assembly of the price library (PDFEstimateLibrary), which prices the item
    PDFTakeoffPropertyList properties;  ///< Inputs and formulas of the item (Depth, Width, Spoil, ...)
    bool run = false;           ///< Conduit / wire run (length item): a drop is counted at each fixture it touches, see PDFTakeoffRuns

    bool operator==(const PDFTakeoffItem&) const = default;

    /// Returns true, if the item is a conduit / wire run with drops
    bool isRun() const { return run && kind == PDFTakeoffItemKind::Length; }

    /// Returns the property with the name (case and spaces ignored), or nullptr
    const PDFTakeoffProperty* findProperty(const QString& propertyName) const;

    bool isValid() const { return !id.isEmpty() && !name.trimmed().isEmpty() && kind != PDFTakeoffItemKind::LastKind; }

    /// Returns the full path of the item ("Site Lighting/Poles/SL1")
    QString getPath() const;

    QJsonObject toJson() const;
    static PDFTakeoffItem fromJson(const QJsonObject& object);
};

using PDFTakeoffItemList = std::vector<PDFTakeoffItem>;

/// Formats of the cells of a spreadsheet for PDFTakeoffItemLibrary::fromTable and
/// what the table gives for each of its items: the values of the items of the
/// library are replaced only by the values the table has.
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffTableInfo
{
    /// Values of the row of an item
    struct ItemFields
    {
        bool kind = false;          ///< Kind or unit of the row is known (the item is a count item otherwise)
        bool color = false;         ///< Row has a color
        bool shape = false;         ///< Row has a shape of the markers
        bool markerSize = false;    ///< Row has a size of the markers
        bool lineWidth = false;     ///< Row has a line width
        bool run = false;           ///< Table has the column of the runs
        bool description = false;   ///< Table has the column of the descriptions (an empty cell clears the description)
        bool assembly = false;      ///< Table has the column of the assemblies and the cell is empty or names an assembly
        bool assemblyEmpty = false; ///< Cell of the assembly is empty (the assembly of a new item is found by its name)
        QStringList emptyProperties;    ///< Properties, whose columns are in the table and whose cells are empty
        QStringList defaultProperties;  ///< Properties of a run added with their default values (not in the table)
    };

    using Cell = std::pair<int, int>;   ///< Row and column of a cell (indices into the rows)

    std::set<Cell> percentCells;    ///< Input: numbers shown as a percent (0.08 shown as 8%)
    std::set<Cell> dateCells;       ///< Input: numbers shown as a date or a time (6/12 typed into Excel)
    std::vector<ItemFields> items;  ///< Output: values of the rows of the items of the returned library
    QStringList notes;              ///< Output: columns and values, which were not imported, and why
};

/// Library of the takeoff items of the user, kept next to the tool chest and to
/// the price library (takeoff-items.json). Items are organized in folders.
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffItemLibrary
{
    PDFTakeoffItemList items;
    QStringList folders;        ///< Folders created by the user (also empty ones); folders of the items are always present

    bool operator==(const PDFTakeoffItemLibrary&) const = default;

    bool isEmpty() const { return items.empty() && folders.isEmpty(); }

    /// Returns the item with the id, or nullptr
    const PDFTakeoffItem* findItem(const QString& id) const;

    /// Returns the first item with the name (case and spaces are ignored), or nullptr
    const PDFTakeoffItem* findItemByName(const QString& name) const;

    /// Returns all folders (of the user and of the items, including the parent
    /// folders) in the natural order
    QStringList getAllFolders() const;

    /// Returns the items of the folder (not of its subfolders), ordered naturally by the name
    std::vector<const PDFTakeoffItem*> getItemsOfFolder(const QString& folder) const;

    /// Adds the item or replaces the item with the same id
    void setItem(const PDFTakeoffItem& item);

    /// Removes the item with the id
    void removeItem(const QString& id);

    /// Renames the folder (its subfolders and its items move with it)
    void renameFolder(const QString& folder, const QString& newFolder);

    /// Removes the folder, its subfolders and all their items
    void removeFolder(const QString& folder);

    /// Adds the items, whose id is not in the library yet. Returns the count of the added items.
    int merge(const PDFTakeoffItemList& newItems);

    QByteArray toJson() const;
    static PDFTakeoffItemLibrary fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Creates the table of the items (header + one row for each item) for a
    /// spreadsheet: Folder, Name, Kind, Unit, Color, Assembly, Description and a
    /// column for each property of the items and each of its units ("Depth (in)",
    /// "Depth (ft)"), followed by its pick list ("Wire [pick list]"), when an item
    /// has one. The table can be edited in Excel and imported again by \ref fromTable.
    /// \param estimateLibrary Price library (names of the linked assemblies), can be nullptr
    std::vector<QStringList> toTable(const PDFEstimateLibrary* estimateLibrary) const;

    /// Reads the items from a table of a spreadsheet (Excel or CSV, the first
    /// rows are searched for the header). Columns are found by their captions:
    /// Name (Item, Takeoff Item, Description when there is no name), Folder
    /// (Category, Group, Path), Kind (Type: count / each, length / linear / LF,
    /// area / SF), Unit (EA, LF, SF decide the kind, when there is no kind),
    /// Color (#rrggbb or a color name), Assembly (name of an assembly of the price
    /// library), Description, Shape and Size of the markers. Every other column is
    /// a property of the items ("Depth (in)" = property Depth in inches, values
    /// starting with = are formulas, "Wire [pick list]" = values of the pick list
    /// of the property Wire separated by semicolons), Run (yes for a conduit / wire
    /// run) and Line Width. Columns named as the built-in quantities of the formulas
    /// (Qty, Length, ...) and values, which are no valid formulas or slopes, are
    /// not imported and noted in \p info. Items get ids derived from their folder and
    /// name, so a table imported again replaces nothing and adds no copies.
    /// \param rows Rows of the table
    /// \param estimateLibrary Price library (assemblies are linked by the name), can be nullptr
    /// \param errorMessage Error, if the table has no column of the names
    /// \param skippedRows Count of the rows without a name or repeating an item
    /// \param info Formats of the cells (input), values of the rows and notes (output), can be nullptr
    static PDFTakeoffItemLibrary fromTable(const std::vector<QStringList>& rows,
                                           const PDFEstimateLibrary* estimateLibrary,
                                           QString* errorMessage = nullptr,
                                           int* skippedRows = nullptr,
                                           PDFTakeoffTableInfo* info = nullptr);

    /// Updates the item of the library by the item of a table read by \ref fromTable.
    /// Only the values the row has are changed: a table without the columns of the
    /// kind, of the markers or of the assembly keeps them, a property keeps its unit,
    /// when its column has none. An empty cell of a property clears its value, an
    /// empty cell of the description or of the assembly clears them. The kind of an
    /// item with markups is not changed. An item, whose properties would not be valid,
    /// is not changed at all.
    /// \param item Item of the library
    /// \param tableItem Item of the table
    /// \param fields Values of the row of the table item
    /// \param isUsed Item has markups in the document
    /// \param notes Notes of what was not changed are added, can be nullptr
    /// \returns True, if the item was changed
    static bool updateItemFromTable(PDFTakeoffItem& item,
                                    const PDFTakeoffItem& tableItem,
                                    const PDFTakeoffTableInfo::ItemFields& fields,
                                    bool isUsed,
                                    QStringList* notes = nullptr);

    /// Returns the id of an item imported from a table (derived from its folder and name)
    static QString getTableItemId(const QString& folder, const QString& name);

    /// Returns the path of the file of the takeoff items of the user
    static QString getDefaultFileName();

    /// Loads the library (empty file name means the default file). A missing file is an empty
    /// library, ok is false only for a file, which exists and can't be read or parsed.
    static PDFTakeoffItemLibrary load(const QString& fileName = QString(), bool* ok = nullptr);

    /// Saves the library (empty file name means the default file)
    static bool save(const PDFTakeoffItemLibrary& library, const QString& fileName = QString());

    /// Creates the example library of a site lighting contractor (poles, wall packs,
    /// pull boxes, trench, restoration). Items are linked to the assemblies of the
    /// price library of the same name.
    static PDFTakeoffItemLibrary createExample(const PDFEstimateLibrary* estimateLibrary);

    /// Normalizes the folder path: parts are trimmed, empty parts and the
    /// separators at the ends are removed ("/Site Lighting / Poles/" -> "Site Lighting/Poles")
    static QString normalizeFolder(const QString& folder);
};

/// Takeoff item of a markup, as it is stored in the markup (the item can be
/// missing in the library of the user, for example, when the document comes
/// from another computer)
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffItemAssignment
{
    QString id;
    QString name;
    QString folder;
    QString assemblyId;
    PDFTakeoffItemKind kind = PDFTakeoffItemKind::LastKind;
    PDFTakeoffPropertyList properties;  ///< Properties of the item
    PDFTakeoffPropertyList inputs;      ///< Own values of the properties of the markup (name and value)
    bool run = false;                   ///< Item is a conduit / wire run with drops

    bool isValid() const { return !id.isEmpty() && !name.isEmpty(); }
};

/// Evaluates the formulas of the takeoff: properties of the takeoff items and
/// quantity formulas of the assembly components (see PDFAssemblyComponent::formula).
/// A formula can use (names are case insensitive, names with spaces in brackets):
///  - the measured quantities of the markup: Length, Area, Perimeter, Count (1 for
///    a markup), LengthFt, AreaSqFt, PerimeterFt, LengthM, AreaSqM, ... (see
///    PDFMarkupColumnSet::getBuiltInValue), Sheet, Space, Type, ...,
///  - Qty (or Quantity) - quantity of the assembly in its unit (formulas of the
///    assembly components only),
///  - properties of the takeoff item (own value of the markup wins over the
///    value of the item, a property can be a formula itself),
///  - custom columns of the markups list.
/// A context of a takeoff summary row (without the markups) uses the totals of
/// the row (Count is the count of the markups).
class PDF4QTLIBCORESHARED_EXPORT PDFTakeoffFormulaContext
{
public:
    using Value = PDFExpression::Value;

    /// Creates the context of a markup
    explicit PDFTakeoffFormulaContext(const PDFMarkupsListItem& markup);

    /// Creates the context of a takeoff summary row (quantities are the totals of the row)
    explicit PDFTakeoffFormulaContext(const PDFMarkupsSummaryItem& row);

    /// Sets the quantity of the assembly (variable Qty), NaN = blank
    void setQuantity(PDFReal quantity);

    /// Returns the value of the variable (error, if the name is not known)
    Value getVariable(const QString& name) const;

    /// Evaluates the formula (without the leading '=')
    Value evaluate(const QString& formula) const;

    /// Returns the value of the property (evaluated formula, or the plain value)
    Value getPropertyValue(const QString& propertyName, bool& found) const;

    /// Returns the effective properties (own values of the markup applied)
    const PDFTakeoffPropertyList& getProperties() const { return m_properties; }

    /// Returns the properties with the own values of the markup applied
    static PDFTakeoffPropertyList getEffectiveProperties(const PDFTakeoffPropertyList& properties, const PDFTakeoffPropertyList& inputs);

    /// Converts a plain (not formula) text value: blank, number or text
    static Value getPlainValue(const QString& value);

private:
    Value getQuantityValue(const QString& key, bool& found) const;
    Value getColumnValue(const QString& name, bool& found) const;
    const PDFExpression& getExpression(const QString& formula) const;

    const PDFMarkupsListItem* m_markup = nullptr;
    const PDFMarkupsSummaryItem* m_row = nullptr;
    PDFTakeoffPropertyList m_properties;
    PDFReal m_quantity = qQNaN();
    mutable std::map<QString, Value> m_propertyCache;
    mutable std::set<QString> m_evaluatingProperties;
    mutable std::map<QString, PDFExpression> m_expressions;
};

/// Takeoff items in the documents. The markup of an item has the entry
/// PDF4QT_TakeoffItem in its dictionary with the id, the name, the folder, the
/// kind and the assembly of the item; its subject is the name of the item, so
/// the markups list, the legends, the estimate and other PDF applications show it.
/// Markers of count items are also fixture count markers (PDF4QT_FixtureType is
/// the name of the item), so the count panel counts them too.
class PDF4QTLIBCORESHARED_EXPORT PDFTakeoffItems
{
public:
    PDFTakeoffItems() = delete;

    /// Key of the annotation dictionary with the takeoff item
    static constexpr const char* TAKEOFF_ITEM_KEY = "PDF4QT_TakeoffItem";

    /// Returns the takeoff item of the annotation (invalid, if it has none)
    static PDFTakeoffItemAssignment getAssignment(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary);

    /// Returns the takeoff item of the annotation (invalid, if it has none)
    static PDFTakeoffItemAssignment getAssignment(const PDFDocument* document, PDFObjectReference annotation);

    /// Returns true, if a markup of the kind can belong to an item of the kind:
    /// count items - count markers, stamps, notes, circles and squares; length
    /// items - measured lengths, lines, arrows and polylines; area items - measured
    /// areas, polygons, rectangles and clouds
    static bool isCompatible(PDFTakeoffItemKind itemKind, PDFMarkupKind markupKind);

    /// Assigns the item to the annotations: the item entry, the subject, the color
    /// and the line width are written, the appearance streams are updated. Count
    /// markers of the fixture count get the item as their fixture type. Annotations
    /// of other kinds than the kind of the item (see isCompatible) are skipped.
    /// \param builder Builder of the document
    /// \param document Document (the same as the builder was created from)
    /// \param annotations Annotations
    /// \param item Takeoff item
    /// \param restyle The color and the line width of the item are written
    /// \returns Annotations, to which the item was assigned
    static std::vector<PDFObjectReference> assignItem(PDFDocumentBuilder* builder,
                                                      const PDFDocument* document,
                                                      const std::vector<PDFObjectReference>& annotations,
                                                      const PDFTakeoffItem& item,
                                                      bool restyle = true);

    /// Removes the takeoff item from the annotations (the subject and the style stay).
    /// Returns the count of the changed annotations.
    static int clearItem(PDFDocumentBuilder* builder, const PDFDocument* document, const std::vector<PDFObjectReference>& annotations);

    /// Sets the own values of the properties of the markups (inputs). A property
    /// with an empty value removes the own value of the markup, so the value of
    /// the item is used again. Markups without a takeoff item are skipped.
    /// \returns Count of the changed markups
    static int setInputs(PDFDocumentBuilder* builder,
                         const PDFDocument* document,
                         const std::vector<PDFObjectReference>& annotations,
                         const PDFTakeoffPropertyList& inputs);

    /// Sets the own values of the properties of the markups of a storage, for
    /// example of markups just created in the builder (\p builder->getStorage())
    static int setInputs(PDFDocumentBuilder* builder,
                         const PDFObjectStorage* storage,
                         const std::vector<PDFObjectReference>& annotations,
                         const PDFTakeoffPropertyList& inputs);

    /// Returns the error of the property list (empty name, duplicate name, invalid
    /// formula), or an empty string, if the properties are valid
    static QString validateProperties(const PDFTakeoffPropertyList& properties);

    /// Returns the annotations of all pages, which belong to the item with the id
    static std::vector<PDFObjectReference> getItemAnnotations(const PDFDocument* document, const QString& itemId);

    /// Writes the item (changed name, folder, color, assembly, ...) into all its
    /// markups of the document. Returns the count of the updated markups.
    static int updateItemMarkups(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFTakeoffItem& item);

    /// Creates the marker of a count item on the page
    /// \param builder Builder of the document
    /// \param page Page
    /// \param center Center of the marker in the page coordinates
    /// \param item Count item
    /// \param pageRotation Rotation of the page in degrees (the triangle points up on the screen)
    /// \param author Author of the marker
    static PDFObjectReference createCountMarker(PDFDocumentBuilder* builder,
                                                PDFObjectReference page,
                                                QPointF center,
                                                const PDFTakeoffItem& item,
                                                int pageRotation,
                                                const QString& author);

    /// Returns the annotations of the new document, which the old document does
    /// not have (on any page)
    static std::vector<PDFObjectReference> findNewAnnotations(const PDFDocument* oldDocument, const PDFDocument* newDocument);

    /// Assigns the item to the new markups (markups of the new document, which
    /// the old one does not have, have no takeoff item and are compatible with
    /// the item). Used for the markups drawn while the item is active.
    /// \returns Annotations, to which the item was assigned
    static std::vector<PDFObjectReference> assignToNewMarkups(PDFDocumentBuilder* builder,
                                                              const PDFDocument* oldDocument,
                                                              const PDFDocument* newDocument,
                                                              const PDFTakeoffItem& item);

    /// Returns the takeoff items used by the markups of the document (each item
    /// once, with the color of its first markup)
    static PDFTakeoffItemList getDocumentItems(const PDFDocument* document);

    /// Creates takeoff items for the takeoff of the document, which has no items
    /// yet: each fixture type, measured length and measured area of the summary
    /// (whose label is not an item of the library) becomes an item in the folder.
    /// The color is taken from the first markup, the assembly of the same name
    /// is linked.
    /// \param markups Markups of the document
    /// \param library Library of the takeoff items (items of the same name are not created again)
    /// \param estimateLibrary Price library (can be nullptr)
    /// \param folder Folder of the new items
    static PDFTakeoffItemList createItemsFromMarkups(const PDFMarkupsListItems& markups,
                                                     const PDFTakeoffItemLibrary& library,
                                                     const PDFEstimateLibrary* estimateLibrary,
                                                     const QString& folder);

    /// Returns the markups of the document without a takeoff item, whose label is
    /// the name of the item and whose kind is compatible with it (used to assign
    /// the items created by createItemsFromMarkups)
    static std::vector<PDFObjectReference> findMarkupsOfLabel(const PDFMarkupsListItems& markups, const PDFTakeoffItem& item);

    /// Returns the kind of the takeoff of the markup kind (Count, Length, Area),
    /// or LastKind, if the markup is not a takeoff
    static PDFTakeoffItemKind getItemKind(PDFMarkupKind markupKind);

    /// Returns the translated name of the kind
    static QString getKindName(PDFTakeoffItemKind kind);

    /// Returns the persistent key of the kind ("count", "length", "area")
    static QString getKindKey(PDFTakeoffItemKind kind);

    /// Returns the kind of the persistent key (LastKind, if the key is unknown)
    static PDFTakeoffItemKind getKindFromKey(const QString& key);

    /// Returns the translated name of the shape
    static QString getShapeName(PDFTakeoffMarkerShape shape);

    /// Returns the persistent key of the shape (the key of the fixture count: Circle, Square, ...)
    static QString getShapeKey(PDFTakeoffMarkerShape shape);

    /// Returns the shape of the persistent key (circle, if the key is unknown)
    static PDFTakeoffMarkerShape getShapeFromKey(const QString& key);

    /// Returns the library as a JSON object for an outside program or an assistant:
    /// the items with their paths, kinds and assemblies
    static QJsonObject createLibraryDescription(const PDFTakeoffItemLibrary& library, const PDFEstimateLibrary* estimateLibrary);

    /// Returns the id of the assembly linked to a new item of the name and kind: the only
    /// assembly of the name, if its basis is the kind of the item. Otherwise an empty id,
    /// so the estimate keeps pricing the item by all assemblies of its name.
    static QString findAssemblyForItem(const PDFEstimateLibrary* estimateLibrary, const QString& name, PDFTakeoffItemKind kind);
};

/// Slope and volume of the takeoff (PlanSwift's linear slope, pitched areas and
/// volumes). A takeoff item (or a markup by its own input) can have the property
/// Slope: the measured plan length of a length markup is then the length along
/// the slope (trench down a grade, a ramp, a roof edge), the measured plan area
/// of an area markup is the area of the pitched surface (a roof, an embankment).
/// The plan length and area stay in PDFMarkupsListItem::planLength / planArea.
/// A slope is written as a percent (8%, a plain number is a percent too), an angle
/// (15°, 15 deg), a pitch rise/run (6/12) or a ratio as on civil drawings, whose
/// larger number is the horizontal run (3:1 is 3 ft horizontal to 1 ft vertical,
/// 1:12 is 1 ft vertical to 12 ft horizontal).
/// The property Depth (of an area item, or Depth and Width of a length item) gives
/// the derived formula property Volume in cubic yards (or cubic meters for metric
/// depths), unless the item has its own Volume or another formula in a volume unit.
class PDF4QTLIBCORESHARED_EXPORT PDFTakeoffSlope
{
public:
    PDFTakeoffSlope() = delete;

    /// Name of the slope property
    static constexpr const char* SLOPE_PROPERTY = "Slope";

    /// Name of the depth property
    static constexpr const char* DEPTH_PROPERTY = "Depth";

    /// Name of the width property
    static constexpr const char* WIDTH_PROPERTY = "Width";

    /// Name of the derived volume property
    static constexpr const char* VOLUME_PROPERTY = "Volume";

    /// Parses the slope. Returns true, if the text is a valid slope (an empty
    /// text is a valid flat slope with grade 0).
    /// \param text Slope (8%, 15°, 6/12, 3:1, 1:12)
    /// \param grade Rise per unit of the horizontal run (0.08 for 8 %)
    static bool parseSlope(const QString& text, PDFReal& grade);

    /// Returns the factor of the length along a slope of the grade to the horizontal length
    static PDFReal getSlopeFactor(PDFReal grade) { return std::sqrt(1.0 + grade * grade); }

    /// Returns the text of the grade as a percent and an angle ("8 % (4.6°)")
    static QString getGradeText(PDFReal grade);

    /// Applies the slopes of the takeoff items to the measured lengths and areas
    /// of the markups (from their plan lengths and areas, so it can be called again,
    /// for example after the properties of a job were applied)
    static void applySlopes(PDFMarkupsListItems& items);

    /// Returns the derived volume property of the properties of a markup or of a
    /// takeoff summary row, or an invalid property (empty name), if there is none
    /// \param properties Effective properties (own values of the markup applied)
    /// \param hasLength Markup measures a length
    /// \param hasArea Markup measures an area
    /// \param metric Measured units are metric (an empty depth unit is meters); a depth
    ///        or a width in a unit of the other system is converted (cm on a sheet in feet)
    static PDFTakeoffProperty getVolumeProperty(const PDFTakeoffPropertyList& properties, bool hasLength, bool hasArea, bool metric);

    /// Returns true, if the unit is a unit of a volume (CY, cu yd, m³, ...)
    static bool isVolumeUnit(const QString& unit);

    /// Returns true, if the unit of the measurement is metric (m, cm, sq m, ...)
    static bool isMetricUnit(const QString& unit);
};

}   // namespace pdf

#endif // PDFTAKEOFFITEMS_H
