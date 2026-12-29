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

#ifndef PDFMARKUPSLIST_H
#define PDFMARKUPSLIST_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfxlsxwriter.h"
#include "pdfmarkupattachments.h"

#include <QColor>
#include <QPolygonF>
#include <QRectF>
#include <QDateTime>
#include <QJsonObject>
#include <QStringList>

#include <array>
#include <cmath>
#include <memory>
#include <vector>

class QPdfWriter;
class QPainter;

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
class PDFAnnotation;
class PDFObjectStorage;

/// Review status of a markup. The status is stored in the document the same way
/// other PDF applications store it - as a hidden reply (text annotation with
/// the entries IRT, StateModel /Review and State), so the status is visible
/// in other applications and it is kept together with the comment thread.
/// The most recent state reply defines the status.
enum class PDFMarkupStatus
{
    Open,       ///< No status set (state None of the review model)
    Accepted,   ///< State Accepted
    Rejected,   ///< State Rejected
    Cancelled,  ///< State Cancelled
    Done,       ///< State Completed
    LastStatus
};

/// Kind of a markup in the list. It is more specific than the annotation type -
/// a polygon can be a cloud or an area measurement, a circle can be a counted
/// fixture etc.
enum class PDFMarkupKind
{
    Note,           ///< Sticky note (text annotation)
    TextBox,        ///< Free text
    Callout,        ///< Free text with a callout line
    Typewriter,     ///< Free text with the typewriter intent
    Line,
    Arrow,
    Rectangle,
    Ellipse,
    Polygon,
    Polyline,
    Cloud,          ///< Cloudy polygon or rectangle (revision cloud)
    Ink,            ///< Freehand drawing
    TextMarkup,     ///< Highlight, underline, strikeout, squiggly
    Stamp,
    Count,          ///< Marker of the fixture count
    Length,         ///< Measured length (dimension line, polyline)
    Area,           ///< Measured area (and perimeter) of a polygon
    Angle,          ///< Measured angle
    Other
};

struct PDFMarkupColumn;

/// Custom columns of the markups list (see PDFMarkupColumns), shared by the items
using PDFMarkupColumnsPtr = std::shared_ptr<const std::vector<PDFMarkupColumn>>;

/// Value of a custom column of a markup
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupColumnValue
{
    QString raw;                ///< Stored value (input columns), empty for formulas
    QString text;               ///< Displayed text (formatted number, Yes/No of a check, ...)
    PDFReal number = qQNaN();   ///< Numeric value, NaN if the value is not a number
    QString error;              ///< Error of the formula
    bool applies = true;        ///< False, if the column is not used for the markup (kinds / types of the column)

    bool hasNumber() const { return !std::isnan(number); }
};

/// Property of a takeoff item (see PDFTakeoffItems) - an input, which the estimate
/// uses (Depth = 3 ft, Width = 2 ft, Conductors = 3, Waste % = 10), or a formula
/// over the measured quantities and the other properties (a value starting with '=',
/// for example "= [Length] * [Width] * [Depth] / 27" cubic yards of spoil).
/// A markup can override the value of a property by its own input.
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffProperty
{
    QString name;
    QString value;              ///< Value, or a formula starting with '='
    QString unit;               ///< Unit shown with the value (ft, in, CY, ...)
    QStringList choices;        ///< Pick list - the only values allowed for the property (empty = any value)

    bool operator==(const PDFTakeoffProperty&) const = default;

    /// Returns true, if the value is a formula (starts with '=')
    bool isFormula() const;

    /// Returns true, if the property has a pick list (a fixed list of values)
    bool hasChoices() const { return !choices.isEmpty(); }

    /// Returns true, if the value can be used for the property: any value without
    /// a pick list, an empty value or a value of the pick list (case is ignored)
    bool isAllowedValue(const QString& value) const;

    /// Returns the value of the pick list written as the value (the case of the
    /// pick list), or the value itself, if it is not in the pick list
    QString getChoice(const QString& value) const;

    /// Returns the pick list as a text, values separated by "; "
    QString getChoicesText() const;

    /// Parses the pick list from a text, values are separated by semicolons or new
    /// lines; empty values and repeated values (case ignored) are removed
    static QStringList parseChoices(const QString& text);

    /// Returns the formula without the leading '=' (empty, if the value is not a formula)
    QString getFormula() const;

    QJsonObject toJson() const;
    static PDFTakeoffProperty fromJson(const QJsonObject& object);
};

