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

#ifndef PDFAUTOTAKEOFF_H
#define PDFAUTOTAKEOFF_H

#include "pdfglobal.h"

#include <QColor>
#include <QPointF>
#include <QPolygonF>
#include <QString>

#include <vector>

namespace pdf
{
class PDFDocument;
class PDFOperationControl;

/// What a proposal of the automatic takeoff measures
enum class PDFAutoTakeoffKind
{
    Run,        ///< Lengths of lines of the drawing (conduit, trench, curb, wire, ...)
    Area        ///< Areas of fills and hatches of the drawing (paving, concrete, sod, ...)
};

/// Where the geometry of a proposal comes from
enum class PDFAutoTakeoffSource
{
    Lines,      ///< Stroked lines (runs)
    Fill,       ///< Filled shapes (solid hatches, also hatches drawn as many small triangles)
    Hatch       ///< Pattern of many small lines or dots (hatch exploded by CAD), its outline
};

/// Line type of a run. CAD programs write dashed line types into PDF as
/// separate short lines, so the dashes are found by their geometry.
enum class PDFAutoTakeoffLineStyle
{
    Continuous,
    Dashed
};

/// Settings of the automatic takeoff. All lengths are in the page units (points
/// of the paper), the areas in the square page units.
struct PDF4QTLIBCORESHARED_EXPORT PDFAutoTakeoffSettings
{
    PDFReal joinTolerance = 0.75;           ///< Ends of lines closer than this are joined
    PDFReal gapTolerance = 14.0;            ///< Largest gap of a dashed line (between collinear pieces)
    PDFReal minimalRunLength = 36.0;        ///< Shorter runs are not proposed (symbols, text drawn by lines)
    PDFReal minimalArea = 144.0;            ///< Smaller areas are not proposed (1/6 x 1/6 in)
    PDFReal hatchClosing = 0.0;             ///< Elements of a hatch are grown and shrunk back by this distance, 0 = automatic (3/4 of their spacing)
    int minimalHatchElements = 30;          ///< A hatch has at least so many elements
    PDFReal doubleLineDistance = 4.0;       ///< A run lying along a longer run of the proposal closer than this is its second line (two faces of a curb), 0 = not looked for
    bool findRuns = true;
    bool findAreas = true;
};

/// One run (a polyline) or one area (an outline with holes) of a proposal
struct PDF4QTLIBCORESHARED_EXPORT PDFAutoTakeoffPiece
{
    std::vector<QPointF> points;                ///< Run: points of the polyline, area: outline (not closed)
    std::vector<std::vector<QPointF>> holes;    ///< Holes of an area (not closed)
    bool isClosed = false;                      ///< A run going around (the first point follows the last one)
    PDFReal value = 0.0;                        ///< Length of a run, area without the holes (page units)
    int gapCount = 0;                           ///< Gaps of a dashed run, which were bridged
    PDFReal gapLength = 0.0;                    ///< Length of the bridged gaps (a part of the value)
    bool isSecondLine = false;                  ///< A run drawn along a longer run of the proposal (the second face of a curb, of a trench): the length would be taken twice
    bool isMeasured = false;                    ///< A measured markup of the page lies on the piece already (\p PDFAutoTakeoff::markMeasuredPieces)

    QRectF getBoundingRect() const;
};

/// Proposal of the automatic takeoff: all runs or areas of a page drawn
/// the same way (the same layer, color, line width and line style). The user
/// reviews the proposals and turns the accepted ones into measured markups
/// of a takeoff item.
struct PDF4QTLIBCORESHARED_EXPORT PDFAutoTakeoffProposal
{
    PDFAutoTakeoffKind kind = PDFAutoTakeoffKind::Run;
    PDFAutoTakeoffSource source = PDFAutoTakeoffSource::Lines;
    PDFAutoTakeoffLineStyle lineStyle = PDFAutoTakeoffLineStyle::Continuous;
    PDFInteger pageIndex = -1;
    QString layer;                  ///< Name of the layer (optional content group), empty without a layer
    QColor color;                   ///< Color of the lines (runs) or of the fill (areas)
    PDFReal lineWidth = 0.0;        ///< Width of the lines on the page (0 = hairline)
    int pathCount = 0;              ///< Count of the drawn lines / shapes the proposal is made of
    bool isSuggested = false;       ///< The layer name suggests a takeoff (CONDUIT, TRENCH, PAVING, ...)
    std::vector<PDFAutoTakeoffPiece> pieces;

