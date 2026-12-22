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
    /// \param[out] isTooDense The spacing gives more members than allowed
    static std::vector<PDFReal> getPositions(PDFReal minimum, PDFReal maximum, PDFReal spacing, bool atEdges, bool* isTooDense);

    /// Returns the total length of the intervals
    static PDFReal getTotalLength(const std::vector<std::pair<PDFReal, PDFReal>>& intervals);

    /// Returns the result of a layout refused for too many members
    static PDFMarkupLayout::Result getTooDenseResult();

    /// Writes the entries of the layout dictionary, which follow the members
    static void writeLayoutEntries(PDFObjectFactory& factory, const PDFMarkupLayout::Result& result, const PDFMarkupLayout::Settings& settings, PDFReal realPerPageUnit, const QString& unit);

    /// Returns the name of the direction stored in the layout
    static QByteArray getDirectionName(PDFMarkupLayout::Direction direction);

    /// Returns the parts of the horizontal line at y inside of the area (even-odd rule over all rings)
    static std::vector<std::pair<PDFReal, PDFReal>> getIntervals(const std::vector<QPolygonF>& rings, PDFReal y, PDFReal minimumLength);

    /// Lays the members across the rotated rings (members are horizontal there)
    /// \param edgeDepth Members at the edges: an edge, which is not exactly parallel to the members,
    ///        has no piece at the edge position, the edge member is then looked for up to this depth
    ///        inside of the area (0 = positions are not edges)
    static void layMembers(const std::vector<QPolygonF>& rings, const std::vector<PDFReal>& positions, PDFReal tolerance, PDFReal minimumLength, PDFReal edgeDepth, const QTransform& toPage, std::vector<QLineF>& members, PDFReal& length);

    /// Returns the rings of the outline without the cutouts (cutouts can overlap each other or the outline)
    static std::vector<QPolygonF> getNetRings(const QPolygonF& outline, const std::vector<QPolygonF>& cutouts);

    /// Returns the bounds of the rings
    static QRectF getBounds(const std::vector<QPolygonF>& rings);
};

std::vector<PDFReal> PDFMarkupLayoutHelper::getPositions(PDFReal minimum, PDFReal maximum, PDFReal spacing, bool atEdges, bool* isTooDense)
{
    std::vector<PDFReal> positions;
    const PDFReal size = maximum - minimum;
    *isTooDense = spacing > 0.0 && size > 0.0 && size / spacing > PDFMarkupLayout::MAXIMAL_MEMBERS;
    if (spacing <= 0.0 || size <= 0.0 || *isTooDense)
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
    // Not QRectF::united - the bounds of a horizontal or vertical line have no area
    bool isFirst = true;
    QPointF minimum;
    QPointF maximum;
    for (const QPolygonF& ring : rings)
    {
        for (const QPointF& point : ring)
        {
            if (isFirst)
            {
                minimum = maximum = point;
                isFirst = false;
            }
            minimum = QPointF(std::min(minimum.x(), point.x()), std::min(minimum.y(), point.y()));
            maximum = QPointF(std::max(maximum.x(), point.x()), std::max(maximum.y(), point.y()));
        }
    }
    return QRectF(minimum, maximum);
}

PDFReal PDFMarkupLayoutHelper::getTotalLength(const std::vector<std::pair<PDFReal, PDFReal>>& intervals)
{
    PDFReal length = 0.0;
    for (const auto& [x1, x2] : intervals)
    {
        length += x2 - x1;
    }
    return length;
}

PDFMarkupLayout::Result PDFMarkupLayoutHelper::getTooDenseResult()
{
    PDFMarkupLayout::Result result;
    result.isTooDense = true;
    return result;
}

