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

#include <QLineF>

#include <algorithm>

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
    // The second region is grown a little, so no sliver remains along the
    // common boundary (it lies on the center line of the same line of the drawing)
    const double delta = PDFDynamicFillHelper::MERGE_TOLERANCE * PDFDynamicFillHelper::SCALE;
    Clipper2Lib::Paths64 clip = Clipper2Lib::InflatePaths(PDFDynamicFillHelper::toPaths(region2), delta, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, PDFDynamicFillHelper::GROW_MITER_LIMIT);
    Clipper2Lib::Paths64 difference = Clipper2Lib::Difference(PDFDynamicFillHelper::toPaths(region1), clip, Clipper2Lib::FillRule::NonZero);
    return PDFDynamicFillHelper::createMergedRegion(difference);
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
    const double halfGapUnits = halfGap * PDFDynamicFillHelper::SCALE;
    const Clipper2Lib::Point64 clipperPoint = PDFDynamicFillHelper::toPoint(point);

    std::vector<Polyline> boundaryPolylines;
    for (const QPolygonF& boundary : boundaries)
    {
        if (boundary.size() >= 2)
        {
            boundaryPolylines.push_back(Polyline{ boundary, boundary.boundingRect() });
        }
    }

    PDFReal windowSize = qMax(settings.initialWindowSize, 20.0 * halfGap);

    while (true)
    {
        const QRectF window = QRectF(point.x() - windowSize * 0.5, point.y() - windowSize * 0.5, windowSize, windowSize).intersected(m_pageBounds);
        const bool isWholePage = window.contains(m_pageBounds);

        // Lines just outside of the window can close a gap inside of it
        const PDFReal margin = 2.0 * halfGap;
        const QRectF clipWindow = window.adjusted(-margin, -margin, margin, margin);

        Clipper2Lib::Paths64 lines;
        auto addLines = [&lines, &clipWindow, margin](const std::vector<Polyline>& polylines)
        {
            for (const Polyline& polyline : polylines)
            {
                if (polyline.boundingRect.adjusted(-margin, -margin, margin, margin).intersects(clipWindow))
                {
                    Clipper2Lib::Path64 path = PDFDynamicFillHelper::toPath(polyline.points);
                    if (path.size() >= 2)
                    {
                        lines.push_back(std::move(path));
                    }
                }
            }
        };
        addLines(m_polylines);
        addLines(boundaryPolylines);

        result.window = window;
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
            if (isWholePage)
            {
                result.status = Status::NotClosed;
                return result;
            }

            windowSize *= 3.0;
            continue;
        }

        // Grow the face back onto the center lines of the lines
        Clipper2Lib::Paths64 facePaths;
        facePaths.push_back(face->Polygon());
        for (const auto& hole : *face)
        {
            facePaths.push_back(hole->Polygon());
        }

        Clipper2Lib::ClipperOffset offset(PDFDynamicFillHelper::GROW_MITER_LIMIT);
        offset.AddPaths(facePaths, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon);
        Clipper2Lib::PolyTree64 grownTree;
        offset.Execute(halfGapUnits, grownTree);

        PDFDynamicFillRegion region = PDFDynamicFillHelper::createRegion(grownTree);

        // Small islands are not cut out (symbols, labels drawn by lines)
        const PDFReal totalOuterArea = [&region]()
        {
            PDFReal area = 0.0;
            for (const PDFDynamicFillRegion::Part& part : region.getParts())
            {
                area += qAbs(PDFDynamicFillRegion::getSignedArea(part.outer));
            }
            return area;
        }();
        const PDFReal minimalHoleArea = qMax(settings.minimalHoleArea, settings.minimalHoleAreaRatio * totalOuterArea);

        std::vector<PDFDynamicFillRegion::Part> parts = region.getParts();
        for (PDFDynamicFillRegion::Part& part : parts)
        {
            part.holes.erase(std::remove_if(part.holes.begin(), part.holes.end(), [minimalHoleArea](const QPolygonF& hole) { return qAbs(PDFDynamicFillRegion::getSignedArea(hole)) < minimalHoleArea; }), part.holes.end());
        }

        // Only the part around the point is the result (the growing cannot
        // create more parts, but the face can touch itself in a single point)
        parts.erase(std::remove_if(parts.begin(), parts.end(), [&point](const PDFDynamicFillRegion::Part& part) { return part.outer.size() < 3 || !part.outer.containsPoint(point, Qt::OddEvenFill); }), parts.end());

        if (parts.empty())
        {
            result.status = Status::PointOnLine;
            return result;
        }

        result.region.setParts(std::move(parts));
        result.status = Status::Found;
        return result;
    }
}

}   // namespace pdf
