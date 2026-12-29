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

#include "pdfdynamicfill.h"
#include "pdfpainter.h"

#include "clipper2/clipper.h"

#include <QImage>
#include <QLineF>
#include <QPainter>

#include <algorithm>
#include <tuple>

#include <cmath>

namespace pdf
{

/// Conversions between the page coordinates and the integer coordinates of Clipper2
class PDFDynamicFillHelper
{
public:
    PDFDynamicFillHelper() = delete;

    /// Integer units per page unit - a grid of 0.001 pt, far below anything,
    /// which can be measured on a sheet, and the coordinates of the largest
    /// sheets stay far inside of the range of Clipper2.
    static constexpr PDFReal SCALE = 1000.0;

    /// Tolerance of the merging of the parts touching each other (page units)
    static constexpr PDFReal MERGE_TOLERANCE = 0.01;

    /// Tolerance of the simplification of the boundary (page units)
    static constexpr PDFReal SIMPLIFY_TOLERANCE = 0.01;

    /// Miter limit of the growing of the face back onto the lines. It keeps
    /// exact corners down to an angle of about 6 degrees.
    static constexpr PDFReal GROW_MITER_LIMIT = 20.0;

    static Clipper2Lib::Point64 toPoint(QPointF point)
    {
        return Clipper2Lib::Point64(std::llround(point.x() * SCALE), std::llround(point.y() * SCALE));
    }

    static QPointF fromPoint(const Clipper2Lib::Point64& point)
    {
        return QPointF(PDFReal(point.x) / SCALE, PDFReal(point.y) / SCALE);
    }

    static Clipper2Lib::Path64 toPath(const QPolygonF& polygon)
    {
        Clipper2Lib::Path64 path;
        path.reserve(polygon.size());

        for (const QPointF& point : polygon)
        {
            Clipper2Lib::Point64 converted = toPoint(point);
            if (path.empty() || path.back() != converted)
            {
                path.push_back(converted);
            }
        }

        return path;
    }

    static QPolygonF fromPath(const Clipper2Lib::Path64& path)
    {
        QPolygonF polygon;
        polygon.reserve(qsizetype(path.size()));

        for (const Clipper2Lib::Point64& point : path)
        {
            polygon << fromPoint(point);
        }

        return polygon;
    }

    static Clipper2Lib::Rect64 toRect(const QRectF& rect)
    {
        return Clipper2Lib::Rect64(std::llround(rect.left() * SCALE), std::llround(rect.top() * SCALE),
                                   std::llround(rect.right() * SCALE), std::llround(rect.bottom() * SCALE));
    }

    /// Returns paths of the region - outer boundaries counter clockwise, holes clockwise
    static Clipper2Lib::Paths64 toPaths(const PDFDynamicFillRegion& region)
    {
        Clipper2Lib::Paths64 paths;

        for (const PDFDynamicFillRegion::Part& part : region.getParts())
        {
            paths.push_back(toPath(part.outer));

            for (const QPolygonF& hole : part.holes)
            {
                paths.push_back(toPath(hole));
            }
        }

        return paths;
    }

    /// Converts a tree of polygons (outer boundaries and holes) to the parts of a region
    static void addParts(const Clipper2Lib::PolyPath64& node, std::vector<PDFDynamicFillRegion::Part>& parts)
    {
        for (const auto& child : node)
        {
            PDFDynamicFillRegion::Part part;
            part.outer = fromPath(Clipper2Lib::SimplifyPath(child->Polygon(), SIMPLIFY_TOLERANCE * SCALE, true));

            for (const auto& hole : *child)
            {
                part.holes.push_back(fromPath(Clipper2Lib::SimplifyPath(hole->Polygon(), SIMPLIFY_TOLERANCE * SCALE, true)));

                // Islands inside of the holes are separate parts
                addParts(*hole, parts);
            }

            parts.push_back(std::move(part));
        }
    }

    static PDFDynamicFillRegion createRegion(const Clipper2Lib::PolyTree64& tree)
    {
        std::vector<PDFDynamicFillRegion::Part> parts;
        addParts(tree, parts);

        PDFDynamicFillRegion region;
        region.setParts(std::move(parts));
        return region;
    }

    /// Unites the paths and removes the gaps of zero width between the parts,
    /// which touch each other (the boundaries of two areas, which are
    /// separated by a line, lie both on the center line of it)
    static PDFDynamicFillRegion createMergedRegion(const Clipper2Lib::Paths64& paths)
    {
        const double delta = MERGE_TOLERANCE * SCALE;
        Clipper2Lib::Paths64 grown = Clipper2Lib::InflatePaths(paths, delta, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, GROW_MITER_LIMIT);

        Clipper2Lib::ClipperOffset offset(GROW_MITER_LIMIT);
        offset.AddPaths(grown, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon);

        Clipper2Lib::PolyTree64 tree;
        offset.Execute(-delta, tree);
        return createRegion(tree);
    }

    /// Finds the polygon (not a hole) of the tree, which contains the point
    /// and none of its holes contains it
    static const Clipper2Lib::PolyPath64* findFace(const Clipper2Lib::PolyPath64& node, const Clipper2Lib::Point64& point)
    {
        for (const auto& child : node)
        {
            if (Clipper2Lib::PointInPolygon(point, child->Polygon()) != Clipper2Lib::PointInPolygonResult::IsInside)
            {
                continue;
            }

            for (const auto& hole : *child)
            {
                if (Clipper2Lib::PointInPolygon(point, hole->Polygon()) != Clipper2Lib::PointInPolygonResult::IsOutside)
                {
                    // The point lies in the hole, so it can lie in an island inside of it
                    return findFace(*hole, point);
                }
            }

            return child.get();
        }

        return nullptr;
    }

    /// Returns true, if some vertex of the path lies on the border of the rectangle
    static bool isTouchingBorder(const Clipper2Lib::Path64& path, const Clipper2Lib::Rect64& rect)
    {
        for (const Clipper2Lib::Point64& point : path)
        {
            if (point.x <= rect.left + 1 || point.x >= rect.right - 1 || point.y <= rect.top + 1 || point.y >= rect.bottom - 1)
            {
                return true;
            }
        }

        return false;
    }

