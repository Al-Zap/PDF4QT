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

#ifndef PDFSHEETSTITCH_H
#define PDFSHEETSTITCH_H

#include "pdfglobal.h"
#include "pdfdocument.h"

#include <QLineF>
#include <QPolygonF>
#include <QTransform>
#include <QRegularExpression>

#include <map>
#include <optional>

namespace pdf
{
class PDFCMS;
class PDFFontCache;
class PDFICCProfileCache;
class PDFOperationControl;
class PDFPrecompiledPage;
class PDFTextLayoutStorage;
class PDFOptionalContentActivity;
struct PDFMeshQualitySettings;

/// Straight segments of the vector graphics of a page in page coordinates (curves are
/// approximated). Used to find the matchlines near their notes and the lines of the
/// drawing crossing the matchlines.
class PDF4QTLIBCORESHARED_EXPORT PDFSheetStitchGeometry
{
public:
    explicit PDFSheetStitchGeometry() = default;

    /// Single precision is sufficient (about 0.01 pt on the largest sheets) and
    /// it keeps the memory of the sheets with millions of segments low
    struct Segment
    {
        float x1 = 0.0f;
        float y1 = 0.0f;
        float x2 = 0.0f;
        float y2 = 0.0f;

        QPointF p1() const { return QPointF(x1, y1); }
        QPointF p2() const { return QPointF(x2, y2); }
    };

    /// Creates the geometry from the vector paths of a compiled page (text is not included)
    static PDFSheetStitchGeometry create(const PDFPrecompiledPage* compiledPage);

    /// Adds the segments of a path mapped by the matrix to the page coordinates
    void addPath(const QPainterPath& path, const QTransform& matrix);

    /// Adds a single segment
    void addSegment(QPointF p1, QPointF p2);

    const std::vector<Segment>& getSegments() const { return m_segments; }
    bool isEmpty() const { return m_segments.empty(); }

private:
    std::vector<Segment> m_segments;
};

/// Note of a matchline found in the text of a page ("MATCHLINE - SEE SHEET C09.2")
struct PDFSheetStitchNote
{
    PDFInteger pageIndex = -1;
    QString text;               ///< Text of the note
    QString referencedSheet;    ///< Sheet number referred to by the note (upper case)
    QPointF center;             ///< Center of the note (page coordinates)
    QPointF direction;          ///< Unit direction of the text line (page coordinates)
    PDFReal height = 0.0;       ///< Height of the text line
    PDFReal length = 0.0;       ///< Length of the text line
};

/// Matchline of a sheet (page coordinates)
struct PDFSheetStitchMatchline
{
    PDFInteger pageIndex = -1;
    QLineF line;                ///< Matchline in page coordinates
    QString referencedSheet;    ///< Sheet on the other side of the matchline (upper case), empty for a line picked by the user
};

/// Sheet placed into the stitched view
struct PDFSheetStitchSheet
{
    PDFInteger pageIndex = -1;
    QString name;               ///< Sheet number or name (shown to the user)
    QRectF drawingArea;         ///< Drawing area of the sheet (viewport of the drawing, page coordinates)
    QPolygonF region;           ///< Shown part of the sheet - drawing area cut by the matchlines (page coordinates)
    QTransform matrix;          ///< Maps page coordinates of the sheet to the stitched page
    PDFReal scale = 1.0;        ///< Scale of the sheet in the stitched page (sheets of other scales are enlarged or reduced)
    bool isPlaced = false;      ///< Sheet is placed (it is joined to the first sheet by matchlines)
};

/// Join of two sheets along their matchline
struct PDFSheetStitchJoin
{
    size_t sheetA = 0;          ///< Index of the first sheet in the layout
    size_t sheetB = 0;          ///< Index of the second sheet in the layout
    QLineF lineA;               ///< Matchline on the first sheet (page coordinates of the sheet)
    QLineF lineB;               ///< Matchline on the second sheet (page coordinates of the sheet)
    int crossingCount = 0;      ///< Lines of the drawing crossing the matchline, which meet on both sheets
    bool isAlignedByCrossings = false;  ///< Position along the matchline was found by the crossing lines (otherwise by the centers of the matchlines)
    bool isUsed = false;        ///< Join places the second sheet (false = it closes a loop of the sheets and it is only checked)
    PDFReal misfit = 0.0;       ///< Join closing a loop: distance (points of the stitched page) between the positions of the sheet
};

/// Layout of the stitched sheets
struct PDF4QTLIBCORESHARED_EXPORT PDFSheetStitchLayout
{
    std::vector<PDFSheetStitchSheet> sheets;
    std::vector<PDFSheetStitchJoin> joins;
    QRectF bounds;              ///< Size of the stitched page

