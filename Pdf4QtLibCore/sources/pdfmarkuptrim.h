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

#ifndef PDFMARKUPTRIM_H
#define PDFMARKUPTRIM_H

#include "pdfglobal.h"
#include "pdfobject.h"
#include "pdfmarkupcolumns.h"

#include <QPointF>

#include <optional>
#include <vector>

namespace pdf
{
class PDFObjectStorage;
class PDFDocumentBuilder;

/// Trimming of the markups at the edges of other markups, as the command TRIM
/// of a CAD application: the piece of a line between its two nearest crossings
/// with the cutting edges is removed. Lines, arrows, polylines, freehand
/// drawings and measured lengths can be trimmed. A trimmed outline (rectangle,
/// circle, polygon) becomes an open polyline. When the middle of a line is
/// removed, the line is split into two markups with the same style, layer and
/// takeoff item. The measured values follow the new geometry.
///
/// A place on a path is given by its distance from the start of the path. All
/// coordinates are in the default user space of the page.
class PDF4QTLIBCORESHARED_EXPORT PDFMarkupTrim
{
public:
    PDFMarkupTrim() = delete;

    /// How the markup is trimmed
    enum class Kind
    {
        NotTrimmed,     ///< The markup can't be trimmed, see \p Refusal
        Line,           ///< Line annotation
        Polyline,       ///< Open polyline
        Outline,        ///< Closed shape, it becomes an open polyline
        Ink             ///< Freehand drawing, its strokes are trimmed
    };

    /// Reason, why the markup can't be trimmed
    enum class Refusal
    {
        None,
        Shape,          ///< The markup is not made of lines (text, stamp, note)
        Area,           ///< Measured area or perimeter, it would not be closed any more
        Angle,          ///< Measured angle
        Cloud,          ///< Revision cloud
        Space,          ///< Space of the takeoff
        Count,          ///< Count marker
        Layout          ///< Joists or a grid, they follow their area
    };

    struct PDF4QTLIBCORESHARED_EXPORT Path
    {
        std::vector<QPointF> points;    ///< Points without repeated ones, the closing point is not repeated
        bool isClosed = false;

        bool isValid() const { return points.size() >= (isClosed ? 3 : 2); }

        /// Returns the length of the path (with the closing segment)
        PDFReal getLength() const;
    };

    using Paths = std::vector<Path>;

    /// Geometry of a markup, as it is drawn
    struct Markup
    {
        PDFObjectReference annotation;
        Kind kind = Kind::NotTrimmed;
        Refusal refusal = Refusal::Shape;
        Paths paths;                ///< Lines of the markup (empty for a text, a stamp, ...)
        bool isEdge = false;        ///< The lines of the markup trim other markups
        bool isExtendable = false;  ///< The ends of the markup can be extended

        bool isTrimmable() const { return kind != Kind::NotTrimmed; }
    };

    /// Piece of a path. The end of a piece of a closed path, which contains
    /// the first point of the path, is greater than the length of the path.
    struct Piece
    {
        size_t path = 0;
        PDFReal from = 0.0;
        PDFReal to = 0.0;
    };

    using Pieces = std::vector<Piece>;

    /// Nearest place of a path
    struct Place
    {
        size_t path = 0;
        PDFReal position = 0.0;
        PDFReal distance = 0.0;
    };

    /// Extension of an open path
    struct Extension
    {
        size_t path = 0;
        bool isStart = false;       ///< The start of the path is extended (otherwise its end)
        QPointF from;               ///< Current end point
        QPointF to;                 ///< New end point
    };

    /// Result of a trimming of a markup
    struct Result
    {
        bool isChanged = false;
        bool isRemoved = false;                     ///< Nothing was left, the markup was removed
        std::vector<PDFObjectReference> markups;    ///< Remaining markups (the first one is the original one)
    };

    /// Reads the geometry of the markup
    static Markup getMarkup(const PDFObjectStorage* storage, PDFObjectReference annotation);

    /// Returns the place of the paths nearest to the point, if it lies within the tolerance
    static std::optional<Place> findPlace(const Paths& paths, const QPointF& point, PDFReal tolerance);

    /// Returns the point of the path at the position
    static QPointF getPoint(const Path& path, PDFReal position);

    /// Returns the points of the piece of the path
    static std::vector<QPointF> getPiecePoints(const Path& path, PDFReal from, PDFReal to);

    /// Returns the positions (ascending), at which the path is crossed or touched by
    /// the edges. Edges, which lie on the path, do not cut it, and the ends of an open
    /// path are not returned.
    /// \param path Path
    /// \param edges Edges
    /// \param isCutByItself The path crossing itself is its own edge
    static std::vector<PDFReal> findCuts(const Path& path, const std::vector<const Path*>& edges, bool isCutByItself = true);

    /// Returns the positions (ascending), at which the path is crossed by the polyline
    static std::vector<PDFReal> findCrossings(const Path& path, const std::vector<QPointF>& polyline);

    /// Returns the piece of the path between the cuts nearest to the position.
    /// Returns nothing for a path without a cut and for a closed path, which
    /// has a single cut (a closed path must be cut at two places).
    static std::optional<Piece> findPiece(const Path& path, const std::vector<PDFReal>& cuts, PDFReal position);

    /// Returns the piece with the whole path
    static Piece getWholePiece(const Path& path);

    /// Returns the parts of the path, which are left, when the pieces are removed
    static std::vector<std::vector<QPointF>> getRemainingParts(const Path& path, const Pieces& pieces);

    /// Returns the extension of the end of the path nearer to the position to the nearest
    /// edge in the direction of the last segment, or nothing, when there is no edge
    static std::optional<Extension> findExtension(const Path& path, PDFReal position, const std::vector<const Path*>& edges);

    /// Removes the pieces from the markup. The first remaining part stays in the
    /// markup, the other ones are new markups (without its comments).
    /// \param builder Builder
    /// \param markup Geometry of the markup, as it is in the builder
    /// \param pieces Removed pieces
    /// \param columns Custom columns of the markups, see \p PDFTakeoffRuns::clearQuantitiesOfWholeMarkup
    static Result trim(PDFDocumentBuilder* builder, const Markup& markup, const Pieces& pieces, const PDFMarkupColumns& columns);

    /// Extends the markup
    /// \returns true, if the markup has been changed
    static bool extend(PDFDocumentBuilder* builder, const Markup& markup, const Extension& extension);

    /// Lines nearer than this touch each other (page units). The points of the markups
    /// are snapped to the lines, a trimmed line ends exactly at its edge.
    static constexpr PDFReal TOUCH_TOLERANCE = 0.05;
};

}   // namespace pdf

#endif // PDFMARKUPTRIM_H