    /// Returns the squared distance of two segments
    static PDFReal getSegmentDistanceSquared(QPointF a1, QPointF a2, QPointF b1, QPointF b2)
    {
        auto pointSegment = [](QPointF p, QPointF s1, QPointF s2)
        {
            const QPointF d = s2 - s1;
            const PDFReal lengthSquared = QPointF::dotProduct(d, d);
            PDFReal t = lengthSquared > 0.0 ? QPointF::dotProduct(p - s1, d) / lengthSquared : 0.0;
            t = qBound(0.0, t, 1.0);
            const QPointF v = p - (s1 + d * t);
            return QPointF::dotProduct(v, v);
        };

        // Crossing segments have zero distance
        auto cross = [](QPointF o, QPointF a, QPointF b) { return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x()); };
        const PDFReal d1 = cross(b1, b2, a1);
        const PDFReal d2 = cross(b1, b2, a2);
        const PDFReal d3 = cross(a1, a2, b1);
        const PDFReal d4 = cross(a1, a2, b2);
        if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0)))
        {
            return 0.0;
        }

        return qMin(qMin(pointSegment(a1, b1, b2), pointSegment(a2, b1, b2)), qMin(pointSegment(b1, a1, a2), pointSegment(b2, a1, a2)));
    }

    /// Finds the polylines, which form small islands, far from all other lines -
    /// symbols, labels drawn by lines, dots of hatches. Such an island can be
    /// neither a part of the boundary, nor a cutout, so it is left out, which
    /// makes the search much faster on dense sheets. Polylines, whose segments
    /// are nearer than the gap tolerance, are connected (in crowded places all
    /// of them are connected without the check, so an island is never found wrongly).
    /// \param polylines Polylines
    /// \param halfGap Half of the gap tolerance
    /// \param minimalArea Islands with the bounding box larger than this area are kept
    /// \param point Point clicked by the user (an island around it is kept)
    static std::vector<bool> findSmallIslands(const std::vector<const QPolygonF*>& polylines, PDFReal halfGap, PDFReal minimalArea, QPointF point)
    {
        const size_t count = polylines.size();
        std::vector<bool> result(count, false);

        if (count < 64)
        {
            return result;
        }

        QRectF bounds;
        std::vector<QRectF> boundingRects(count);
        for (size_t i = 0; i < count; ++i)
        {
            boundingRects[i] = polylines[i]->boundingRect();
            bounds = bounds.united(boundingRects[i]);
        }

        // Union find of the polylines
        std::vector<size_t> parents(count);
        for (size_t i = 0; i < count; ++i)
        {
            parents[i] = i;
        }
        auto find = [&parents](size_t i)
        {
            while (parents[i] != i)
            {
                parents[i] = parents[parents[i]];
                i = parents[i];
            }
            return i;
        };
        auto unite = [&parents, &find](size_t a, size_t b)
        {
            a = find(a);
            b = find(b);
            if (a != b)
            {
                parents[qMax(a, b)] = qMin(a, b);
            }
        };

        // Segments are put into the cells of a grid, which they touch, when
        // they are thickened by their reach, so two segments, whose thickened
        // lines can touch, share a cell
        const PDFReal reach = 2.0 * halfGap;
        const PDFReal cellSize = qMax(4.0 * reach, qMax(bounds.width(), bounds.height()) / 2048.0);
        const int columns = qMax(1, int(std::ceil(bounds.width() / cellSize)) + 1);
        const int rows = qMax(1, int(std::ceil(bounds.height() / cellSize)) + 1);

        struct Entry
        {
            uint32_t cell;
            uint32_t polyline;
            uint32_t vertex;
        };
        std::vector<Entry> entries;

        for (size_t i = 0; i < count; ++i)
        {
            const QPolygonF& polyline = *polylines[i];
            for (qsizetype j = 1; j < polyline.size(); ++j)
            {
                // Long segments are divided into pieces not longer than a cell
                const QPointF p1 = polyline[j - 1];
                const QPointF p2 = polyline[j];
                const int pieceCount = qBound(1, int(std::ceil(QLineF(p1, p2).length() / cellSize)), 1 << 20);

                for (int piece = 0; piece < pieceCount; ++piece)
                {
                    const QPointF q1 = p1 + (p2 - p1) * (PDFReal(piece) / pieceCount);
                    const QPointF q2 = p1 + (p2 - p1) * (PDFReal(piece + 1) / pieceCount);
                    const QRectF pieceRect = QRectF(q1, q2).normalized().adjusted(-reach, -reach, reach, reach);
                    const int column1 = qBound(0, int((pieceRect.left() - bounds.left()) / cellSize), columns - 1);
                    const int column2 = qBound(0, int((pieceRect.right() - bounds.left()) / cellSize), columns - 1);
                    const int row1 = qBound(0, int((pieceRect.top() - bounds.top()) / cellSize), rows - 1);
                    const int row2 = qBound(0, int((pieceRect.bottom() - bounds.top()) / cellSize), rows - 1);

                    for (int row = row1; row <= row2; ++row)
                    {
                        for (int column = column1; column <= column2; ++column)
                        {
                            entries.push_back(Entry{ uint32_t(row * columns + column), uint32_t(i), uint32_t(j) });
                        }
                    }
                }
            }
        }

        std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return std::tie(a.cell, a.polyline, a.vertex) < std::tie(b.cell, b.polyline, b.vertex); });
        entries.erase(std::unique(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.cell == b.cell && a.polyline == b.polyline && a.vertex == b.vertex; }), entries.end());

        constexpr size_t MAXIMAL_CHECKED_CELL_SIZE = 48;
        // The thickened lines reach up to twice the half of the gap tolerance from
        // the center line (corners of the square ends and mitered joins)
        const PDFReal maximalDistanceSquared = 16.0 * halfGap * halfGap;

        for (size_t begin = 0; begin < entries.size();)
        {
            size_t end = begin + 1;
            while (end < entries.size() && entries[end].cell == entries[begin].cell)
            {
                ++end;
            }

            if (end - begin > MAXIMAL_CHECKED_CELL_SIZE)
            {
                // Crowded cell, all of its polylines are connected
                for (size_t k = begin + 1; k < end; ++k)
                {
                    unite(entries[begin].polyline, entries[k].polyline);
                }
            }
            else
            {
                for (size_t a = begin; a < end; ++a)
                {
                    for (size_t b = a + 1; b < end; ++b)
                    {
                        const Entry& entryA = entries[a];
                        const Entry& entryB = entries[b];
                        if (find(entryA.polyline) == find(entryB.polyline))
                        {
                            continue;
                        }

                        const QPolygonF& polylineA = *polylines[entryA.polyline];
                        const QPolygonF& polylineB = *polylines[entryB.polyline];
                        if (getSegmentDistanceSquared(polylineA[entryA.vertex - 1], polylineA[entryA.vertex], polylineB[entryB.vertex - 1], polylineB[entryB.vertex]) <= maximalDistanceSquared)
                        {
                            unite(entryA.polyline, entryB.polyline);
                        }
                    }
                }
            }

            begin = end;
        }

        // Bounding boxes of the islands
        std::vector<QRectF> islandRects(count);
        for (size_t i = 0; i < count; ++i)
        {
            const size_t root = find(i);
            islandRects[root] = islandRects[root].isNull() ? boundingRects[i] : islandRects[root].united(boundingRects[i]);
        }

        for (size_t i = 0; i < count; ++i)
        {
            const QRectF islandRect = islandRects[find(i)].adjusted(-reach, -reach, reach, reach);
            result[i] = islandRect.width() * islandRect.height() < minimalArea && !islandRect.contains(point);
        }

        return result;
    }

    /// Value of the pixels of the found area in the raster
    static constexpr uchar FACE_VALUE = 128;

    static QPoint toPixel(QPointF point)
    {
        return QPoint(int(std::floor(point.x())), int(std::floor(point.y())));
    }

    static void preparePainter(QPainter& painter, const QTransform& matrix, PDFReal lineWidth)
    {
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setTransform(matrix);
        painter.setPen(QPen(Qt::white, lineWidth, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.setBrush(Qt::NoBrush);
    }

    /// Fills the area of the empty pixels around the pixel (8-connectivity, so the
    /// area is rather larger, than smaller). Returns false, if the pixel is not empty.
    static bool floodFill(QImage& image, QPoint pixel, QRect& faceRect, bool& isTouchingBorder)
    {
        const int width = image.width();
        const int height = image.height();

        if (!image.rect().contains(pixel) || image.constScanLine(pixel.y())[pixel.x()] != 0)
        {
            return false;
        }

        int left = pixel.x();
        int right = pixel.x();
        int top = pixel.y();
        int bottom = pixel.y();

        // Scanline fill, the stack holds the seeds of the spans
        std::vector<QPoint> stack;
        stack.push_back(pixel);

        while (!stack.empty())
        {
            const QPoint seed = stack.back();
            stack.pop_back();

            uchar* line = image.scanLine(seed.y());
            if (line[seed.x()] != 0)
            {
                continue;
            }

            int x1 = seed.x();
            while (x1 > 0 && line[x1 - 1] == 0)
            {
                --x1;
            }

            int x2 = seed.x();
            while (x2 < width - 1 && line[x2 + 1] == 0)
            {
                ++x2;
            }

            std::fill(line + x1, line + x2 + 1, FACE_VALUE);
            left = qMin(left, x1);
            right = qMax(right, x2);
            top = qMin(top, seed.y());
            bottom = qMax(bottom, seed.y());

            // Spans of the neighbouring lines (diagonal neighbours included)
            for (int y : { seed.y() - 1, seed.y() + 1 })
            {
                if (y < 0 || y >= height)
                {
                    continue;
                }

                const uchar* neighbourLine = image.constScanLine(y);
                const int start = qMax(x1 - 1, 0);
                const int end = qMin(x2 + 1, width - 1);
                bool isInSpan = false;

                for (int x = start; x <= end; ++x)
                {
                    if (neighbourLine[x] == 0)
                    {
                        if (!isInSpan)
                        {
                            stack.emplace_back(x, y);
                            isInSpan = true;
                        }
                    }
                    else
                    {
                        isInSpan = false;
                    }
                }
            }
        }

        faceRect = QRect(QPoint(left, top), QPoint(right, bottom));
        isTouchingBorder = left <= 0 || top <= 0 || right >= width - 1 || bottom >= height - 1;
        return true;
    }

    /// Returns the count of the segments approximating a cubic curve with the given control points
    static int getCurveSegmentCount(QPointF p0, QPointF p1, QPointF p2, QPointF p3)
    {
        // Length of the control polygon is an upper bound of the length of the curve,
        // a segment of about 1.5 pt has a negligible error even for small arcs
        const PDFReal length = QLineF(p0, p1).length() + QLineF(p1, p2).length() + QLineF(p2, p3).length();
        if (!qIsFinite(length))
        {
            return 1;
        }

        return qBound(4, int(std::ceil(length / 1.5)), 64);
    }
};

/// Net area of an outline with cutouts
class PDFNetAreaHelper
{
public:
    PDFNetAreaHelper() = delete;

    /// Integer units per page unit, finer than the grid of the dynamic fill, so the
    /// areas typed and picked by the user do not change by the rounding
    static constexpr PDFReal SCALE = 1000000.0;

    /// The cutouts are grown by this distance (page units), when the perimeter is computed,
    /// so an edge lying on the outline is not left there as a sliver with two edges
    static constexpr PDFReal EDGE_TOLERANCE = 0.002;

    /// Returns the polygon as paths, which do not cross themselves (empty for a degenerated polygon)
    static Clipper2Lib::Paths64 toPaths(const QPolygonF& polygon)
    {
        Clipper2Lib::Path64 path;
        path.reserve(polygon.size());
        for (const QPointF& point : polygon)
        {
            path.emplace_back(std::llround(point.x() * SCALE), std::llround(point.y() * SCALE));
        }
        return Clipper2Lib::Union(Clipper2Lib::Paths64{ path }, Clipper2Lib::FillRule::NonZero);
    }

    /// Returns union of the cutouts
    static Clipper2Lib::Paths64 toPaths(const std::vector<QPolygonF>& polygons)
    {
        Clipper2Lib::Paths64 paths;
        for (const QPolygonF& polygon : polygons)
        {
            const Clipper2Lib::Paths64 polygonPaths = toPaths(polygon);
            paths.insert(paths.end(), polygonPaths.cbegin(), polygonPaths.cend());
        }
        return Clipper2Lib::Union(paths, Clipper2Lib::FillRule::NonZero);
    }

    static QPolygonF fromPath(const Clipper2Lib::Path64& path)
    {
        QPolygonF polygon;
        polygon.reserve(qsizetype(path.size()));
        for (const Clipper2Lib::Point64& point : path)
        {
            polygon << QPointF(PDFReal(point.x) / SCALE, PDFReal(point.y) / SCALE);
        }
        return polygon;
    }

    static PDFReal getLength(const Clipper2Lib::Paths64& paths)
    {
        PDFReal length = 0.0;
        for (const Clipper2Lib::Path64& path : paths)
        {
            length += PDFDynamicFillRegion::getClosedLength(fromPath(path));
        }
        return length;
    }
};

PDFDynamicFillRegion::Correction PDFDynamicFillRegion::getCorrection(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts)
{
    Correction correction;
    if (outline.size() < 3)
    {
        return correction;
    }

    PDFReal area = std::abs(getSignedArea(outline));
    PDFReal perimeter = getClosedLength(outline);
    for (const QPolygonF& cutout : cutouts)
    {
        area -= std::abs(getSignedArea(cutout));
        perimeter += getClosedLength(cutout);
    }

    const Clipper2Lib::Paths64 outlinePaths = PDFNetAreaHelper::toPaths(outline);
    const Clipper2Lib::Paths64 cutoutPaths = PDFNetAreaHelper::toPaths(cutouts);
    const Clipper2Lib::Paths64 netPaths = Clipper2Lib::Difference(outlinePaths, cutoutPaths, Clipper2Lib::FillRule::NonZero);
    const PDFReal netArea = Clipper2Lib::Area(netPaths) / (PDFNetAreaHelper::SCALE * PDFNetAreaHelper::SCALE);

    // Differences caused by the rounding of the coordinates are not corrected
    if (std::abs(netArea - area) > 2.0 * perimeter / PDFNetAreaHelper::SCALE)
    {
        correction.area = netArea - area;
    }

    if (!cutouts.empty())
    {
        const Clipper2Lib::Paths64 grownPaths = Clipper2Lib::InflatePaths(cutoutPaths, PDFNetAreaHelper::EDGE_TOLERANCE * PDFNetAreaHelper::SCALE, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon);
        const PDFReal netPerimeter = PDFNetAreaHelper::getLength(Clipper2Lib::Difference(outlinePaths, grownPaths, Clipper2Lib::FillRule::NonZero));
        if (std::abs(netPerimeter - perimeter) > 25.0 * PDFNetAreaHelper::EDGE_TOLERANCE * PDFReal(cutouts.size()))
        {
            correction.perimeter = netPerimeter - perimeter;
        }
    }

    return correction;
}

std::vector<QPolygonF> PDFDynamicFillRegion::getNetCutouts(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts)
{
    const Correction correction = getCorrection(outline, cutouts);
    if (cutouts.empty() || (correction.area == 0.0 && correction.perimeter == 0.0))
    {
        return cutouts;
    }

    const Clipper2Lib::Paths64 outlinePaths = PDFNetAreaHelper::toPaths(outline);
    auto clip = [&outlinePaths](const Clipper2Lib::Paths64& paths)
    {
        // Slivers (a cutout, which only touches the outline from outside) are not cutouts
        std::vector<QPolygonF> result;
        for (const Clipper2Lib::Path64& path : Clipper2Lib::Intersect(paths, outlinePaths, Clipper2Lib::FillRule::NonZero))
        {
            QPolygonF polygon = PDFNetAreaHelper::fromPath(path);
            if (std::abs(getSignedArea(polygon)) > PDFNetAreaHelper::EDGE_TOLERANCE * getClosedLength(polygon))
            {
                result.push_back(std::move(polygon));
            }
        }
        return result;
    };

    const Clipper2Lib::Paths64 cutoutPaths = PDFNetAreaHelper::toPaths(cutouts);
    if (std::all_of(cutoutPaths.cbegin(), cutoutPaths.cend(), [](const Clipper2Lib::Path64& path) { return Clipper2Lib::IsPositive(path); }))
    {
        return clip(cutoutPaths);
    }

    // The cutouts enclose an island of the area together, which can't be described by
    // a merged cutout, so they stay separate
    std::vector<QPolygonF> result;
    for (const QPolygonF& cutout : cutouts)
    {
        std::vector<QPolygonF> clippedCutouts = clip(PDFNetAreaHelper::toPaths(cutout));
        result.insert(result.end(), clippedCutouts.cbegin(), clippedCutouts.cend());
    }
    return result;
}

PDFReal PDFDynamicFillRegion::getSignedArea(const QPolygonF& polygon)
{
    PDFReal area = 0.0;
    const qsizetype count = polygon.size();

    for (qsizetype i = 0; i < count; ++i)
    {
        const QPointF& p1 = polygon[i];
        const QPointF& p2 = polygon[(i + 1) % count];
        area += p1.x() * p2.y() - p1.y() * p2.x();
    }

    return area * 0.5;
}

PDFReal PDFDynamicFillRegion::getClosedLength(const QPolygonF& polygon)
{
    PDFReal length = 0.0;
    const qsizetype count = polygon.size();

    if (count < 2)
    {
        return 0.0;
    }

    for (qsizetype i = 0; i < count; ++i)
    {
        length += QLineF(polygon[i], polygon[(i + 1) % count]).length();
    }

    return length;
}

PDFReal PDFDynamicFillRegion::getArea() const
{
    PDFReal area = 0.0;

    for (const Part& part : m_parts)
    {
        area += qAbs(getSignedArea(part.outer));

        for (const QPolygonF& hole : part.holes)
        {
            area -= qAbs(getSignedArea(hole));
        }
    }

    return area;
}

PDFReal PDFDynamicFillRegion::getOuterPerimeter() const
{
    PDFReal length = 0.0;

    for (const Part& part : m_parts)
    {
        length += getClosedLength(part.outer);
    }

    return length;
}

PDFReal PDFDynamicFillRegion::getHolesPerimeter() const
{
    PDFReal length = 0.0;

    for (const Part& part : m_parts)
    {
        for (const QPolygonF& hole : part.holes)
        {
            length += getClosedLength(hole);
        }
    }

    return length;
}

size_t PDFDynamicFillRegion::getHoleCount() const
{
    size_t count = 0;

    for (const Part& part : m_parts)
    {
        count += part.holes.size();
    }

    return count;
}

bool PDFDynamicFillRegion::contains(QPointF point) const
{
    for (const Part& part : m_parts)
    {
        if (!part.outer.containsPoint(point, Qt::OddEvenFill))
        {
            continue;
        }

        bool isInHole = false;
        for (const QPolygonF& hole : part.holes)
        {
            if (hole.containsPoint(point, Qt::OddEvenFill))
            {
                isInHole = true;
                break;
            }
        }

        if (!isInHole)
        {
            return true;
        }
    }

    return false;
}

QPainterPath PDFDynamicFillRegion::toPainterPath() const
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);

    for (const Part& part : m_parts)
    {
        path.addPolygon(part.outer);
        path.closeSubpath();

        for (const QPolygonF& hole : part.holes)
        {
            path.addPolygon(hole);
            path.closeSubpath();
        }
    }

    return path;
}