using PDFTakeoffPropertyList = std::vector<PDFTakeoffProperty>;

/// Single markup of the document (a row of the markups list)
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupsListItem
{
    PDFObjectReference annotation;
    PDFInteger pageIndex = -1;
    QString sheet;              ///< Name of the sheet (page label, bookmark), or "Page N"
    QString space;              ///< Name of the space (named area of the sheet), in which the markup lies, or empty
    PDFMarkupKind kind = PDFMarkupKind::Other;
    QString subject;            ///< Subject of the annotation (Subj), fixture type of a count marker
    QString contents;           ///< Text of the comment (Contents)
    QString author;             ///< Author (T)
    QDateTime modified;         ///< Last modification (M), or the creation date
    QColor color;               ///< Color of the markup (invalid, if not defined)
    QRectF rectangle;           ///< Rectangle of the annotation on the page
    PDFMarkupStatus status = PDFMarkupStatus::Open;
    QString statusAuthor;       ///< Author of the most recent state reply
    QDateTime statusDate;       ///< Date of the most recent state reply
    int replyCount = 0;         ///< Count of the replies (state replies are not counted)
    QStringList replies;        ///< Texts of the replies ("Author: text"), oldest first
    PDFMarkupAttachments attachments; ///< Files attached to the markup (photos, cut sheets), see PDFMarkupAttachmentsManager

    /// Measured values. Length is the length of a line or polyline, or the
    /// perimeter of a polygon. NaN, if the markup does not measure the quantity.
    PDFReal length = qQNaN();
    QString lengthUnit;
    PDFReal area = qQNaN();
    QString areaUnit;
    PDFReal angle = qQNaN();
    PDFReal planLength = qQNaN();   ///< Length measured on the plan (length is along the slope of the takeoff item, see PDFTakeoffSlope)
    PDFReal planArea = qQNaN();     ///< Area measured on the plan (area is of the pitched surface, see PDFTakeoffSlope)
    PDFReal slopeGrade = 0.0;       ///< Grade of the slope of the takeoff item (0.08 = 8 %), 0 = flat
    int layoutMembers = 0;          ///< Count of the members of joists or of a grid (see PDFMarkupLayout), 0 for other markups
    int layoutTiles = 0;            ///< Count of the tiles of a grid (see PDFMarkupLayout)
    QString scale;              ///< Scale of the measurement (R entry of the measure, for example "1 in = 20 ft")
    QString layer;              ///< Name of the layer of the markup (entry OC), empty if it is on no layer
    bool hidden = false;        ///< Markup is hidden (flag Hidden)

    /// Takeoff item of the markup (see PDFTakeoffItems), empty if it has none. The
    /// subject is the name of the item then.
    QString takeoffItemId;
    QString takeoffItemPath;    ///< Folder and name of the takeoff item ("Site Lighting/Poles/SL1")
    QString takeoffAssemblyId;  ///< Assembly of the price library linked to the takeoff item
    PDFTakeoffPropertyList takeoffProperties;   ///< Properties of the takeoff item (as written into the markup)
    PDFTakeoffPropertyList takeoffInputs;       ///< Own values of the properties of this markup (name and value)

    /// Typical multiplier of the markup (see PDFTypicalMultipliers): the product of
    /// the multipliers of its sheet, its space and its takeoff item, 1 for markups,
    /// which are not a takeoff (comments, clouds, arrows). The quantities
    /// of the markup count so many times in the takeoff summary, the estimate and
    /// the exports.
    int multiplier = 1;
    /// Conduit / wire run with drops (the takeoff item is a run, see PDFTakeoffRuns)
    bool takeoffRun = false;
    QPolygonF runPoints;                        ///< Points of the run in the page coordinates
    int drops = 0;                              ///< Count of the fixtures, to which the run drops
    std::vector<PDFObjectReference> dropFixtures;   ///< Fixtures (count markers), to which the run drops

    /// Custom columns of the document (the same object for all items of a document,
    /// nullptr if the document has no custom columns) and the values of this markup
    /// in the order of the columns
    PDFMarkupColumnsPtr columns;
    std::vector<PDFMarkupColumnValue> columnValues;

    bool hasLength() const { return !std::isnan(length); }
    bool hasArea() const { return !std::isnan(area); }
    bool hasAngle() const { return !std::isnan(angle); }

    /// Label of the markup in the takeoff summary - subject, or the kind
    QString getLabel() const;
};

