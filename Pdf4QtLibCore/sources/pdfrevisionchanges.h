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


#ifndef PDFREVISIONCHANGES_H
#define PDFREVISIONCHANGES_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfmarkupslist.h"
#include "pdfxlsxwriter.h"

#include <QRectF>
#include <QDateTime>
#include <QStringList>
#include <QTransform>

#include <cmath>
#include <map>
#include <vector>

namespace pdf
{
class PDFDocument;
class PDFDocumentBuilder;
struct PDFEstimateLibrary;
class PDFOperationControl;
class PDFProgress;

/// Quantity of a takeoff label on one sheet (a takeoff summary row of the sheet).
/// Only takeoff rows are recorded: counts, lengths and areas.
struct PDF4QTLIBCORESHARED_EXPORT PDFRevisionQuantity
{
    QString sheet;              ///< Name of the sheet
    PDFObjectReference page;    ///< Page object of the sheet (it stays, when the sheet is replaced)
    QString label;              ///< Label of the takeoff (takeoff item, fixture type, subject)
    PDFMarkupKind kind = PDFMarkupKind::Count;  ///< Count, Length or Area
    QString takeoffItemId;      ///< Takeoff item of the row (empty = none)
    QString assemblyId;         ///< Assembly linked to the takeoff item
    int count = 0;              ///< Number of markups
    PDFReal length = 0.0;
    QString lengthUnit;
    PDFReal area = 0.0;
    QString areaUnit;
    bool hasLength = false;
    bool hasArea = false;

    /// Markups of the row with the values, by which the estimate prices them (measured
    /// values, properties of the takeoff item, own values, custom columns, typical
    /// multiplier), so the formulas of the assemblies give the same quantities as in
    /// the estimate. Empty in the baselines recorded by the older versions, their rows
    /// are priced by the totals of the row.
    PDFMarkupsListItems markups;

    /// Returns the compared quantity: count of a count, length of a length, area of an area
    PDFReal getQuantity() const;

    /// Returns the unit of the compared quantity ("ea" for counts)
    QString getUnit() const;

    /// Returns the key, by which the rows of the revisions are paired
    QString getKey() const;

    /// Converts the row into a row of the takeoff summary (for the estimate)
    PDFMarkupsSummaryItem toSummaryItem() const;
};

using PDFRevisionQuantities = std::vector<PDFRevisionQuantity>;

/// Sheet replaced by a new revision, with the areas of the drawing, which changed
struct PDF4QTLIBCORESHARED_EXPORT PDFRevisionChangedSheet
{
    PDFObjectReference page;    ///< Page object of the sheet
    QString sheet;              ///< Name of the sheet
    QString revisionSheet;      ///< Name of the sheet of the revision, which replaced it
    std::vector<QRectF> changedAreas;   ///< Changed areas of the drawing in the page coordinates of the new drawing
};

/// Takeoff of the document recorded at some moment - before sheets were replaced by
/// a new revision, or by the user. Stored in the document (catalog entry
/// PDF4QT_TakeoffBaselines, an array of compressed JSON streams), so the quantities
/// of the revision can be compared with the takeoff after it is updated, also
/// after the document is saved and opened again.
struct PDF4QTLIBCORESHARED_EXPORT PDFTakeoffBaseline
{
    QString id;                 ///< Unique identifier
    QString name;               ///< Name shown to the user ("Before Rev 3")
    QDateTime created;          ///< Date of the recording
    QString revision;           ///< File name of the revision, which replaced the sheets (empty = no replacement)
    PDFRevisionQuantities quantities;
    std::vector<PDFRevisionChangedSheet> sheets;

    PDFObjectReference reference;   ///< Stream of the baseline in the document (read baselines only)

    /// Returns the count of the changed areas of all sheets
    int getChangedAreaCount() const;

    QByteArray toJson() const;
    static PDFTakeoffBaseline fromJson(const QByteArray& data, bool* ok = nullptr);
};

using PDFTakeoffBaselines = std::vector<PDFTakeoffBaseline>;

/// Change of a quantity between the baseline and the current takeoff
struct PDF4QTLIBCORESHARED_EXPORT PDFRevisionChangeRow
{
    enum class Status
    {
        Unchanged,
        Changed,
        Added,      ///< Only in the current takeoff
        Removed     ///< Only in the baseline
    };

    QString sheet;              ///< Sheet (empty for the totals of the document)
    QString label;
    PDFMarkupKind kind = PDFMarkupKind::Count;
    QString unit;
    QString takeoffItemId;
    PDFReal previousQuantity = 0.0;
    PDFReal currentQuantity = 0.0;
    int previousMarkups = 0;
    int currentMarkups = 0;
    Status status = Status::Unchanged;

    /// Priced cost of the quantities by the price library (NaN = not priced)
    PDFReal previousCost = qQNaN();
    PDFReal currentCost = qQNaN();