    /// Sum of the values of the pieces (page units)
    PDFReal getTotal() const;

    /// Count of the pieces, which are the second line of a double line
    int getSecondLineCount() const;

    /// Count of the pieces measured by a markup already
    int getMeasuredCount() const;

    /// Key of the way the proposal is drawn (the same on all sheets of a set),
    /// used to remember the takeoff item chosen for it
    QString getKey() const;

    /// Description for the user ("Layer P-CURB, gray line 0.72 pt, dashed")
    QString getDescription() const;

    /// Name of a new takeoff item for the proposal ("Curb", "Dashed Red Line")
    QString getSuggestedName() const;
};

using PDFAutoTakeoffProposals = std::vector<PDFAutoTakeoffProposal>;

/// Automatic first pass of a takeoff. The vector content of a page is read
/// (lines and fills with their layer, color and line width) and grouped by
/// the way it is drawn. Each group gives a proposal:
///   - runs: lines of the group joined at their ends into polylines, pieces
///     of dashed lines joined across their gaps (CAD writes a dashed line type
///     as separate dashes),
///   - areas of fills: filled shapes of the group united (a solid hatch is
///     often written as many triangles),
///   - areas of hatches: patterns of many small lines or dots (an exploded
///     hatch) closed into their outline (the elements grown by the half of
///     their spacing, united and shrunk back).
/// Nothing is written into the document, the caller creates the markups of
/// the accepted proposals.
class PDF4QTLIBCORESHARED_EXPORT PDFAutoTakeoff
{
public:
    PDFAutoTakeoff() = delete;

    /// Finds the proposals of a page (sorted: suggested first, then by the
    /// kind and by the total value)
    /// \param document Document
    /// \param pageIndex Index of the page
    /// \param settings Settings
    /// \param operationControl Cancellation (can be nullptr)
    static PDFAutoTakeoffProposals findProposals(const PDFDocument* document,
                                                 PDFInteger pageIndex,
                                                 const PDFAutoTakeoffSettings& settings,
                                                 const PDFOperationControl* operationControl = nullptr);

    /// A drawn path read from the page content (page coordinates)
    struct DrawnPath
    {
        std::vector<QPolygonF> subpaths;    ///< Flattened subpaths (a closed subpath repeats its first point)
        bool isStroked = false;
        bool isFilled = false;
        bool isShading = false;             ///< Filled by a shading pattern
        Qt::FillRule fillRule = Qt::WindingFill;
        QColor strokeColor;
        QColor fillColor;
        PDFReal lineWidth = 0.0;            ///< Width of the line on the page
        QString layer;
    };

    /// Reads the drawn paths of the page (text and images are left out)
    static std::vector<DrawnPath> readPaths(const PDFDocument* document, PDFInteger pageIndex, const PDFOperationControl* operationControl = nullptr);

    /// Creates the proposals from the drawn paths of a page
    /// \param paths Drawn paths
    /// \param pageRect Rectangle of the page (frames of the whole page are left out)
    /// \param pageIndex Index of the page (written into the proposals)
    /// \param settings Settings
    /// \param operationControl Cancellation (can be nullptr)
    static PDFAutoTakeoffProposals createProposals(const std::vector<DrawnPath>& paths,
                                                   const QRectF& pageRect,
                                                   PDFInteger pageIndex,
                                                   const PDFAutoTakeoffSettings& settings,
                                                   const PDFOperationControl* operationControl = nullptr);

    /// Joins lines into runs. Lines are split into segments (repeated segments
    /// are removed, lines drawn over each other are split at the ends of the
    /// other line, so their common part is taken once), the segments are joined
    /// at their ends closer than the join tolerance, a run ends at a junction of
    /// three or more lines. Then the free ends of the runs are joined across a gap
    /// up to the gap tolerance, when both runs continue in the direction of the
    /// gap (dashes of a dashed line). Only the gaps of a dashed line are bridged
    /// (\p isDashedRun) - an opening of a continuous line (a driveway in a curb)
    /// is not a part of its length, the line is two runs.
    /// \param lines Lines (polylines)
    /// \param joinTolerance Ends closer than this are joined
    /// \param gapTolerance Largest gap of a dashed line (0 = gaps are not bridged)
    /// \param dots Lines shorter than the join tolerance touching nothing (dots), can be nullptr
    static std::vector<PDFAutoTakeoffPiece> joinLines(const std::vector<std::vector<QPointF>>& lines,
                                                      PDFReal joinTolerance,
                                                      PDFReal gapTolerance,
                                                      std::vector<QPointF>* dots = nullptr);