using PDFMarkupsListItems = std::vector<PDFMarkupsListItem>;

/// Row of the takeoff summary. Markups with the same label, kind and units are
/// summed up (for example all counted fixtures of type A1, all measured lengths
/// with the subject "Conduit").
struct PDF4QTLIBCORESHARED_EXPORT PDFMarkupsSummaryItem
{
    QString space;              ///< Space of the row, if the summary is grouped by the spaces
    QString label;
    PDFMarkupKind kind = PDFMarkupKind::Other;
    int count = 0;              ///< Count of the markups multiplied by their typical multipliers
    int markupCount = 0;        ///< Count of the markups (without the multipliers)
    bool hasMultiplier = false; ///< A markup of the row has a typical multiplier other than 1
    PDFReal length = 0.0;       ///< Total length (multiplied by the typical multipliers)
    QString lengthUnit;
    PDFReal area = 0.0;         ///< Total area (multiplied by the typical multipliers)
    QString areaUnit;
    bool hasLength = false;
    bool hasArea = false;
    std::array<int, size_t(PDFMarkupStatus::LastStatus)> statusCounts = { };
    QString takeoffItemId;      ///< Takeoff item of the markups of the row (of the first markup with an item)
    QString assemblyId;         ///< Assembly linked to the takeoff item, which prices the row (empty = assemblies of the same name)
    PDFTakeoffPropertyList takeoffProperties;   ///< Properties of the takeoff item of the row (of the first markup with an item)
    int drops = 0;                              ///< Drops of the runs of the row (see PDFTakeoffRuns)
    std::vector<size_t> markupIndices;          ///< Indices of the markups of the row in the summarized list

    /// Totals of the numeric properties of the takeoff item over the markups of
    /// the row (formulas evaluated for each markup), in the order of the properties
    struct PropertyTotal
    {
        QString name;
        QString unit;
        PDFReal total = 0.0;
        int errorCount = 0;     ///< Number of markups, whose formula gives an error
        QString error;          ///< First error
    };
    std::vector<PropertyTotal> propertyTotals;

    /// Totals of the custom columns (sum or average, see PDFMarkupColumn::total),
    /// in the order of the columns; NaN for the columns without a total or without
    /// a numeric value in the row
    PDFMarkupColumnsPtr columns;
    std::vector<PDFReal> columnTotals;
    std::vector<int> columnValueCounts;     ///< Number of markups with a numeric value of the column, weighted by their typical multipliers

    /// Returns the total of the column with the name (case insensitive), NaN if there is none
    PDFReal getColumnTotal(const QString& columnName) const;
};

using PDFMarkupsSummaryItems = std::vector<PDFMarkupsSummaryItem>;