QRectF PDFDynamicFillRegion::getBoundingRect() const
{
    QRectF rect;

    for (const Part& part : m_parts)
    {
        rect = rect.united(part.outer.boundingRect());
    }

    return rect;
}

PDFDynamicFillRegion PDFDynamicFillRegion::unite(const PDFDynamicFillRegion& region1, const PDFDynamicFillRegion& region2)
{
    Clipper2Lib::Paths64 united = Clipper2Lib::Union(PDFDynamicFillHelper::toPaths(region1), PDFDynamicFillHelper::toPaths(region2), Clipper2Lib::FillRule::NonZero);
    return PDFDynamicFillHelper::createMergedRegion(united);
}

PDFDynamicFillRegion PDFDynamicFillRegion::subtract(const PDFDynamicFillRegion& region1, const PDFDynamicFillRegion& region2)
{
    Clipper2Lib::Paths64 difference = Clipper2Lib::Difference(PDFDynamicFillHelper::toPaths(region1), PDFDynamicFillHelper::toPaths(region2), Clipper2Lib::FillRule::NonZero);

    // Slivers along the common boundary (it lies on the center line of the same
    // line of the drawing in both regions) are removed by shrinking and growing
    const double delta = PDFDynamicFillHelper::MERGE_TOLERANCE * PDFDynamicFillHelper::SCALE;
    Clipper2Lib::Paths64 shrunk = Clipper2Lib::InflatePaths(difference, -delta, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, PDFDynamicFillHelper::GROW_MITER_LIMIT);

    Clipper2Lib::ClipperOffset offset(PDFDynamicFillHelper::GROW_MITER_LIMIT);
    offset.AddPaths(shrunk, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon);
    Clipper2Lib::PolyTree64 tree;
    offset.Execute(delta, tree);
    return PDFDynamicFillHelper::createRegion(tree);
}

