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

#include "pdfmarkuplayout.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocument.h"
#include "pdfencoding.h"

#include "clipper2/clipper.h"

#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace pdf
{

class PDFMarkupLayoutHelper
{
public:
    PDFMarkupLayoutHelper() = delete;

    /// Returns the positions of the members between the bounds at the spacing
    static std::vector<PDFReal> getPositions(PDFReal minimum, PDFReal maximum, PDFReal spacing, bool atEdges);

    /// Returns the parts of the horizontal line at y inside of the area (even-odd rule over all rings)
    static std::vector<std::pair<PDFReal, PDFReal>> getIntervals(const std::vector<QPolygonF>& rings, PDFReal y, PDFReal minimumLength);

    /// Lays the members across the rotated rings (members are horizontal there)
    static void layMembers(const std::vector<QPolygonF>& rings, const std::vector<PDFReal>& positions, PDFReal tolerance, PDFReal minimumLength, const QTransform& toPage, std::vector<QLineF>& members, PDFReal& length);

    /// Returns the rings of the outline without the cutouts (cutouts can overlap each other or the outline)
    static std::vector<QPolygonF> getNetRings(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts);

    /// Returns the bounds of the rings
    static QRectF getBounds(const std::vector<QPolygonF>& rings);
};

std::vector<PDFReal> PDFMarkupLayoutHelper::getPositions(PDFReal minimum, PDFReal maximum, PDFReal spacing, bool atEdges)
{
    std::vector<PDFReal> positions;
    const PDFReal size = maximum - minimum;
    if (spacing <= 0.0 || size <= 0.0 || size / spacing > PDFMarkupLayout::MAXIMAL_MEMBERS)
    {
        return positions;
    }

    // A member, which would be closer to the last edge than a thousandth of the spacing, is the edge member
    const PDFReal tolerance = spacing * 1e-3;
    for (PDFReal position = atEdges ? minimum : minimum + spacing; position < maximum - tolerance; position = minimum + PDFReal(positions.size() + (atEdges ? 0 : 1)) * spacing)
    {
        positions.push_back(position);
    }

    if (atEdges)
    {
        positions.push_back(maximum);
    }
    return positions;
}

std::vector<std::pair<PDFReal, PDFReal>> PDFMarkupLayoutHelper::getIntervals(const std::vector<QPolygonF>& rings, PDFReal y, PDFReal minimumLength)
{
    std::vector<PDFReal> crossings;
    for (const QPolygonF& ring : rings)
    {
        const qsizetype count = ring.size();
        for (qsizetype i = 0; i < count; ++i)
        {
            const QPointF& p1 = ring[i];
            const QPointF& p2 = ring[(i + 1) % count];
            if ((p1.y() <= y) != (p2.y() <= y))
            {
                const PDFReal t = (y - p1.y()) / (p2.y() - p1.y());
                crossings.push_back(p1.x() + t * (p2.x() - p1.x()));
            }
        }
    }

    std::sort(crossings.begin(), crossings.end());
    std::vector<std::pair<PDFReal, PDFReal>> intervals;
    for (size_t i = 0; i + 1 < crossings.size(); i += 2)
    {
        if (crossings[i + 1] - crossings[i] > minimumLength)
        {
            intervals.emplace_back(crossings[i], crossings[i + 1]);
        }
    }
    return intervals;
}

std::vector<QPolygonF> PDFMarkupLayoutHelper::getNetRings(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts)
{
    auto getPath = [](const QPolygonF& polygon)
    {
        Clipper2Lib::PathD path;
        for (const QPointF& point : polygon)
        {
            path.emplace_back(point.x(), point.y());
        }
        if (!Clipper2Lib::IsPositive(path))
        {
            std::reverse(path.begin(), path.end());
        }
        return path;
    };

    Clipper2Lib::PathsD cutoutPaths;
    for (const QPolygonF& cutout : cutouts)
    {
        if (cutout.size() >= 3)
        {
            cutoutPaths.push_back(getPath(cutout));
        }
    }
    if (cutoutPaths.empty())
    {
        return { outline };
    }

    std::vector<QPolygonF> rings;
    for (const Clipper2Lib::PathD& path : Clipper2Lib::Difference({ getPath(outline) }, cutoutPaths, Clipper2Lib::FillRule::NonZero, 8))
    {
        QPolygonF ring;
        for (const Clipper2Lib::PointD& point : path)
        {
            ring << QPointF(point.x, point.y);
        }
        rings.push_back(std::move(ring));
    }
    return rings;
}

QRectF PDFMarkupLayoutHelper::getBounds(const std::vector<QPolygonF>& rings)
{
    QRectF bounds;
    for (const QPolygonF& ring : rings)
    {
        bounds = bounds.isNull() ? ring.boundingRect() : bounds.united(ring.boundingRect());
    }
    return bounds;
}

void PDFMarkupLayoutHelper::layMembers(const std::vector<QPolygonF>& rings, const std::vector<PDFReal>& positions, PDFReal tolerance, PDFReal minimumLength, const QTransform& toPage, std::vector<QLineF>& members, PDFReal& length)
{
    const QRectF bounds = getBounds(rings);
    for (const PDFReal position : positions)
    {
        // Members at the edges are found just inside of the area (a horizontal edge has no crossing)
        const PDFReal y = qBound(bounds.top() + tolerance, position, bounds.bottom() - tolerance);
        for (const auto& [x1, x2] : getIntervals(rings, y, minimumLength))
        {
            const QLineF member = toPage.map(QLineF(x1, position, x2, position));
            members.push_back(member);
            length += member.length();
        }
    }
}

PDFReal PDFMarkupLayout::getLongestSideAngle(const QPolygonF& outline)
{
    PDFReal longest = -1.0;
    PDFReal angle = 0.0;
    const qsizetype count = outline.size();
    for (qsizetype i = 0; i < count; ++i)
    {
        const QLineF side(outline[i], outline[(i + 1) % count]);
        if (side.length() > longest + 1e-9)
        {
            longest = side.length();
            angle = qRadiansToDegrees(std::atan2(side.dy(), side.dx()));
        }
    }

    // Direction of a line, 0 to 180 degrees
    angle = std::fmod(angle + 360.0, 180.0);
    return std::abs(angle - 180.0) < 1e-9 ? 0.0 : angle;
}

PDFMarkupLayout::Result PDFMarkupLayout::compute(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts, const Settings& settings)
{
    Result result;
    if (outline.size() < 3 || settings.spacing <= 0.0)
    {
        return result;
    }

    PDFReal angle = settings.angle;
    switch (settings.direction)
    {
        case Direction::AlongLongestSide:
            angle = getLongestSideAngle(outline);
            break;
        case Direction::AcrossLongestSide:
            angle = std::fmod(getLongestSideAngle(outline) + 90.0, 180.0);
            break;
        case Direction::Angle:
            break;
    }
    result.angle = angle;

    // Rotated so the members are horizontal
    QTransform toLayout;
    toLayout.rotate(-angle);
    const QTransform toPage = toLayout.inverted();

    std::vector<QPolygonF> rings;
    for (const QPolygonF& ring : PDFMarkupLayoutHelper::getNetRings(outline, cutouts))
    {
        rings.push_back(toLayout.map(ring));
    }

    const QRectF bounds = PDFMarkupLayoutHelper::getBounds(rings);
    const PDFReal tolerance = std::max(bounds.width(), bounds.height()) * 1e-7;
    if (bounds.width() <= tolerance || bounds.height() <= tolerance)
    {
        return Result();
    }

    const std::vector<PDFReal> rows = PDFMarkupLayoutHelper::getPositions(bounds.top(), bounds.bottom(), settings.spacing, settings.membersAtEdges);
    if (rows.empty())
    {
        return Result();
    }
    // Pieces shorter than a hundredth of the spacing (an apex of a triangle) are no members
    PDFMarkupLayoutHelper::layMembers(rings, rows, tolerance, std::max(tolerance, settings.spacing * 0.01), toPage, result.members, result.length);

    if (settings.type == Type::Grid)
    {
        const PDFReal spacing2 = settings.spacing2 > 0.0 ? settings.spacing2 : settings.spacing;
        const std::vector<PDFReal> columns = PDFMarkupLayoutHelper::getPositions(bounds.left(), bounds.right(), spacing2, settings.membersAtEdges);
        if (columns.empty() || rows.size() * columns.size() > size_t(MAXIMAL_MEMBERS) * size_t(MAXIMAL_MEMBERS) / 50)
        {
            return Result();
        }

        // Cross members are rows of the area turned by 90 degrees
        QTransform turn;
        turn.rotate(-90.0);
        std::vector<QPolygonF> turnedRings;
        for (const QPolygonF& ring : rings)
        {
            turnedRings.push_back(turn.map(ring));
        }
        std::vector<PDFReal> turnedColumns;
        for (auto it = columns.crbegin(); it != columns.crend(); ++it)
        {
            turnedColumns.push_back(-*it);
        }
        PDFMarkupLayoutHelper::layMembers(turnedRings, turnedColumns, tolerance, std::max(tolerance, spacing2 * 0.01), turn.inverted() * toPage, result.crossMembers, result.crossLength);

        // Tiles - cells of the grid overlapping the area (partial tiles at the edges count as tiles)
        const PDFReal scale = 1000.0 / std::max(bounds.width(), bounds.height());
        Clipper2Lib::PathsD area;
        for (size_t i = 0; i < rings.size(); ++i)
        {
            Clipper2Lib::PathD path;
            for (const QPointF& point : rings[i])
            {
                path.emplace_back((point.x() - bounds.left()) * scale, (point.y() - bounds.top()) * scale);
            }
            // Outer rings are positive and holes negative, so the area of a clip is the net area (a single ring has any orientation)
            if (rings.size() == 1 && !Clipper2Lib::IsPositive(path))
            {
                std::reverse(path.begin(), path.end());
            }
            area.push_back(std::move(path));
        }

        std::vector<PDFReal> cellRows = rows;
        std::vector<PDFReal> cellColumns = columns;
        if (!settings.membersAtEdges)
        {
            cellRows.insert(cellRows.begin(), bounds.top());
            cellRows.push_back(bounds.bottom());
            cellColumns.insert(cellColumns.begin(), bounds.left());
            cellColumns.push_back(bounds.right());
        }

        const PDFReal fullCellArea = settings.spacing * spacing2 * scale * scale;
        for (size_t row = 0; row + 1 < cellRows.size(); ++row)
        {
            for (size_t column = 0; column + 1 < cellColumns.size(); ++column)
            {
                const Clipper2Lib::RectD cell((cellColumns[column] - bounds.left()) * scale, (cellRows[row] - bounds.top()) * scale,
                                              (cellColumns[column + 1] - bounds.left()) * scale, (cellRows[row + 1] - bounds.top()) * scale);
                const PDFReal cellArea = (cell.right - cell.left) * (cell.bottom - cell.top);
                const PDFReal clippedArea = Clipper2Lib::Area(Clipper2Lib::RectClip(cell, area, 6));
                if (clippedArea > cellArea * 1e-4)
                {
                    ++result.tiles;
                    if (clippedArea >= fullCellArea * (1.0 - 1e-4))
                    {
                        ++result.fullTiles;
                    }
                }
            }
        }
    }

    if (result.getMemberCount() > MAXIMAL_MEMBERS)
    {
        return Result();
    }
    return result;
}

QString PDFMarkupLayout::formatSpacing(PDFReal spacing, const QString& unit)
{
    auto format = [](PDFReal value) { return QString::number(value, 'g', 4); };
    if (unit == QLatin1String("ft") && spacing < 4.0 && std::abs(spacing * 12.0 - std::round(spacing * 12.0 * 10.0) / 10.0) < 1e-6)
    {
        return PDFTranslationContext::tr("%1 in").arg(format(spacing * 12.0));
    }
    return unit.isEmpty() ? format(spacing) : QString("%1 %2").arg(format(spacing), unit);
}

QString PDFMarkupLayout::getDefaultSubject(Type type, PDFReal spacing, PDFReal spacing2, const QString& unit)
{
    if (type == Type::Grid)
    {
        return PDFTranslationContext::tr("Grid %1 x %2").arg(formatSpacing(spacing, unit), formatSpacing(spacing2 > 0.0 ? spacing2 : spacing, unit));
    }
    return PDFTranslationContext::tr("Joists %1 O.C.").arg(formatSpacing(spacing, unit));
}

QString PDFMarkupLayout::getSummaryText(Type type, int members, PDFReal length, int tiles, const QString& unit)
{
    const QString lengthText = QString::number(length, 'f', 2);
    if (type == Type::Grid)
    {
        return PDFTranslationContext::tr("%1 members, %2 %3, %4 tiles").arg(members).arg(lengthText, unit).arg(tiles);
    }
    return PDFTranslationContext::tr("%1 joists, %2 %3").arg(members).arg(lengthText, unit);
}

PDFObjectReference PDFMarkupLayout::createAnnotation(PDFDocumentBuilder* builder,
                                                     PDFObjectReference page,
                                                     const Result& result,
                                                     const Settings& settings,
                                                     PDFReal realPerPageUnit,
                                                     const QString& unit,
                                                     QColor color,
                                                     PDFReal lineWidth,
                                                     const QString& author,
                                                     const QString& subject)
{
    if (!result.isValid() || !page.isValid())
    {
        return PDFObjectReference();
    }

    Polygons strokes;
    for (const std::vector<QLineF>* lines : { &result.members, &result.crossMembers })
    {
        for (const QLineF& line : *lines)
        {
            strokes.push_back(QPolygonF({ line.p1(), line.p2() }));
        }
    }

    const PDFReal spacing = settings.spacing * realPerPageUnit;
    const PDFReal spacing2 = (settings.spacing2 > 0.0 ? settings.spacing2 : settings.spacing) * realPerPageUnit;
    const PDFReal length = (result.length + result.crossLength) * realPerPageUnit;
    const int members = result.getMemberCount();
    const QString title = subject.trimmed().isEmpty() ? getDefaultSubject(settings.type, spacing, settings.type == Type::Grid ? spacing2 : 0.0, unit) : subject.trimmed();
    const QString contents = getSummaryText(settings.type, members, length, result.tiles, unit);

    const PDFObjectReference annotation = builder->createAnnotationInk(page, strokes, lineWidth, color, author, title, contents);

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(LAYOUT_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName(settings.type == Type::Grid ? "Grid" : "Joists");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Spacing");
    factory << spacing;
    factory.endDictionaryItem();
    if (settings.type == Type::Grid)
    {
        factory.beginDictionaryItem("Spacing2");
        factory << spacing2;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Tiles");
        factory << PDFInteger(result.tiles);
        factory.endDictionaryItem();
    }
    factory.beginDictionaryItem("Angle");
    factory << result.angle;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Members");
    factory << PDFInteger(members);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Length");
    factory << length;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Unit");
    factory << unit;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);
    return annotation;
}

PDFMarkupLayout::Info PDFMarkupLayout::getInfo(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary)
{
    Info info;
    if (!storage || !annotationDictionary)
    {
        return info;
    }

    const PDFDictionary* layout = storage->getDictionaryFromObject(annotationDictionary->get(LAYOUT_KEY));
    if (!layout)
    {
        return info;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    info.type = loader.readNameFromDictionary(layout, "Type") == "Grid" ? Type::Grid : Type::Joists;
    info.spacing = loader.readNumberFromDictionary(layout, "Spacing", 0.0);
    info.spacing2 = loader.readNumberFromDictionary(layout, "Spacing2", 0.0);
    info.angle = loader.readNumberFromDictionary(layout, "Angle", 0.0);
    info.members = int(qBound<PDFInteger>(0, loader.readIntegerFromDictionary(layout, "Members", 0), PDFInteger(MAXIMAL_MEMBERS)));
    info.length = loader.readNumberFromDictionary(layout, "Length", 0.0);
    info.tiles = int(qMax<PDFInteger>(0, loader.readIntegerFromDictionary(layout, "Tiles", 0)));
    info.unit = loader.readTextStringFromDictionary(layout, "Unit", QString());
    if (!std::isfinite(info.length) || info.length < 0.0)
    {
        info = Info();
    }
    return info;
}

}   // namespace pdf