    /// Layout is valid, if at least two sheets are placed
    bool isValid() const;

    /// Returns count of the placed sheets
    size_t getPlacedCount() const;
};

/// Sheet of a stitched page, as it is described by the entry PDF4QT_Stitch of the page
struct PDFSheetStitchSource
{
    PDFInteger pageIndex = -1;  ///< Page of the sheet in the source document, when the sheets were stitched
    PDFInteger pageObject = 0;  ///< Object number of the page in the source document (0 = not known)
    QString name;               ///< Sheet number or name
    QString sheetName;          ///< Name of the page in the source document (empty = the page has no own name)
    QTransform matrix;          ///< Maps page coordinates of the sheet to the stitched page
    PDFReal scale = 1.0;        ///< Scale of the sheet in the stitched page
    QPolygonF region;           ///< Region of the sheet in the stitched page
};

/// Description of a stitched page (entry PDF4QT_Stitch of the page)
struct PDFSheetStitchInfo
{
    QString sourceFileName;     ///< File of the source document
    QString id;                 ///< Identifier of the stitched page (markups written back from it carry it)
    QString sourceId;           ///< Permanent identifier of the source document
    PDFInteger sourcePageCount = 0; ///< Count of the pages of the source document (0 = not known)
    std::vector<PDFSheetStitchSource> sheets;

    bool isValid() const { return !sheets.empty(); }
};

/// Result of the write back of the markups of a stitched page to the source sheets
struct PDFSheetStitchWriteBack
{
    PDFDocumentPointer document;    ///< Source document with the markups on its sheets (null, if nothing has been changed)
    int markupCount = 0;        ///< Markups of the stitched page written back
    int createdCount = 0;       ///< Markups created on the sheets (a markup crossing a matchline is split into the parts of the sheets)
    int splitCount = 0;         ///< Markups split by a matchline
    int removedCount = 0;       ///< Markups of an earlier write back of the same stitched page removed
    int skippedCount = 0;       ///< Markups outside of every sheet
    std::vector<PDFInteger> pageIndices;    ///< Pages of the sheets, which got markups (sorted)
};

/// Stitching of the sheets of a plan set split by matchlines (a long site drawn on more sheets)
/// into a single page: the sheets are placed side by side on their matchlines, each sheet shows
/// only its own side of the matchlines and its drawing area (title block is left out), so the
/// whole site can be counted and measured at once. The matchlines are found from their notes
/// ("MATCHLINE - SEE SHEET C09.2"): the note lies on the matchline or next to it, the matchline
/// is the longest line (solid or dashed) parallel to the note. Two sheets are joined, when both
/// refer to each other. The second sheet is turned so the matchlines are parallel and its drawing
/// lies on the other side; the position along the matchline is found by the lines of the drawing
/// crossing the matchline (roads, curbs, property lines meet on both sheets), otherwise the
/// centers of the matchlines meet. The scale of the viewports is kept: a sheet of another scale
/// is enlarged or reduced, so the stitched page has the scale of the first sheet.
///
/// The stitched page is a new document: each sheet is a form XObject of its page content clipped
/// by its region, the viewports (scales) of the sheets are transformed, so the measurements work,
/// and the page dictionary has the entry PDF4QT_Stitch, which holds the source of each sheet and
/// its matrix, so the counts and measurements can be written back to the source sheets.
class PDF4QTLIBCORESHARED_EXPORT PDFSheetStitch
{
public:
    PDFSheetStitch() = delete;

    /// Key of the stitched page dictionary describing the stitched sheets
    static constexpr const char* STITCH_KEY = "PDF4QT_Stitch";

    /// Returns the expression of a matchline note: MATCHLINE or MATCH LINE followed by a sheet number
    /// on the same line ("MATCHLINE - SEE SHEET C09.2", "MATCH LINE STA 12+00 SEE SHT. C-3")
    static QRegularExpression getNoteExpression();

    /// Returns the key of a sheet number used to compare the numbers (C-09.1 = C09.1 = c9.1)
    static QString getSheetKey(const QString& number);

    /// Finds the matchline notes in the text of all pages
    /// \param storage Text layouts of all pages of the document
    static std::vector<PDFSheetStitchNote> findNotes(const PDFTextLayoutStorage& storage);