PDFDynamicFill PDFDynamicFill::create(const PDFPrecompiledPage* compiledPage, QRectF pageBounds)
{
    PDFDynamicFill dynamicFill;
    dynamicFill.setPageBounds(pageBounds.normalized());

    if (compiledPage)
    {
        compiledPage->enumerateVectorPaths([&dynamicFill](const QPainterPath& path, const QTransform& matrix) { dynamicFill.addPath(path, matrix); });
    }

    return dynamicFill;
}

void PDFDynamicFill::addPath(const QPainterPath& path, const QTransform& matrix)
{
    QPolygonF polyline;
    QPointF currentPoint;
    const int elementCount = path.elementCount();

    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element& element = path.elementAt(i);

        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                addPolyline(std::move(polyline));
                polyline = QPolygonF();
                currentPoint = matrix.map(QPointF(element.x, element.y));
                polyline << currentPoint;
                break;

            case QPainterPath::LineToElement:
                currentPoint = matrix.map(QPointF(element.x, element.y));
                polyline << currentPoint;
                break;

            case QPainterPath::CurveToElement:
            {
                if (i + 2 >= elementCount)
                {
                    // Malformed path, curve must have two data elements
                    i = elementCount;
                    break;
                }

                const QPointF p0 = currentPoint;
                const QPointF p1 = matrix.map(QPointF(element.x, element.y));
                const QPointF p2 = matrix.map(QPointF(path.elementAt(i + 1).x, path.elementAt(i + 1).y));
                const QPointF p3 = matrix.map(QPointF(path.elementAt(i + 2).x, path.elementAt(i + 2).y));
                i += 2;

                const int segmentCount = PDFDynamicFillHelper::getCurveSegmentCount(p0, p1, p2, p3);
                for (int j = 1; j <= segmentCount; ++j)
                {
                    const PDFReal t = PDFReal(j) / segmentCount;
                    const PDFReal u = 1.0 - t;
                    polyline << ((j == segmentCount) ? p3 : u * u * u * p0 + 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t * p3);
                }

                currentPoint = p3;
                break;
            }

            default:
                break;
        }
    }

    addPolyline(std::move(polyline));
}

