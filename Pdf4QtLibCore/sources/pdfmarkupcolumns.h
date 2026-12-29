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


#ifndef PDFMARKUPCOLUMNS_H
#define PDFMARKUPCOLUMNS_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfmarkupslist.h"
#include "pdfexpression.h"

#include <QJsonObject>
#include <QStringList>

#include <map>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFObjectStorage;

/// Type of a custom column of the markups list
enum class PDFMarkupColumnType
{
    Text,       ///< Free text (circuit, note)
    Number,     ///< Number typed by the user (trench depth, conductors)
    Choice,     ///< One of the values of the column (wire size #10 / #8 / #6)
    Date,       ///< Date (yyyy-MM-dd)
    Check,      ///< Yes / no
    Formula,    ///< Computed from the measured values and the other columns
    LastType
};

/// Total of a custom column in the takeoff summary
enum class PDFMarkupColumnTotal
{
    None,
    Sum,
    Average,
    LastTotal
};

/// Custom column of the markups list. The definitions are stored in the document
/// (catalog entry PDF4QT_MarkupColumns), the values of the input columns in each
/// markup (annotation entry PDF4QT_ColumnData, keyed by the id of the column, so
/// a renamed column keeps its values). Formula columns are evaluated for each
/// markup from the measured values (Length, Area, Count, ...) and the other columns.
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupColumn
{
    QString id;                 ///< Stable key of the column ("C1", "C2", ...)
    QString name;               ///< Title of the column, the name used in the formulas
    PDFMarkupColumnType type = PDFMarkupColumnType::Text;
    QString formula;            ///< Formula of a formula column (see PDFExpression)
    QStringList choices;        ///< Values of a choice column
    QString unit;               ///< Unit shown after the numbers (cu yd, hr, in)
    int decimals = 2;           ///< Decimals of the numbers
    PDFMarkupColumnTotal total = PDFMarkupColumnTotal::None;
    QString defaultValue;       ///< Value used, when the markup has none (trench depth 24)

    /// Kinds of the markups, which use the column (Count, Length, Area, ...);
    /// empty means all markups
    std::vector<PDFMarkupKind> kinds;

    /// Labels of the markups (fixture types, subjects), which use the column,
    /// case insensitive; empty means all labels
    QStringList labels;

    /// Index of the Bluebeam custom column (value of BSIColumnData of the markups),
    /// whose values the column shows, when the markup has no own value; -1 if none.
    /// It is not stored, it is found by the name, when the columns are read.
    int bluebeamIndex = -1;

    bool operator==(const PDFMarkupColumn&) const = default;

    /// Returns true, if the values are numbers (number, check and formula columns)
    bool isNumeric() const;

    /// Returns true, if the user types the values (all columns except formulas)
    bool isInput() const { return type != PDFMarkupColumnType::Formula; }

    /// Returns true, if the column is used for the markup (see kinds and labels)
    bool appliesTo(const PDFMarkupsListItem& item) const;

    QJsonObject toJson() const;
    static PDFMarkupColumn fromJson(const QJsonObject& object);
};

using PDFMarkupColumns = std::vector<PDFMarkupColumn>;