    /// Finds the matchline of a note: the longest line parallel to the note (solid or dashed,
    /// the note can interrupt it) on the note or next to it.
    /// \param geometry Geometry of the page of the note
    /// \param note Note
    static std::optional<QLineF> findLine(const PDFSheetStitchGeometry& geometry, const PDFSheetStitchNote& note);

    /// Finds the matchline of the line of the drawing under a point (a line picked by the user).
    /// The nearest straight segment gives the direction, collinear segments (dashes) are joined.
    /// \param geometry Geometry of the page
    /// \param point Point in page coordinates
    /// \param tolerance Maximal distance of the picked segment from the point
    static std::optional<QLineF> findLineAt(const PDFSheetStitchGeometry& geometry, QPointF point, PDFReal tolerance);

    /// Finds the matchlines of the notes. Notes on the same matchline (the note repeated
    /// along the line) give a single matchline.
    /// \param notes Notes of the pages
    /// \param geometries Geometries of the pages (notes of other pages are skipped)
    static std::vector<PDFSheetStitchMatchline> findMatchlines(const std::vector<PDFSheetStitchNote>& notes,
                                                               const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries);

    /// Returns the drawing area of the page: the largest viewport of the drawing with
    /// a scale (not the whole sheet), otherwise the crop box
    static QRectF getDrawingArea(const PDFDocument* document, PDFInteger pageIndex);

    /// Returns the measurement units per point at the point of the page (scale of the
    /// viewport containing the point, otherwise of the drawing area), zero, if there is none
    static PDFReal getUnitsPerPoint(const PDFDocument* document, PDFInteger pageIndex, QPointF point);

    /// Returns the points used to align the sheets along the matchline in the coordinates of the
    /// line (x = position along the line from its start, y = distance from the line): the points,
    /// where the lines of the drawing cross the matchline (at an angle larger than 15 degrees), and
    /// the end points of the lines (not parallel to the matchline) closer than \p band to it.
    /// \param geometry Geometry of the sheet
    /// \param line Matchline
    /// \param region Region of the sheet, points are taken along its edge on the matchline (empty = along the matchline)
    /// \param band Maximal distance of the end points from the matchline
    static std::vector<QPointF> getAlignmentPoints(const PDFSheetStitchGeometry& geometry, const QLineF& line, const QPolygonF& region, PDFReal band);

    /// Shift of the points of the second sheet along the matchline
    struct Shift
    {
        PDFReal along = 0.0;    ///< Shift along the matchline
        PDFReal across = 0.0;   ///< Small correction across the matchline
        int count = 0;          ///< Count of the points, which meet
    };

    /// Finds the shift of the points \p pointsB along the matchline, after which they meet the
    /// points \p pointsA. Points are given in the coordinates of the matchline (x = position along
    /// the matchline, y = distance from it): the lines crossing the matchline and the end points of
    /// the lines near it, which are drawn on both sheets. Points meet, when they are closer than
    /// a half of a point. Returns nothing, if no shift is clearly the best.
    /// \param pointsA Points of the first sheet
    /// \param pointsB Points of the second sheet
    /// \param maximalShift Maximal absolute value of the shift
    static std::optional<Shift> findShift(const std::vector<QPointF>& pointsA, const std::vector<QPointF>& pointsB, PDFReal maximalShift);

    /// Creates the layout of the sheets. The first page is placed as it is displayed (with its
    /// rotation), the other pages are placed by the joins of the mutual matchlines (breadth
    /// first from the first page). Pages, which are not joined to the first page, are not placed.
    /// \param document Document
    /// \param pages Pages to be stitched, the first one is the base sheet
    /// \param names Names of the pages (one for each page of \p pages), sheet numbers are compared with the referenced sheets of the matchlines
    /// \param matchlines Matchlines (lines picked by the user have no referenced sheet, see \p createLayoutFromLines)
    /// \param geometries Geometries of the pages (used to align the sheets by the crossing lines, can be empty)
    static PDFSheetStitchLayout createLayout(const PDFDocument* document,
                                             const std::vector<PDFInteger>& pages,
                                             const QStringList& names,
                                             const std::vector<PDFSheetStitchMatchline>& matchlines,
                                             const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries);

    /// Join of two pages by matchlines given explicitly (picked by the user)
    struct LineJoin
    {
        PDFInteger pageA = -1;
        QLineF lineA;
        PDFInteger pageB = -1;
        QLineF lineB;
    };