void PDFDynamicFill::addPolyline(QPolygonF polyline)
{
    if (polyline.size() < 2)
    {
        return;
    }

    for (const QPointF& point : polyline)
    {
        if (!qIsFinite(point.x()) || !qIsFinite(point.y()))
        {
            return;
        }
    }

    QRectF boundingRect = polyline.boundingRect();
    if (boundingRect.width() <= 0.0 && boundingRect.height() <= 0.0)
    {
        // A single point (for example a dot drawn by a round cap) encloses nothing
        return;
    }

    m_polylines.push_back(Polyline{ std::move(polyline), boundingRect });
    clearRasters();
}

PDFReal PDFDynamicFill::getMinimalHoleArea(PDFReal scaleFactor)
{
    constexpr PDFReal MINIMAL_AREA = 40.0;
    constexpr PDFReal MAXIMAL_AREA = 300.0;
    constexpr PDFReal GROUND_AREA_SQUARE_FEET = 25.0;

    if (scaleFactor <= 0.0)
    {
        return MAXIMAL_AREA;
    }

    // Feet on the ground of one unit of the page (1/72 inch)
    const PDFReal feetPerUnit = scaleFactor / (72.0 * 12.0);
    return qBound(MINIMAL_AREA, GROUND_AREA_SQUARE_FEET / (feetPerUnit * feetPerUnit), MAXIMAL_AREA);
}