/// Storage and evaluation of the custom columns of the markups list
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupColumnSet
{
public:
    PDFMarkupColumnSet() = delete;

    /// Key of the definitions of the columns in the catalog
    static constexpr const char* COLUMNS_KEY = "PDF4QT_MarkupColumns";

    /// Key of the dictionary of the values in the annotation dictionary
    static constexpr const char* VALUES_KEY = "PDF4QT_ColumnData";

    /// Values of the input columns of a markup (id of the column -> stored value)
    using Values = std::map<QString, QString>;

    /// Ready-made columns
    enum class Preset
    {
        TrenchVolume,       ///< Trench width and depth (in) on lengths, volume in cu yd
        AreaVolume,         ///< Depth (in) on areas, volume in cu yd (slab, excavation)
        LaborHours,         ///< Labor hours per markup, hours = count x hours per unit
        WireLength,         ///< Conductors and waste % on lengths, total wire in ft
        LastPreset
    };

    /// Returns the columns of the document, including the custom columns of
    /// Bluebeam (see PDFBluebeam::addMarkupColumns)
    static PDFMarkupColumns getColumns(const PDFDocument* document);

    /// Stores the columns into the document (an empty list removes the entry).
    /// Values of the removed columns are kept in the markups.
    static void setColumns(PDFDocumentBuilder* builder, const PDFMarkupColumns& columns);

    /// Returns the stored values of the markup
    static Values getValues(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Sets the value of a column of the markup (an empty value removes it)
    static void setValue(PDFDocumentBuilder* builder, PDFObjectReference annotation, const QString& columnId, const QString& value);

    /// Evaluates the columns of the markup: fills in item.columns and item.columnValues
    /// \param columns Columns of the document
    /// \param item Markup (measured values must be filled in)
    /// \param values Stored values of the markup
    static void evaluate(const PDFMarkupColumnsPtr& columns, PDFMarkupsListItem& item, const Values& values);

    /// Returns the value of a name of a formula, which is not a column: Length,
    /// Perimeter, Area, Angle, Count (1 for each markup), LengthFt, LengthM,
    /// AreaSqFt, AreaSqM, PerimeterFt (converted from the unit of the measurement),
    /// Page, and the texts Type, Subject, Kind, Sheet, Space, Layer, Author,
    /// Status, Comment. \p found is false for an unknown name.
    static PDFExpression::Value getBuiltInValue(const PDFMarkupsListItem& item, const QString& name, bool& found);

    /// Returns the names usable in the formulas besides the columns
    static QStringList getBuiltInNames();

    /// Returns the translated description of a built-in name
    static QString getBuiltInDescription(const QString& name);

    /// Checks the columns: names (empty, duplicate, built-in names, brackets),
    /// formulas (syntax, unknown names, circular references) and choices.
    /// Returns an error message, or an empty string.
    static QString validate(const PDFMarkupColumns& columns);

    /// Returns a new unique id of a column
    static QString createId(const PDFMarkupColumns& columns);

    /// Formats a number of the column (decimals, trailing zeros removed, unit)
    static QString formatNumber(const PDFMarkupColumn& column, PDFReal value, bool withUnit);

    /// Normalizes a typed value of an input column (numbers with a dot, dates
    /// yyyy-MM-dd, checks Yes / empty). Returns false, if the value is not valid
    /// for the column (a text in a number column, a value not in the choices).
    static bool normalizeValue(const PDFMarkupColumn& column, const QString& value, QString& normalized);

    /// Returns the translated name of the type / total
    static QString getTypeName(PDFMarkupColumnType type);
    static QString getTotalName(PDFMarkupColumnTotal total);

    /// Returns the translated name and description of the preset
    static QString getPresetName(Preset preset);
    static QString getPresetDescription(Preset preset);

    /// Adds the columns of the preset. Input columns, which already exist (by the
    /// name), are reused; a formula column, which already exists, is not added again.
    static void addPreset(PDFMarkupColumns& columns, Preset preset);

    /// JSON of a set of columns (import / export, default columns of the user)
    static QByteArray toJson(const PDFMarkupColumns& columns);
    static PDFMarkupColumns fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Merges the imported columns into the columns: columns with the same name
    /// are replaced (keeping their id, so the values stay), the others are added
    /// with new ids
    static void merge(PDFMarkupColumns& columns, const PDFMarkupColumns& importedColumns);

    /// Adds the columns of a document, whose pages are going to be copied into the target
    /// document. The columns of the target document win: a column of the same name is not
    /// added, the values of the copied markups go to the column of the target document. The
    /// ids of the columns are unique only in a document, a column with an id used by another
    /// column of the target document gets a new id, also in the values of the markups.
    /// Columns of Bluebeam are not merged.
    /// \param target Target document
    /// \param source Copied document, the values of its markups are changed
    static void mergeDocumentColumns(PDFDocumentBuilder* target, PDFDocumentBuilder* source);

    /// Returns the path of the file with the default columns of the user (next to the tool chest)
    static QString getDefaultFileName();
};

}   // namespace pdf

#endif // PDFMARKUPCOLUMNS_H