    PDFReal getDifference() const { return currentQuantity - previousQuantity; }
    bool isChanged() const { return status != Status::Unchanged; }
    bool isPriced() const { return !std::isnan(previousCost) || !std::isnan(currentCost); }
    PDFReal getCostDifference() const;
};

using PDFRevisionChangeRows = std::vector<PDFRevisionChangeRow>;

/// Markup, which lies in a changed area of the drawing and should be reviewed
struct PDF4QTLIBCORESHARED_EXPORT PDFRevisionReviewMarkup
{
    PDFMarkupsListItem item;
    QRectF changedArea;         ///< Changed area (page coordinates), in which the markup lies
};

using PDFRevisionReviewMarkups = std::vector<PDFRevisionReviewMarkup>;

/// Complete comparison of the takeoff with a baseline
struct PDF4QTLIBCORESHARED_EXPORT PDFRevisionComparison
{
    QString baselineName;
    QDateTime baselineDate;
    QString revision;
    PDFRevisionChangeRows totals;       ///< Rows of the whole document
    PDFRevisionChangeRows sheets;       ///< Rows of each sheet
    PDFRevisionReviewMarkups reviewMarkups;
    int changedSheetCount = 0;          ///< Sheets replaced by the revision
    int changedAreaCount = 0;           ///< Changed areas of the drawings
    bool priced = false;                ///< Costs were calculated by the price library
    PDFReal previousTotalCost = 0.0;    ///< Total of the estimate of the baseline (with tax and markup)
    PDFReal currentTotalCost = 0.0;     ///< Total of the estimate of the current takeoff

    /// Returns the number of the changed rows of the totals
    int getChangedCount() const;
};

/// Quantity changes between revisions. Before the sheets are replaced by a new
/// revision (\ref PDFSheetReplace), the takeoff of the document is recorded as a
/// baseline together with the areas of the drawings, which the revision changed.
/// After the estimator updates the counts and the measurements on the new sheets,
/// the current takeoff is compared with the baseline: old and new quantity of each
/// item ("pole type A: 14 -> 16, trench +220 ft"), on each sheet, the cost of the
/// change by the price library, and the markups lying in the changed areas, which
/// should be reviewed. The comparison is written as a change order report (PDF,
/// Excel, CSV). A takeoff of another file (an earlier revision of the takeoff)
/// can be compared in the same way.
class PDF4QTLIBCORESHARED_EXPORT PDFRevisionChanges
{
public:
    PDFRevisionChanges() = delete;

    /// Catalog entry with the baselines
    static constexpr const char* BASELINES_KEY = "PDF4QT_TakeoffBaselines";

    /// Annotation entry of the clouds of the changed areas (identifier of the baseline)
    static constexpr const char* CHANGE_CLOUD_KEY = "PDF4QT_RevisionChange";

    /// Returns the takeoff quantities of the markups (rows of the takeoff summary of each sheet)
    static PDFRevisionQuantities getQuantities(const PDFDocument* document, const PDFMarkupsListItems& items);

    /// Creates a baseline of the current takeoff of the document
    /// \param document Document
    /// \param name Name of the baseline (empty = default name with the date)
    static PDFTakeoffBaseline createBaseline(const PDFDocument* document, const QString& name);

    /// Creates a baseline of the takeoff of another document (an earlier revision of
    /// the takeoff). Its sheets are paired with the sheets of the document by their
    /// names (or in their order, see \ref PDFSheetReplace::createPairs) and the
    /// drawings of the pairs are compared, so the markups of the changed areas
    /// can be reviewed.
    /// \param previousDocument Document with the earlier takeoff
    /// \param document Current document
    /// \param name Name of the baseline (name of the file)
    /// \param findChangedAreas Compare the drawings of the sheets
    /// \param operationControl Cancellation (can be nullptr)
    /// \param progress Progress (can be nullptr)
    static PDFTakeoffBaseline createBaseline(const PDFDocument* previousDocument,
                                             const PDFDocument* document,
                                             const QString& name,
                                             bool findChangedAreas,
                                             const PDFOperationControl* operationControl = nullptr,
                                             PDFProgress* progress = nullptr);

    /// Returns the baselines stored in the document, the oldest first
    static PDFTakeoffBaselines getBaselines(const PDFDocument* document);

    /// Stores the baseline in the document (appended after the other baselines)
    /// and returns the reference of its stream
    static PDFObjectReference addBaseline(PDFDocumentBuilder* builder, const PDFTakeoffBaseline& baseline);

    /// Removes the baseline with the identifier from the document. Returns true,
    /// if it was found.
    static bool removeBaseline(PDFDocumentBuilder* builder, const QString& id);