PDFDynamicFill::Result PDFDynamicFill::findRegion(QPointF point, const Settings& settings) const
{
    return findRegion(point, settings, { });
}

PDFDynamicFill::Result PDFDynamicFill::findRegion(QPointF point, const Settings& settings, const std::vector<QPolygonF>& boundaries) const
{
    Result result;

    if (!m_pageBounds.isValid() || !m_pageBounds.contains(point) || !qIsFinite(point.x()) || !qIsFinite(point.y()))
    {
        result.status = Status::Invalid;
        return result;
    }

    if (m_polylines.empty() && boundaries.empty())
    {
        result.status = Status::NoGeometry;
        return result;
    }

    // Lines are thickened by the half of the gap tolerance, so gaps up to
    // the tolerance are closed by them
    const PDFReal halfGap = qMax(settings.gapTolerance * 0.5, 0.05);

    std::vector<Polyline> boundaryPolylines;
    for (const QPolygonF& boundary : boundaries)
    {
        if (boundary.size() >= 2)
        {
            boundaryPolylines.push_back(Polyline{ boundary, boundary.boundingRect() });
        }
    }

    std::vector<const Polyline*> allPolylines;
    allPolylines.reserve(m_polylines.size() + boundaryPolylines.size());
    for (const Polyline& polyline : m_polylines)
    {
        allPolylines.push_back(&polyline);
    }
    for (const Polyline& polyline : boundaryPolylines)
    {
        allPolylines.push_back(&polyline);
    }

    // Fast path: the area is first found in a raster of the page, in which the lines
    // are thinner, than the thickened lines of the exact computation, so the area
    // of the raster contains the exact area. Then only the lines, which touch the
    // area of the raster, are processed exactly, in a window around it.
    RasterFace rasterFace = findRasterFace(point, halfGap, boundaryPolylines);

    if (rasterFace.status == RasterFace::Status::NotClosed)
    {
        result.status = Status::NotClosed;
        result.window = m_pageBounds;
        return result;
    }

    if (rasterFace.status == RasterFace::Status::Found)
    {
        std::vector<const Polyline*> candidates;
        for (const Polyline* polyline : allPolylines)
        {
            if (rasterFace.isTouching(polyline->points, polyline->boundingRect))
            {
                candidates.push_back(polyline);
            }
        }

        result = findRegionInWindow(point, settings, candidates, rasterFace.window);
        if (result.status != Status::NotClosed)
        {
            return result;
        }

        // The exact area is larger, than the area of the raster - it should not
        // happen, but the exact computation is the reference, so it decides
    }

    // Exact computation in growing windows around the point
    PDFReal windowSize = qMax(settings.initialWindowSize, 20.0 * halfGap);

    while (true)
    {
        const QRectF window = QRectF(point.x() - windowSize * 0.5, point.y() - windowSize * 0.5, windowSize, windowSize).intersected(m_pageBounds);
        const bool isWholePage = window.contains(m_pageBounds);

        result = findRegionInWindow(point, settings, allPolylines, window);
        if (result.status != Status::NotClosed || isWholePage)
        {
            return result;
        }

        windowSize *= 3.0;
    }
}