/// Markups list - one table of all comments, markups, counts and measurements
/// of all pages of the document, with a review status of each of them, a takeoff
/// summary and exports to CSV and to a PDF report.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupsList
{
public:
    PDFMarkupsList() = delete;

    /// Columns of the list (and of the exported table)
    enum Column
    {
        ColumnSheet,
        ColumnSpace,
        ColumnKind,
        ColumnSubject,
        ColumnContents,
        ColumnMeasurement,
        ColumnStatus,
        ColumnAuthor,
        ColumnDate,
        ColumnReplies,
        ColumnAttachments,
        ColumnLayer,
        ColumnCount
    };

    /// Collects the markups of all pages of the document. Popup annotations,
    /// replies (files attached to a markup are its attachments), links, form fields and other non-markup annotations are not
    /// listed. Spaces (named areas, see PDFSpaces) are not markups, each markup
    /// gets the name of the space, in which it lies. The items are ordered by
    /// the page and by the order of the annotations on the page.
    /// \param document Document (can be nullptr)
    static PDFMarkupsListItems collect(const PDFDocument* document);

    /// Creates the takeoff summary of the markups. Rows are ordered by the kind
    /// (counts first, then measurements, then the others) and by the label.
    /// \param items Markups
    /// \param bySpace Rows are made for each space (markups of the same label in
    ///        different spaces are summed separately), ordered by the space first
    static PDFMarkupsSummaryItems summarize(const PDFMarkupsListItems& items, bool bySpace = false);

    /// Returns the kind of the markup annotation (Other for the annotations, which are not markups)
    /// \param storage Object storage
    /// \param annotation Annotation
    /// \param ignoreTakeoffItem The kind is decided without the takeoff item of the markup
    ///        (a stamp of a count item is a count, see PDFTakeoffItems)
    static PDFMarkupKind getMarkupKind(const PDFObjectStorage* storage, PDFObjectReference annotation, bool ignoreTakeoffItem = false);

    /// Returns the custom columns of the markups (nullptr, if there are none)
    static PDFMarkupColumnsPtr getColumns(const PDFMarkupsListItems& items);

    /// Returns the text of the custom column of the item (empty, if the column
    /// doesn't apply to the markup), errors of the formulas are shown as #ERROR
    static QString getColumnCellText(const PDFMarkupsListItem& item, size_t columnIndex);

    /// Returns the text of the total of the custom column of the summary row
    static QString getColumnTotalText(const PDFMarkupsSummaryItem& item, size_t columnIndex);

    /// Returns true, if any of the markups lies in a space
    static bool hasSpaces(const PDFMarkupsListItems& items);

    /// Returns true, if any markup has a typical multiplier other than 1
    static bool hasMultipliers(const PDFMarkupsListItems& items);

    /// Returns the name of each page. Sheet number is taken from the page label
    /// (plan sets are labelled by the sheet numbers, AutoCAD writes "[1] Name") or
    /// from the bookmark pointing to the page. Pages without a name get "Page N".
    static QStringList getSheetNames(const PDFDocument* document);

    /// Sets the status of the markup - a hidden state reply is added to the page
    /// of the markup. Returns reference of the reply, or an invalid reference, if
    /// the annotation can't be found.
    /// \param builder Builder of the document
    /// \param annotation Markup annotation
    /// \param status New status
    /// \param author Author of the change of the status
    static PDFObjectReference setStatus(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFMarkupStatus status, const QString& author);

    /// Returns the status defined by the state reply (state of the review model)
    static PDFMarkupStatus getStatusFromState(const QString& state);

    /// Returns the state name of the review model (Accepted, Completed, None, ...)
    static QByteArray getStateName(PDFMarkupStatus status);

    /// Returns the translated name of the status
    static QString getStatusName(PDFMarkupStatus status);

    /// Returns the translated name of the kind
    static QString getKindName(PDFMarkupKind kind);

    /// Returns the translated title of the column
    static QString getColumnTitle(Column column);

    /// Returns the text of the measurement ("12.5 ft", "A = 30 sq ft, P = 22 ft")
    static QString getMeasurementText(const PDFMarkupsListItem& item);

    /// Returns the text of the cell of the list
    static QString getCellText(const PDFMarkupsListItem& item, Column column);

    /// Formats a measured value with up to two decimals
    static QString formatValue(PDFReal value);

    /// Formats a measured value with the decimals of its unit, large units of area need more
    /// of them (0.01 acre is 435 sq ft)
    static QString formatValue(PDFReal value, const QString& unit);

    /// Returns the maximal count of the decimals of a value in the unit: two, but four for acres
    /// and hectares and six for square kilometers and square miles
    static int getValueDecimals(const QString& unit);

    /// Creates the table of the markups (header + one row for each markup).
    /// Measured values are in separate columns (length, unit, area, unit), so the
    /// table can be summed up in a spreadsheet.
    static std::vector<QStringList> createTable(const PDFMarkupsListItems& items);

    /// Returns the text of the totals of the properties of the takeoff item of the row ("Spoil: 33.3 CY; ...")
    static QString getPropertyTotalsText(const PDFMarkupsSummaryItem& item);

    /// Creates the table of the takeoff summary (header + one row for each summary row).
    /// If the rows are grouped by the spaces, the first column is the space, the
    /// last column has the totals of the properties of the takeoff items (if any).
    static std::vector<QStringList> createSummaryTable(const PDFMarkupsSummaryItems& items);

    /// Escapes the field of a CSV file. Fields starting with a character, which
    /// spreadsheets evaluate as a formula, are prefixed by an apostrophe.
    static QString escapeCsvField(const QString& fieldText);

    /// Creates CSV text of the table (fields separated by the separator, rows by CRLF)
    static QString createCsv(const std::vector<QStringList>& table, QChar separator = QChar(','));

    /// Writes a PDF report: title, takeoff summary (by the spaces, if the markups
    /// lie in spaces) and the list of the markups.
    /// \param fileName Name of the written file
    /// \param title Title of the report (name of the document)
    /// \param items Markups
    /// \param errorMessage Error message, if the report can't be written
    /// \returns true, if the report has been written
    static bool writePdfReport(const QString& fileName, const QString& title, const PDFMarkupsListItems& items, QString* errorMessage);

    /// Draws a table of a report (the first row is the header, it is repeated on
    /// each page). Returns the y coordinate below the table. New pages are started,
    /// when the table doesn't fit.
    static qreal drawReportTable(QPdfWriter* writer,
                                 QPainter* painter,
                                 const std::vector<QStringList>& table,
                                 const std::vector<qreal>& columnWeights,
                                 qreal y,
                                 const QRectF& pageRect);

    /// Quantity of a row of the takeoff workbook
    enum class TakeoffQuantity
    {
        Count,
        Length,
        Area,
        Column      ///< Sum of a custom column (see PDFMarkupColumn::total)
    };

    /// Creates the takeoff workbook (Excel):
    ///  - sheet "Takeoff Summary": one row for each item (label, kind, quantity
    ///    and unit), one column for each sheet of the plan set with markups and
    ///    a total column; each total is a defined name of the workbook (LT_1_Count,
    ///    Conduit_Length), listed in the last column, which the user's own formulas use,
    ///  - sheet "All Markups": all markups with the measured values in numeric columns
    ///    and the custom columns (summed custom columns are rows of the summary too),
    ///  - one sheet for each sheet of the plan set with its summary and its markups.
    /// Quantities are formulas (COUNTIFS / SUMIFS over the sheet "All Markups"
    /// and SUM of the totals) with cached values, so the workbook stays consistent,
    /// when the markups are edited in the spreadsheet. The workbook can be written
    /// as a new file or it can refresh an existing workbook in place
    /// (PDFXlsxWorkbook::update), keeping the user's own sheets.
    /// \param items Markups
    /// \param title Title (name of the document)
    /// \param sheetTabs Create one sheet for each sheet of the plan set
    static PDFXlsxWorkbook createTakeoffWorkbook(const PDFMarkupsListItems& items, const QString& title, bool sheetTabs = true);
};

}   // namespace pdf

#endif // PDFMARKUPSLIST_H