void PDFMarkupLayoutHelper::layMembers(const std::vector<QPolygonF>& rings, const std::vector<PDFReal>& positions, PDFReal tolerance, PDFReal minimumLength, PDFReal edgeDepth, const QTransform& toPage, std::vector<QLineF>& members, PDFReal& length)
{
    const QRectF bounds = getBounds(rings);
    auto getRowY = [&bounds, tolerance](PDFReal position) { return qBound(bounds.top() + tolerance, position, bounds.bottom() - tolerance); };

    for (size_t i = 0; i < positions.size(); ++i)
    {
        // Members at the edges are found just inside of the area (a horizontal edge has no crossing)
        const PDFReal position = positions[i];
        PDFReal memberY = position;
        std::vector<std::pair<PDFReal, PDFReal>> intervals = getIntervals(rings, getRowY(position), minimumLength);

        const bool isEdge = edgeDepth > 0.0 && positions.size() >= 2 && (i == 0 || i + 1 == positions.size());
        if (intervals.empty() && isEdge)
        {
            // The edge is not exactly parallel to the members (an area clicked by hand, a scanned
            // sheet), so the area is only a corner at the edge position. The edge member (rim joist)
            // is laid at the first place inside, where the area has nearly its width of the depth.
            // An apex of a triangle is no edge: the area is still narrow there.
            const PDFReal neighbour = positions[i == 0 ? 1 : positions.size() - 2];
            const PDFReal direction = neighbour > position ? 1.0 : -1.0;
            const PDFReal depth = std::min(edgeDepth, std::abs(neighbour - position) * 0.5);
            const PDFReal deepLength = getTotalLength(getIntervals(rings, position + direction * depth, minimumLength));
            const PDFReal neighbourLength = getTotalLength(getIntervals(rings, getRowY(neighbour), minimumLength));
            if (deepLength > 0.0 && deepLength >= neighbourLength * 0.5)
            {
                for (const PDFReal fraction : { 0.02, 0.05, 0.1, 0.2, 0.4, 0.7, 1.0 })
                {
                    const PDFReal y = position + direction * depth * fraction;
                    std::vector<std::pair<PDFReal, PDFReal>> edgeIntervals = getIntervals(rings, y, minimumLength);
                    if (getTotalLength(edgeIntervals) >= deepLength * 0.9)
                    {
                        intervals = std::move(edgeIntervals);
                        memberY = y;
                        break;
                    }
                }
            }
        }

        for (const auto& [x1, x2] : intervals)
        {
            const QLineF member = toPage.map(QLineF(x1, memberY, x2, memberY));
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

    bool isTooDense = false;
    const std::vector<PDFReal> rows = PDFMarkupLayoutHelper::getPositions(bounds.top(), bounds.bottom(), settings.spacing, settings.membersAtEdges, &isTooDense);
    if (isTooDense)
    {
        return PDFMarkupLayoutHelper::getTooDenseResult();
    }
    if (rows.empty() && settings.type != Type::Grid)
    {
        // The spacing is larger than the area and no member is at the edges
        return Result();
    }
    // Pieces shorter than a hundredth of the spacing (an apex of a triangle) are no members
    const PDFReal edgeDepthFactor = settings.membersAtEdges ? 0.25 : 0.0;
    PDFMarkupLayoutHelper::layMembers(rings, rows, tolerance, std::max(tolerance, settings.spacing * 0.01), settings.spacing * edgeDepthFactor, toPage, result.members, result.length);

    if (settings.type == Type::Grid)
    {
        const PDFReal spacing2 = settings.spacing2 > 0.0 ? settings.spacing2 : settings.spacing;
        const std::vector<PDFReal> columns = PDFMarkupLayoutHelper::getPositions(bounds.left(), bounds.right(), spacing2, settings.membersAtEdges, &isTooDense);
        if (isTooDense || rows.size() * columns.size() > size_t(MAXIMAL_MEMBERS) * size_t(MAXIMAL_MEMBERS) / 50)
        {
            return PDFMarkupLayoutHelper::getTooDenseResult();
        }
        if (rows.empty() && columns.empty())
        {
            // Both spacings are larger than the area. One direction without a member is
            // a grid too (a corridor narrower than the tiles has the members of the other direction).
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
        PDFMarkupLayoutHelper::layMembers(turnedRings, turnedColumns, tolerance, std::max(tolerance, spacing2 * 0.01), spacing2 * edgeDepthFactor, turn.inverted() * toPage, result.crossMembers, result.crossLength);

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
        return PDFMarkupLayoutHelper::getTooDenseResult();
    }
    if (!result.isValid())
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

QByteArray PDFMarkupLayoutHelper::getDirectionName(PDFMarkupLayout::Direction direction)
{
    switch (direction)
    {
        case PDFMarkupLayout::Direction::AlongLongestSide:
            return "Along";
        case PDFMarkupLayout::Direction::AcrossLongestSide:
            return "Across";
        case PDFMarkupLayout::Direction::Angle:
            break;
    }
    return "Angle";
}

void PDFMarkupLayoutHelper::writeLayoutEntries(PDFObjectFactory& factory, const PDFMarkupLayout::Result& result, const PDFMarkupLayout::Settings& settings, PDFReal realPerPageUnit, const QString& unit)
{
    const bool isGrid = settings.type == PDFMarkupLayout::Type::Grid;
    factory.beginDictionaryItem("Type");
    factory << WrapName(isGrid ? "Grid" : "Joists");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Spacing");
    factory << settings.spacing * realPerPageUnit;
    factory.endDictionaryItem();
    if (isGrid)
    {
        factory.beginDictionaryItem("Spacing2");
        factory << (settings.spacing2 > 0.0 ? settings.spacing2 : settings.spacing) * realPerPageUnit;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Tiles");
        factory << PDFInteger(result.tiles);
        factory.endDictionaryItem();
    }
    factory.beginDictionaryItem("Angle");
    factory << result.angle;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Direction");
    factory << WrapName(getDirectionName(settings.direction));
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Edges");
    factory << settings.membersAtEdges;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Members");
    factory << PDFInteger(result.getMemberCount());
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Length");
    factory << (result.length + result.crossLength) * realPerPageUnit;
    factory.endDictionaryItem();
    // Real length of one unit of the page: the quantities are read from the strokes with it
    factory.beginDictionaryItem("Scale");
    factory << realPerPageUnit;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Unit");
    factory << unit;
    factory.endDictionaryItem();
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
                                                     const QString& subject,
                                                     PDFObjectReference area)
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
    PDFMarkupLayoutHelper::writeLayoutEntries(factory, result, settings, realPerPageUnit, unit);
    if (area.isValid())
    {
        factory.beginDictionaryItem("Area");
        factory << area;
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);
    return annotation;
}

bool PDFMarkupLayout::updateAnnotation(PDFDocumentBuilder* builder,
                                       PDFObjectReference annotation,
                                       const Result& result,
                                       const Settings& settings,
                                       PDFReal realPerPageUnit,
                                       const QString& unit)
{
    const PDFObjectStorage* storage = builder ? builder->getStorage() : nullptr;
    const PDFDictionary* dictionary = storage ? storage->getDictionaryFromObject(storage->getObject(annotation)) : nullptr;
    if (!dictionary || !result.isValid() || !storage->getDictionaryFromObject(dictionary->get(LAYOUT_KEY)))
    {
        return false;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const Info oldInfo = getInfo(storage, dictionary);
    const QString oldContents = loader.readTextStringFromDictionary(dictionary, "Contents", QString());
    const QString oldSummary = getSummaryText(oldInfo.type, oldInfo.members, oldInfo.length, oldInfo.tiles, oldInfo.unit);
    const QString storedSummary = getSummaryText(oldInfo.type,
                                                 int(loader.readIntegerFromDictionary(storage->getDictionaryFromObject(dictionary->get(LAYOUT_KEY)), "Members", 0)),
                                                 loader.readNumberFromDictionary(storage->getDictionaryFromObject(dictionary->get(LAYOUT_KEY)), "Length", 0.0),
                                                 oldInfo.tiles, oldInfo.unit);

    Polygons strokes;
    for (const std::vector<QLineF>* lines : { &result.members, &result.crossMembers })
    {
        for (const QLineF& line : *lines)
        {
            strokes.push_back(QPolygonF({ line.p1(), line.p2() }));
        }
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("InkList");
    factory << strokes;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << PDFMarkupLayoutHelper::getBounds(strokes);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    if (oldContents.isEmpty() || oldContents == oldSummary || oldContents == storedSummary)
    {
        factory.beginDictionaryItem("Contents");
        factory << getSummaryText(settings.type, result.getMemberCount(), (result.length + result.crossLength) * realPerPageUnit, result.tiles, unit);
        factory.endDictionaryItem();
    }
    factory.beginDictionaryItem(LAYOUT_KEY);
    factory.beginDictionary();
    PDFMarkupLayoutHelper::writeLayoutEntries(factory, result, settings, realPerPageUnit, unit);
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);
    return true;
}

bool PDFMarkupLayout::rescaleAnnotation(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFReal realPerPageUnit)
{
    const PDFObjectStorage* storage = builder ? builder->getStorage() : nullptr;
    const PDFDictionary* dictionary = storage ? storage->getDictionaryFromObject(storage->getObject(annotation)) : nullptr;
    const Info oldInfo = getInfo(storage, dictionary);
    if (!oldInfo.isValid() || !(oldInfo.scale > 0.0) || !(realPerPageUnit > 0.0))
    {
        return false;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const PDFReal ratio = realPerPageUnit / oldInfo.scale;
    const PDFReal length = oldInfo.pageLength * realPerPageUnit;
    const QString oldContents = loader.readTextStringFromDictionary(dictionary, "Contents", QString());
    const QString oldSubject = loader.readTextStringFromDictionary(dictionary, "Subj", QString());
    const bool isGrid = oldInfo.type == Type::Grid;

    PDFObjectFactory factory;
    factory.beginDictionary();
    if (oldContents.isEmpty() || oldContents == getSummaryText(oldInfo.type, oldInfo.members, oldInfo.length, oldInfo.tiles, oldInfo.unit))
    {
        factory.beginDictionaryItem("Contents");
        factory << getSummaryText(oldInfo.type, oldInfo.members, length, oldInfo.tiles, oldInfo.unit);
        factory.endDictionaryItem();
    }
    if (oldSubject == getDefaultSubject(oldInfo.type, oldInfo.spacing, isGrid ? oldInfo.spacing2 : 0.0, oldInfo.unit))
    {
        // The members stay where they are drawn, so their real spacing is another one
        factory.beginDictionaryItem("Subj");
        factory << getDefaultSubject(oldInfo.type, oldInfo.spacing * ratio, isGrid ? oldInfo.spacing2 * ratio : 0.0, oldInfo.unit);
        factory.endDictionaryItem();
    }
    factory.beginDictionaryItem(LAYOUT_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("Spacing");
    factory << oldInfo.spacing * ratio;
    factory.endDictionaryItem();
    if (isGrid)
    {
        factory.beginDictionaryItem("Spacing2");
        factory << oldInfo.spacing2 * ratio;
        factory.endDictionaryItem();
    }
    factory.beginDictionaryItem("Members");
    factory << PDFInteger(oldInfo.members);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Length");
    factory << length;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Scale");
    factory << realPerPageUnit;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    return true;
}

std::vector<QPolygonF> PDFMarkupLayout::getStrokes(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary)
{
    std::vector<QPolygonF> strokes;
    if (!storage || !annotationDictionary)
    {
        return strokes;
    }

    const PDFObject& inkList = storage->getObject(annotationDictionary->get("InkList"));
    if (!inkList.isArray())
    {
        return strokes;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const PDFArray* inkListArray = inkList.getArray();
    for (size_t i = 0, count = inkListArray->getCount(); i < count; ++i)
    {
        const std::vector<PDFReal> coordinates = loader.readNumberArray(inkListArray->getItem(i));
        QPolygonF stroke;
        for (size_t j = 0; j + 1 < coordinates.size(); j += 2)
        {
            stroke << QPointF(coordinates[j], coordinates[j + 1]);
        }
        if (stroke.size() >= 2)
        {
            strokes.push_back(std::move(stroke));
        }
    }
    return strokes;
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
    info.scale = loader.readNumberFromDictionary(layout, "Scale", 0.0);
    info.membersAtEdges = loader.readBooleanFromDictionary(layout, "Edges", true);
    const QByteArray direction = loader.readNameFromDictionary(layout, "Direction");
    info.direction = direction == "Along" ? Direction::AlongLongestSide : (direction == "Across" ? Direction::AcrossLongestSide : Direction::Angle);
    if (layout->get("Area").isReference())
    {
        info.area = layout->get("Area").getReference();
    }

    if (std::isfinite(info.scale) && info.scale > 0.0)
    {
        // The takeoff is what is drawn: a layout resized by its handles has longer members,
        // members removed by the eraser are not counted (a member cut into two parts is two
        // members, as a member interrupted by a cutout is)
        const std::vector<QPolygonF> strokes = getStrokes(storage, annotationDictionary);
        info.pageLength = 0.0;
        for (const QPolygonF& stroke : strokes)
        {
            for (qsizetype i = 1; i < stroke.size(); ++i)
            {
                info.pageLength += QLineF(stroke[i - 1], stroke[i]).length();
            }
        }
        info.members = int(std::min(strokes.size(), size_t(MAXIMAL_MEMBERS) * 2));
        info.length = info.pageLength * info.scale;
    }
    else
    {
        info.scale = 0.0;
    }

    if (!std::isfinite(info.length) || info.length < 0.0)
    {
        info = Info();
    }
    return info;
}

}   // namespace pdf