PDFDynamicFill::Result PDFDynamicFill::findRegionInWindow(QPointF point, const Settings& settings, const std::vector<const Polyline*>& polylines, QRectF window) const
{
    Result result;
    result.window = window;

    const PDFReal halfGap = qMax(settings.gapTolerance * 0.5, 0.05);
    const double halfGapUnits = halfGap * PDFDynamicFillHelper::SCALE;
    const Clipper2Lib::Point64 clipperPoint = PDFDynamicFillHelper::toPoint(point);

    // Lines just outside of the window can close a gap inside of it
    const PDFReal margin = 2.0 * halfGap;
    const QRectF clipWindow = window.adjusted(-margin, -margin, margin, margin);

    std::vector<const QPolygonF*> selectedPolylines;
    for (const Polyline* polyline : polylines)
    {
        if (polyline->boundingRect.adjusted(-margin, -margin, margin, margin).intersects(clipWindow))
        {
            selectedPolylines.push_back(&polyline->points);
        }
    }

    const std::vector<bool> isSmallIsland = PDFDynamicFillHelper::findSmallIslands(selectedPolylines, halfGap, settings.minimalHoleArea, point);

    Clipper2Lib::Paths64 lines;
    lines.reserve(selectedPolylines.size());
    for (size_t i = 0; i < selectedPolylines.size(); ++i)
    {
        if (!isSmallIsland[i])
        {
            Clipper2Lib::Path64 path = PDFDynamicFillHelper::toPath(*selectedPolylines[i]);
            if (path.size() >= 2)
            {
                lines.push_back(std::move(path));
            }
        }
    }

    result.polylineCount = lines.size();

    const Clipper2Lib::Rect64 windowRect = PDFDynamicFillHelper::toRect(window);
    lines = Clipper2Lib::RectClipLines(PDFDynamicFillHelper::toRect(clipWindow), lines);

    // The ink: all lines thickened and united. Square ends make the
    // corners of lines, which meet in a corner, exact.
    Clipper2Lib::Paths64 ink = Clipper2Lib::InflatePaths(lines, halfGapUnits, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Square, 2.0);

    Clipper2Lib::Clipper64 clipper;
    clipper.AddSubject({ windowRect.AsPath() });
    clipper.AddClip(ink);
    Clipper2Lib::PolyTree64 faces;
    clipper.Execute(Clipper2Lib::ClipType::Difference, Clipper2Lib::FillRule::NonZero, faces);

    const Clipper2Lib::PolyPath64* face = PDFDynamicFillHelper::findFace(faces, clipperPoint);
    if (!face)
    {
        result.status = Status::PointOnLine;
        return result;
    }

    if (PDFDynamicFillHelper::isTouchingBorder(face->Polygon(), windowRect))
    {
        result.status = Status::NotClosed;
        return result;
    }

    // Grow the face back onto the center lines of the lines
    Clipper2Lib::Paths64 facePaths;
    facePaths.push_back(face->Polygon());
    for (const auto& hole : *face)
    {
        facePaths.push_back(hole->Polygon());
    }

    // The thickened lines have tiny steps at the joins of the segments of curves,
    // which would become spikes, if they were grown with mitered corners
    facePaths = Clipper2Lib::SimplifyPaths(facePaths, qMin(0.1, 0.2 * halfGap) * PDFDynamicFillHelper::SCALE, true);

    Clipper2Lib::ClipperOffset offset(PDFDynamicFillHelper::GROW_MITER_LIMIT);
    offset.AddPaths(facePaths, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon);
    Clipper2Lib::PolyTree64 grownTree;
    offset.Execute(halfGapUnits, grownTree);

    PDFDynamicFillRegion region = PDFDynamicFillHelper::createRegion(grownTree);

    PDFReal totalOuterArea = 0.0;
    for (const PDFDynamicFillRegion::Part& part : region.getParts())
    {
        totalOuterArea += qAbs(PDFDynamicFillRegion::getSignedArea(part.outer));
    }
    const PDFReal minimalHoleArea = qMax(settings.minimalHoleArea, settings.minimalHoleAreaRatio * totalOuterArea);

    // Only the part around the point is the result (the growing cannot
    // create more parts, but the face can touch itself in a single point)
    std::vector<PDFDynamicFillRegion::Part> parts = region.getParts();
    parts.erase(std::remove_if(parts.begin(), parts.end(), [&point](const PDFDynamicFillRegion::Part& part) { return part.outer.size() < 3 || !part.outer.containsPoint(point, Qt::OddEvenFill); }), parts.end());

    if (parts.empty())
    {
        result.status = Status::PointOnLine;
        return result;
    }

    // Small islands are not cut out (symbols, labels drawn by lines). They are
    // counted, so the user is told about the area, which stays in the result.
    for (PDFDynamicFillRegion::Part& part : parts)
    {
        auto isSmall = [&](const QPolygonF& hole)
        {
            const PDFReal area = qAbs(PDFDynamicFillRegion::getSignedArea(hole));
            if (area >= minimalHoleArea)
            {
                return false;
            }

            ++result.ignoredIslandCount;
            result.ignoredIslandArea += area;
            return true;
        };
        part.holes.erase(std::remove_if(part.holes.begin(), part.holes.end(), isSmall), part.holes.end());
    }

    result.region.setParts(std::move(parts));
    result.status = Status::Found;
    return result;
}

std::shared_ptr<const PDFDynamicFill::InkRaster> PDFDynamicFill::getInkRaster(PDFReal halfGap, bool isThick) const
{
    QMutexLocker lock(&m_rasterMutex);

    for (const std::shared_ptr<const InkRaster>& raster : m_rasters)
    {
        if (raster->halfGap == halfGap && raster->isThick == isThick)
        {
            return raster;
        }
    }

    // The raster has about 20 million pixels for an ARCH D sheet and the default tolerance
    constexpr PDFReal MAXIMAL_IMAGE_SIZE = 6000.0;
    const PDFReal pixelSize = qMax(halfGap * 0.5, qMax(m_pageBounds.width(), m_pageBounds.height()) / MAXIMAL_IMAGE_SIZE);

    auto raster = std::make_shared<InkRaster>();
    raster->halfGap = halfGap;
    raster->isThick = isThick;
    raster->pixelSize = pixelSize;

    // The thin lines lie inside of the thickened lines of the exact computation
    // even with the error of the rasterization, the thick lines contain them
    raster->lineWidth = isThick ? 2.0 * halfGap + 2.0 * pixelSize : qMax(2.0 * halfGap - 2.0 * pixelSize, 0.0);

    const int width = int(std::ceil(m_pageBounds.width() / pixelSize)) + 2;
    const int height = int(std::ceil(m_pageBounds.height() / pixelSize)) + 2;
    raster->image = QImage(width, height, QImage::Format_Grayscale8);
    raster->image.fill(0);

    raster->pageToPixel.scale(1.0 / pixelSize, 1.0 / pixelSize);
    raster->pageToPixel.translate(-m_pageBounds.left() + pixelSize, -m_pageBounds.top() + pixelSize);

    {
        QPainter painter(&raster->image);
        PDFDynamicFillHelper::preparePainter(painter, raster->pageToPixel, raster->lineWidth);

        for (const Polyline& polyline : m_polylines)
        {
            painter.drawPolyline(polyline.points);
        }
    }

    // Only the rasters of the last tolerance are kept
    m_rasters.erase(std::remove_if(m_rasters.begin(), m_rasters.end(), [halfGap](const std::shared_ptr<const InkRaster>& item) { return item->halfGap != halfGap; }), m_rasters.end());
    m_rasters.push_back(raster);
    return raster;
}