    /// Moves the changed areas of all baselines with the drawings. The areas are in the page
    /// coordinates, so they must follow the drawing, when a sheet is replaced again.
    /// \param builder Builder
    /// \param transforms Transformation of the drawing of each page
    static void transformChangedAreas(PDFDocumentBuilder* builder, const std::map<PDFObjectReference, QTransform>& transforms);

    /// Compares the quantities. Rows are paired by the takeoff item, or by the label,
    /// kind and unit (also when only one of the takeoffs has the takeoff item, i.e. the
    /// markups got the item after the baseline). When \p bySheet is set, a row is created for each sheet,
    /// otherwise the quantities of all sheets are summed.
    /// \param previous Quantities of the baseline
    /// \param current Current quantities
    /// \param bySheet Rows of each sheet
    /// \param sheetOrder Names of the sheets in the order of the pages (rows of the sheets are ordered by it)
    static PDFRevisionChangeRows compare(const PDFRevisionQuantities& previous,
                                         const PDFRevisionQuantities& current,
                                         bool bySheet,
                                         const QStringList& sheetOrder = QStringList());

    /// Returns the markups, which lie in the changed areas of the sheets of the
    /// baseline. Clouds of the changed areas are not returned.
    /// \param document Document
    /// \param items Markups of the document
    /// \param sheets Changed sheets of the baseline
    /// \param margin Margin added around the changed areas, in points
    static PDFRevisionReviewMarkups findReviewMarkups(const PDFDocument* document,
                                                      const PDFMarkupsListItems& items,
                                                      const std::vector<PDFRevisionChangedSheet>& sheets,
                                                      PDFReal margin = 9.0);

    /// Compares the current takeoff of the document with the baseline
    /// \param document Document
    /// \param baseline Baseline
    /// \param library Price library (nullptr = no costs)
    static PDFRevisionComparison compare(const PDFDocument* document, const PDFTakeoffBaseline& baseline, const PDFEstimateLibrary* library);

    /// Calculates the costs of the rows by the price library
    static void priceRows(PDFRevisionComparison& comparison,
                          const PDFRevisionQuantities& previous,
                          const PDFRevisionQuantities& current,
                          const PDFEstimateLibrary& library);

    /// Converts a change of the visual comparison into the page coordinates of the new page
    /// \param document Document of the new page
    /// \param pageIndex Index of the new page
    /// \param reportRect Rectangle of the change (\ref PDFVisualCompareChange::pageRect)
    static QRectF getChangedArea(const PDFDocument* document, PDFInteger pageIndex, const QRectF& reportRect);

    /// Adds a revision cloud around each changed area of the sheets of the baseline
    /// (clouds of the same baseline added before are replaced). Returns the count
    /// of the clouds.
    /// \param builder Builder
    /// \param document Document
    /// \param baseline Baseline
    /// \param author Author of the clouds
    static int addChangeClouds(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFTakeoffBaseline& baseline, const QString& author);

    /// Removes the clouds of the changed areas of the baseline. Returns their count.
    static int removeChangeClouds(PDFDocumentBuilder* builder, const PDFDocument* document, const QString& baselineId);

    /// Subject of the clouds of the changed areas
    static QString getCloudSubject();

    /// Returns the translated name of the status
    static QString getStatusName(PDFRevisionChangeRow::Status status);

    /// Returns the text of the change of a quantity ("+2", "-220.5")
    /// \param difference Change of the quantity
    /// \param unit Unit of the quantity (acres have more decimals)
    static QString formatDifference(PDFReal difference, const QString& unit = QString());

    /// Creates the table of the rows (header + one row for each change row)
    /// \param rows Rows
    /// \param withSheet The first column is the sheet
    /// \param withCost Columns of the costs
    /// \param changedOnly Only the changed rows
    static std::vector<QStringList> createTable(const PDFRevisionChangeRows& rows, bool withSheet, bool withCost, bool changedOnly);

    /// Creates the table of the markups to review
    static std::vector<QStringList> createReviewTable(const PDFRevisionReviewMarkups& markups);

    /// Creates the CSV text of the comparison (totals, sheets, markups to review)
    static QString createCsv(const PDFRevisionComparison& comparison);

    /// Creates an Excel workbook of the comparison: sheets "Change Summary" (with
    /// the change as a formula of the quantities), "Changes by Sheet" and
    /// "Markups to Review"
    static PDFXlsxWorkbook createWorkbook(const PDFRevisionComparison& comparison, const QString& title);

    /// Writes the change order report (PDF)
    /// \param fileName File name
    /// \param title Title (name of the document)
    /// \param comparison Comparison
    /// \param errorMessage Error message
    static bool writePdfReport(const QString& fileName, const QString& title, const PDFRevisionComparison& comparison, QString* errorMessage);
};

}   // namespace pdf

#endif // PDFREVISIONCHANGES_H