    /// Creates the layout of the sheets from explicit joins of the matchlines
    /// \param document Document
    /// \param pages Pages to be stitched, the first one is the base sheet
    /// \param names Names of the pages (one for each page of \p pages)
    /// \param joins Joins of the pages
    /// \param geometries Geometries of the pages (used to align the sheets by the crossing lines, can be empty)
    static PDFSheetStitchLayout createLayoutFromLines(const PDFDocument* document,
                                                      const std::vector<PDFInteger>& pages,
                                                      const QStringList& names,
                                                      const std::vector<LineJoin>& joins,
                                                      const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries);

    /// Returns the joins of the pages, which refer to each other by their matchlines (see \ref createLayout)
    /// \param pages Pages to be stitched
    /// \param names Names of the pages (one for each page of \p pages)
    /// \param matchlines Matchlines found from their notes
    static std::vector<LineJoin> getLineJoins(const std::vector<PDFInteger>& pages,
                                              const QStringList& names,
                                              const std::vector<PDFSheetStitchMatchline>& matchlines);

    /// Joins the lines picked by the user with the joins of the matchlines: a picked join
    /// replaces the join of the matchlines of the same two pages
    /// \param joins Joins of the matchlines found from their notes
    /// \param pickedJoins Joins picked by the user
    static std::vector<LineJoin> mergeLineJoins(const std::vector<LineJoin>& joins, const std::vector<LineJoin>& pickedJoins);

    /// Creates the document with the stitched page
    /// \param document Source document
    /// \param layout Layout of the sheets (only placed sheets are drawn)
    /// \param sourceFileName File name of the source document (stored for the write back)
    /// \param title Title of the document
    static PDFDocument createDocument(const PDFDocument* document,
                                      const PDFSheetStitchLayout& layout,
                                      const QString& sourceFileName,
                                      const QString& title);

    /// Compiles the page and returns its geometry
    static PDFSheetStitchGeometry createGeometry(const PDFDocument* document,
                                                 PDFInteger pageIndex,
                                                 const PDFFontCache* fontCache,
                                                 const PDFICCProfileCache* iccProfileCache,
                                                 const PDFCMS* cms,
                                                 const PDFOptionalContentActivity* optionalContentActivity,
                                                 const PDFMeshQualitySettings& meshQualitySettings);

    /// Reads the description of the stitched page (the first page of the stitched document).
    /// Invalid description is returned, if the document is not a stitched document.
    static PDFSheetStitchInfo getStitchInfo(const PDFDocument* stitchedDocument);

    /// Writes the markups of the stitched page back to the sheets of the source document. Each
    /// markup goes to the sheet, in whose region it lies, transformed into the page of the sheet,
    /// measurements get the measure of the sheet (the measured values stay the same). Lines,
    /// polylines and polygons crossing a matchline are split into the parts of the sheets. The
    /// markups carry the identifier of the stitched page (PDF4QT_StitchOrigin), so a repeated write
    /// back replaces the markups written earlier (changed and removed markups are updated).
    /// Pages of the source document can be moved, inserted or deleted after the sheets were
    /// stitched: a sheet is found by its name, then by its page object, and only then by its index.
    /// Throws PDFException, if the document is not a stitched page or the source does not match
    /// (a sheet is no longer in it).
    /// \param stitchedDocument Document with the stitched page
    /// \param sourceDocument Source document of the sheets
    static PDFSheetStitchWriteBack writeBack(const PDFDocument* stitchedDocument, const PDFDocument* sourceDocument);

    /// Splits the polyline into the parts lying inside of the region
    /// \param points Points of the polyline
    /// \param region Region (any simple polygon)
    /// \param closed Polyline is closed (last point joins the first one)
    static std::vector<std::vector<QPointF>> clipPolyline(const std::vector<QPointF>& points, const QPolygonF& region, bool closed);

    /// Key of the markups written back from a stitched page (identifier of the stitched page)
    static constexpr const char* STITCH_ORIGIN_KEY = "PDF4QT_StitchOrigin";

    /// Returns the transform of the displayed page (page rotation applied)
    static QTransform getPageRotationMatrix(const PDFPage* page);

    /// Cuts the convex polygon by the line, the larger part is kept
    static QPolygonF cutByLine(const QPolygonF& polygon, const QLineF& line);

private:
    static PDFSheetStitchLayout createLayoutImpl(const PDFDocument* document,
                                                 const std::vector<PDFInteger>& pages,
                                                 const QStringList& names,
                                                 const std::vector<LineJoin>& joins,
                                                 const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries);
};

}   // namespace pdf

#endif // PDFSHEETSTITCH_H