    /// Returns true, if the bridged gaps of the run are the gaps of a dashed line:
    /// they are at least a tenth of its length, and there are more of them, or the
    /// dashes are short (not longer than 8 gaps together)
    static bool isDashedRun(const PDFAutoTakeoffPiece& piece);

    /// Marks the runs drawn along a longer run of the pieces closer than the
    /// distance (\p PDFAutoTakeoffPiece::isSecondLine): a curb, a trench or a duct
    /// drawn by its two faces is one length, not two.
    /// \param pieces Runs
    /// \param distance Largest distance of the two lines
    /// \returns Count of the marked runs
    static int markSecondLines(std::vector<PDFAutoTakeoffPiece>& pieces, PDFReal distance);

    /// Marks the pieces, on which a measured markup of their page lies already
    /// (\p PDFAutoTakeoffPiece::isMeasured): runs along a line or a polyline
    /// markup, areas with the outline of a polygon markup. The markups created by
    /// an earlier pass of the automatic takeoff are found this way.
    /// \param proposals Proposals
    /// \param document Document
    /// \param tolerance Largest distance of the piece from the markup
    /// \returns Count of the marked pieces
    static int markMeasuredPieces(PDFAutoTakeoffProposals& proposals, const PDFDocument* document, PDFReal tolerance = 1.0);

    /// Returns true, if the polyline lies along the other polyline: nine tenths
    /// of its length are closer to the other polyline than the distance
    static bool isAlong(const std::vector<QPointF>& points,
                        bool isClosed,
                        const std::vector<QPointF>& otherPoints,
                        bool isOtherClosed,
                        PDFReal distance);

    /// Unites the filled polygons into areas with holes. Areas smaller than
    /// the minimal area are left out.
    static std::vector<PDFAutoTakeoffPiece> uniteFills(const std::vector<std::vector<QPolygonF>>& fills,
                                                       const std::vector<Qt::FillRule>& fillRules,
                                                       PDFReal minimalArea);

    /// Closes the elements of a hatch (lines, dots, small filled shapes) into areas:
    /// elements are grown by the distance, united and shrunk back by the distance.
    /// Areas smaller than the minimal area are left out.
    /// \param elements Lines of the hatch (open polylines, a dot is a single point)
    /// \param polygons Filled shapes of the hatch (closed polygons)
    /// \param distance Distance (at least the half of the spacing of the elements)
    /// \param minimalArea Minimal area
    static std::vector<PDFAutoTakeoffPiece> closeHatch(const std::vector<std::vector<QPointF>>& elements,
                                                       const std::vector<QPolygonF>& polygons,
                                                       PDFReal distance,
                                                       PDFReal minimalArea);

    /// Estimates the spacing of the elements of a hatch (typical distance of
    /// an element to the nearest other element)
    static PDFReal estimateHatchSpacing(const std::vector<std::vector<QPointF>>& elements);

    /// Returns the elements of a proposal of the stroked lines (the lines joined
    /// at their touching ends, no gaps bridged)
    static std::vector<std::vector<QPointF>> getElements(const std::vector<std::vector<QPointF>>& lines, PDFReal joinTolerance);

    /// Returns true, if the elements look like a hatch: many elements of a similar
    /// length (dots, short dashes), or many lines of one or two directions
    static bool isHatchLike(const std::vector<std::vector<QPointF>>& elements, int minimalElements);

    /// Returns true, if the name of the layer suggests a takeoff of the kind
    static bool isSuggestedLayer(const QString& layer, PDFAutoTakeoffKind kind);

    /// Returns true, if the name of the layer is a hatch layer ("P-DRIVEWAY-HATCH")
    static bool isHatchLayer(const QString& layer);

    /// Returns the name of a color for the user ("red", "dark gray", ...)
    static QString getColorName(const QColor& color);

    /// Returns the length of the polyline
    static PDFReal getPolylineLength(const std::vector<QPointF>& points, bool isClosed = false);

    /// Returns the area of the polygon (positive)
    static PDFReal getPolygonArea(const std::vector<QPointF>& points);

    /// Simplifies the polyline (Ramer-Douglas-Peucker), the end points stay
    static std::vector<QPointF> simplify(const std::vector<QPointF>& points, PDFReal tolerance);
};

}   // namespace pdf

#endif // PDFAUTOTAKEOFF_H