PDFDynamicFill::RasterFace PDFDynamicFill::findRasterFace(QPointF point, PDFReal halfGap, const std::vector<Polyline>& boundaries) const
{
    RasterFace result;

    std::shared_ptr<const InkRaster> thinRaster = getInkRaster(halfGap, false);
    QImage image = thinRaster->image.copy();
    if (!boundaries.empty())
    {
        QPainter painter(&image);
        PDFDynamicFillHelper::preparePainter(painter, thinRaster->pageToPixel, thinRaster->lineWidth);
        for (const Polyline& boundary : boundaries)
        {
            painter.drawPolyline(boundary.points);
        }
    }

    const QPoint pixel = PDFDynamicFillHelper::toPixel(thinRaster->pageToPixel.map(point));
    QRect faceRect;
    bool isTouchingBorder = false;

    if (!PDFDynamicFillHelper::floodFill(image, pixel, faceRect, isTouchingBorder))
    {
        // The point lies on a line of the raster, the exact computation decides
        result.status = RasterFace::Status::Unknown;
        return result;
    }

    if (isTouchingBorder)
    {
        // The area leaks out of the page in the raster with the thin lines. If it
        // leaks out also in the raster with the thick lines, then it leaks out also
        // in the exact computation, otherwise only the exact computation can decide.
        std::shared_ptr<const InkRaster> thickRaster = getInkRaster(halfGap, true);
        QImage thickImage = thickRaster->image.copy();
        if (!boundaries.empty())
        {
            QPainter painter(&thickImage);
            PDFDynamicFillHelper::preparePainter(painter, thickRaster->pageToPixel, thickRaster->lineWidth);
            for (const Polyline& boundary : boundaries)
            {
                painter.drawPolyline(boundary.points);
            }
        }

        QRect thickFaceRect;
        bool isThickTouchingBorder = false;
        const QPoint thickPixel = PDFDynamicFillHelper::toPixel(thickRaster->pageToPixel.map(point));
        if (PDFDynamicFillHelper::floodFill(thickImage, thickPixel, thickFaceRect, isThickTouchingBorder) && isThickTouchingBorder)
        {
            result.status = RasterFace::Status::NotClosed;
        }
        else
        {
            result.status = RasterFace::Status::Unknown;
        }

        return result;
    }

    // Summed area table of the area, the lines touching the area are found by it
    const int margin = int(std::ceil((halfGap + 2.0 * thinRaster->pixelSize) / thinRaster->pixelSize)) + 2;
    const QRect tableRect = faceRect.adjusted(-margin, -margin, margin, margin).intersected(image.rect());
    result.tableRect = tableRect;
    result.searchRadius = margin;
    result.pageToPixel = thinRaster->pageToPixel;
    result.pixelSize = thinRaster->pixelSize;
    result.table.assign(size_t(tableRect.width() + 1) * size_t(tableRect.height() + 1), 0);

    const int tableWidth = tableRect.width() + 1;
    for (int y = 0; y < tableRect.height(); ++y)
    {
        const uchar* line = image.constScanLine(tableRect.top() + y) + tableRect.left();
        uint32_t rowSum = 0;
        for (int x = 0; x < tableRect.width(); ++x)
        {
            rowSum += (line[x] == PDFDynamicFillHelper::FACE_VALUE) ? 1 : 0;
            result.table[size_t(y + 1) * tableWidth + (x + 1)] = result.table[size_t(y) * tableWidth + (x + 1)] + rowSum;
        }
    }

    const QTransform pixelToPage = thinRaster->pageToPixel.inverted();
    const QRectF pageFaceRect = pixelToPage.mapRect(QRectF(tableRect));
    result.window = pageFaceRect.intersected(m_pageBounds);
    result.status = RasterFace::Status::Found;
    return result;
}

bool PDFDynamicFill::RasterFace::isTouching(const QPolygonF& polyline, const QRectF& boundingRect) const
{
    const QRectF pixelRect = pageToPixel.mapRect(boundingRect);
    if (!pixelRect.adjusted(-searchRadius, -searchRadius, searchRadius, searchRadius).intersects(QRectF(tableRect)))
    {
        return false;
    }

    const int tableWidth = tableRect.width() + 1;
    auto hasFaceNear = [this, tableWidth](QPointF pixelPoint)
    {
        const int x = int(std::floor(pixelPoint.x())) - tableRect.left();
        const int y = int(std::floor(pixelPoint.y())) - tableRect.top();
        const int x1 = qBound(0, x - searchRadius, tableRect.width());
        const int x2 = qBound(0, x + searchRadius + 1, tableRect.width());
        const int y1 = qBound(0, y - searchRadius, tableRect.height());
        const int y2 = qBound(0, y + searchRadius + 1, tableRect.height());

        if (x1 >= x2 || y1 >= y2)
        {
            return false;
        }

        const uint32_t sum = table[size_t(y2) * tableWidth + x2] - table[size_t(y1) * tableWidth + x2] - table[size_t(y2) * tableWidth + x1] + table[size_t(y1) * tableWidth + x1];
        return sum > 0;
    };

    // The points are sampled along the polyline with the step smaller, than the
    // search radius, so no part of the polyline is skipped
    const PDFReal step = qMax(1.0, searchRadius * 0.5);
    QPointF previous = pageToPixel.map(polyline.front());
    if (hasFaceNear(previous))
    {
        return true;
    }

    for (qsizetype i = 1; i < polyline.size(); ++i)
    {
        const QPointF current = pageToPixel.map(polyline[i]);
        const PDFReal length = QLineF(previous, current).length();
        const int count = int(std::ceil(length / step));

        for (int j = 1; j <= count; ++j)
        {
            if (hasFaceNear(previous + (current - previous) * (PDFReal(j) / count)))
            {
                return true;
            }
        }

        previous = current;
    }

    return false;
}

}   // namespace pdf
