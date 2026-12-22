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

#include "pdfautotakeoff.h"
#include "pdfannotation.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocument.h"
#include "pdfexecutionpolicy.h"
#include "pdffont.h"
#include "pdfoperationcontrol.h"
#include "pdfoptionalcontent.h"
#include "pdfpagecontentprocessor.h"

#include "clipper2/clipper.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <functional>
#include <cmath>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <tuple>

namespace pdf
{

/// Reads the drawn paths of a page for the automatic takeoff
class PDFAutoTakeoffCollector : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    explicit PDFAutoTakeoffCollector(const PDFPage* page,
                                     const PDFDocument* document,
                                     const PDFFontCache* fontCache,
                                     const PDFICCProfileCache* iccProfileCache,
                                     const PDFCMS* cms,
                                     const PDFOptionalContentActivity* optionalContentActivity,
                                     const PDFMeshQualitySettings& meshQualitySettings,
                                     const std::map<PDFObjectReference, QString>* layerNames,
                                     std::vector<PDFAutoTakeoff::DrawnPath>* paths) :
        BaseClass(page, document, fontCache, iccProfileCache, cms, optionalContentActivity, QTransform(), meshQualitySettings),
        m_layerNames(layerNames),
        m_paths(paths)
    {

    }

protected:
    virtual bool isContentKindSuppressed(ContentKind kind) const override
    {
        switch (kind)
        {
            case ContentKind::Text:
            case ContentKind::Images:
            case ContentKind::Tiling:
                return true;

            default:
                return false;
        }
    }

    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override
    {
        if (text)
        {
            return;
        }

        addPath(path, stroke, fill, false, fillRule);
    }

    virtual bool performPathPaintingUsingShading(const QPainterPath& path, bool stroke, bool fill, const PDFShadingPattern* shadingPattern) override
    {
        Q_UNUSED(shadingPattern);

        // The shading is not drawn, only the filled shape is taken
        addPath(path, stroke, fill, true, Qt::WindingFill);
        return true;
    }

    virtual void performOptionalContentBegin(PDFObjectReference ocgOrOcmd) override
    {
        // A group, which is not a layer (a membership dictionary), keeps the layer of its parent
        QString layer = m_layers.empty() ? QString() : m_layers.back();
        auto it = m_layerNames->find(ocgOrOcmd);
        if (it != m_layerNames->cend())
        {
            layer = it->second;
        }

        m_layers.push_back(layer);
    }

    virtual void performOptionalContentEnd() override
    {
        if (!m_layers.empty())
        {
            m_layers.pop_back();
        }
    }

private:
    void addPath(const QPainterPath& path, bool stroke, bool fill, bool isShading, Qt::FillRule fillRule)
    {
        const PDFPageContentProcessorState* state = getGraphicState();
        const QTransform matrix = getCurrentWorldMatrix();

        PDFAutoTakeoff::DrawnPath drawnPath;
        drawnPath.isStroked = stroke && state->getStrokeColorWithAlpha().alpha() > 0;
        drawnPath.isFilled = fill && (isShading || state->getFillColorWithAlpha().alpha() > 0);
        drawnPath.isShading = isShading && fill;
        drawnPath.fillRule = fillRule;
        drawnPath.strokeColor = state->getStrokeColor();
        drawnPath.fillColor = isShading ? QColor(Qt::gray) : state->getFillColor();
        drawnPath.lineWidth = state->getLineWidth() * std::sqrt(std::abs(matrix.determinant()));
        drawnPath.layer = m_layers.empty() ? QString() : m_layers.back();

        if (!drawnPath.isStroked && !drawnPath.isFilled)
        {
            return;
        }

        for (const QPolygonF& polygon : path.toSubpathPolygons(matrix))
        {
            if (!polygon.isEmpty())
            {
                drawnPath.subpaths.push_back(polygon);
            }
        }

        if (!drawnPath.subpaths.empty())
        {
            m_paths->push_back(std::move(drawnPath));
        }
    }

    const std::map<PDFObjectReference, QString>* m_layerNames;
    std::vector<PDFAutoTakeoff::DrawnPath>* m_paths;
    std::vector<QString> m_layers;
};

class PDFAutoTakeoffHelper
{
public:
    PDFAutoTakeoffHelper() = delete;

    /// Precision of the Clipper2 calculations (decimal places of the page units)
    static constexpr int CLIPPER_PRECISION = 2;

    /// A piece covering most of the page in both directions is a frame of the sheet
    static bool isFrame(const PDFAutoTakeoffPiece& piece, const QRectF& pageRect)
    {
        const QRectF rect = piece.getBoundingRect();
        return pageRect.isValid() && rect.width() >= 0.85 * pageRect.width() && rect.height() >= 0.85 * pageRect.height();
    }

    static bool isNearlyWhite(const QColor& color)
    {
        return color.redF() >= 0.97 && color.greenF() >= 0.97 && color.blueF() >= 0.97;
    }

    static Clipper2Lib::PathD toPath(const std::vector<QPointF>& points)
    {
        Clipper2Lib::PathD path;
        path.reserve(points.size());
        for (const QPointF& point : points)
        {
            path.emplace_back(point.x(), point.y());
        }
        return path;
    }

    static Clipper2Lib::PathD toClosedPath(const QPolygonF& polygon)
    {
        Clipper2Lib::PathD path;
        path.reserve(polygon.size());
        for (const QPointF& point : polygon)
        {
            path.emplace_back(point.x(), point.y());
        }

        // The repeated first point of a closed subpath is not needed
        if (path.size() > 1 && path.front() == path.back())
        {
            path.pop_back();
        }
        return path;
    }

    static std::vector<QPointF> toPoints(const Clipper2Lib::PathD& path)
    {
        std::vector<QPointF> points;
        points.reserve(path.size());
        for (const Clipper2Lib::PointD& point : path)
        {
            points.emplace_back(point.x, point.y);
        }
        return points;
    }

    /// Converts the polygons (outer outlines and holes of any orientation, as Clipper2
    /// returns them) into the pieces, holes and pieces smaller than the limits are left out
    static void addPieces(const Clipper2Lib::PolyPathD& node, PDFReal minimalArea, std::vector<PDFAutoTakeoffPiece>& pieces)
    {
        for (const auto& child : node)
        {
            // Children of the root and of the holes are outer outlines
            const Clipper2Lib::PathD simplified = Clipper2Lib::SimplifyPath(child->Polygon(), 0.2, true);
            if (simplified.size() < 3)
            {
                continue;
            }

            PDFAutoTakeoffPiece piece;
            piece.points = toPoints(simplified);
            PDFReal area = std::abs(Clipper2Lib::Area(simplified));

            const PDFReal minimalHoleArea = qMax(16.0, minimalArea * 0.1);
            for (const auto& hole : *child)
            {
                const Clipper2Lib::PathD simplifiedHole = Clipper2Lib::SimplifyPath(hole->Polygon(), 0.2, true);
                const PDFReal holeArea = std::abs(Clipper2Lib::Area(simplifiedHole));
                if (simplifiedHole.size() >= 3 && holeArea >= minimalHoleArea)
                {
                    piece.holes.push_back(toPoints(simplifiedHole));
                    area -= holeArea;
                }

                // Islands inside of the hole
                addPieces(*hole, minimalArea, pieces);
            }

            piece.value = area;
            if (area >= minimalArea)
            {
                pieces.push_back(std::move(piece));
            }
        }
    }

    static std::vector<PDFAutoTakeoffPiece> createPieces(const Clipper2Lib::PathsD& paths, PDFReal minimalArea)
    {
        std::vector<PDFAutoTakeoffPiece> pieces;
        if (paths.empty())
        {
            return pieces;
        }

        Clipper2Lib::ClipperD clipper(CLIPPER_PRECISION);
        clipper.AddSubject(paths);
        Clipper2Lib::PolyTreeD tree;
        clipper.Execute(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::NonZero, tree);
        addPieces(tree, minimalArea, pieces);

        std::sort(pieces.begin(), pieces.end(), [](const auto& l, const auto& r) { return l.value > r.value; });
        return pieces;
    }

    static void collectWithoutSmallHoles(const Clipper2Lib::PolyPathD& node, PDFReal minimalHoleArea, Clipper2Lib::PathsD& paths)
    {
        for (const auto& outer : node)
        {
            paths.push_back(outer->Polygon());
            for (const auto& hole : *outer)
            {
                if (std::abs(Clipper2Lib::Area(hole->Polygon())) >= minimalHoleArea)
                {
                    paths.push_back(hole->Polygon());
                }

                collectWithoutSmallHoles(*hole, minimalHoleArea, paths);
            }
        }
    }

    /// Returns the united polygons without the holes smaller than the area
    static Clipper2Lib::PathsD removeSmallHoles(const Clipper2Lib::PathsD& paths, PDFReal minimalHoleArea)
    {
        Clipper2Lib::ClipperD clipper(CLIPPER_PRECISION);
        clipper.AddSubject(paths);
        Clipper2Lib::PolyTreeD tree;
        clipper.Execute(Clipper2Lib::ClipType::Union, Clipper2Lib::FillRule::NonZero, tree);

        Clipper2Lib::PathsD result;
        collectWithoutSmallHoles(tree, minimalHoleArea, result);
        return result;
    }

    /// Direction of the end of the chain pointing out of the chain (unit vector)
    static QPointF getEndDirection(const std::vector<QPointF>& points, bool atStart)
    {
        if (points.size() < 2)
        {
            return QPointF();
        }

        // Direction of the last part of the chain, at least of a short length,
        // so a tiny last segment of a curve does not decide it
        const QPointF end = atStart ? points.front() : points.back();
        QPointF direction;
        const int count = int(points.size());
        for (int i = 1; i < count; ++i)
        {
            const QPointF other = atStart ? points[i] : points[count - 1 - i];
            direction = end - other;
            if (std::hypot(direction.x(), direction.y()) >= 2.0)
            {
                break;
            }
        }

        const PDFReal length = std::hypot(direction.x(), direction.y());
        return length > 0.0 ? direction / length : QPointF();
    }

    static PDFReal dot(const QPointF& a, const QPointF& b)
    {
        return a.x() * b.x() + a.y() * b.y();
    }

    /// Distance of the point from the line going through two points
    static PDFReal getLineDistance(const QPointF& point, const QPointF& a, const QPointF& b)
    {
        const QPointF direction = b - a;
        const PDFReal length = std::hypot(direction.x(), direction.y());
        const QPointF vector = point - a;
        return length > 0.0 ? std::abs(vector.x() * direction.y() - vector.y() * direction.x()) / length : std::hypot(vector.x(), vector.y());
    }

    /// Distance of the point from the segment
    static PDFReal getSegmentDistance(const QPointF& point, const QPointF& a, const QPointF& b)
    {
        const QPointF direction = b - a;
        const PDFReal squaredLength = dot(direction, direction);
        const PDFReal t = squaredLength > 0.0 ? qBound(0.0, dot(point - a, direction) / squaredLength, 1.0) : 0.0;
        const QPointF nearest = a + direction * t;
        return std::hypot(point.x() - nearest.x(), point.y() - nearest.y());
    }

    /// Geometry of the measured markups of a page (lines, polylines, polygons)
    struct MarkupGeometry
    {
        std::vector<QPointF> points;
        bool isClosed = false;
        QRectF rect;
    };

    /// Returns true, if the rectangle lies in the other one enlarged by the margin
    /// (a straight horizontal or vertical line has a rectangle without a height
    /// or a width, for which QRectF::contains fails)
    static bool isInside(const QRectF& rect, const QRectF& other, PDFReal margin)
    {
        return rect.left() >= other.left() - margin && rect.right() <= other.right() + margin &&
               rect.top() >= other.top() - margin && rect.bottom() <= other.bottom() + margin;
    }

    static QRectF getBoundingRect(const std::vector<QPointF>& points)
    {
        PDFAutoTakeoffPiece piece;
        piece.points = points;
        return piece.getBoundingRect();
    }

    static std::vector<MarkupGeometry> getMarkupGeometry(const PDFDocument* document, PDFInteger pageIndex)
    {
        std::vector<MarkupGeometry> result;
        const PDFCatalog* catalog = document->getCatalog();
        if (pageIndex < 0 || pageIndex >= PDFInteger(catalog->getPageCount()))
        {
            return result;
        }

        const PDFObjectStorage* storage = &document->getStorage();
        for (const PDFObjectReference& reference : catalog->getPage(size_t(pageIndex))->getAnnotations())
        {
            MarkupGeometry geometry;
            try
            {
                PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, reference);
                if (const PDFPolygonalGeometryAnnotation* polygonal = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.data()))
                {
                    geometry.isClosed = polygonal->getType() == AnnotationType::Polygon;
                    if (!polygonal->getPath().isEmpty())
                    {
                        const QList<QPolygonF> subpaths = polygonal->getPath().toSubpathPolygons();
                        if (!subpaths.isEmpty())
                        {
                            geometry.points.assign(subpaths.front().cbegin(), subpaths.front().cend());
                        }
                    }
                    else
                    {
                        geometry.points = polygonal->getVertices();
                    }
                }
                else if (const PDFLineAnnotation* line = dynamic_cast<const PDFLineAnnotation*>(annotation.data()))
                {
                    geometry.points = { line->getLine().p1(), line->getLine().p2() };
                }
            }
            catch (const PDFException&)
            {
                continue;
            }

            if (geometry.isClosed && geometry.points.size() > 1 && geometry.points.front() == geometry.points.back())
            {
                geometry.points.pop_back();
            }

            if (geometry.points.size() >= 2)
            {
                geometry.rect = getBoundingRect(geometry.points);
                result.push_back(std::move(geometry));
            }
        }

        return result;
    }

    static qint64 getCellKey(qint64 x, qint64 y)
    {
        return (x << 32) ^ (y & 0xFFFFFFFF);
    }

    /// Quantized key of a point (for the removal of repeated segments)
    static std::pair<qint64, qint64> quantize(const QPointF& point)
    {
        return { qint64(std::llround(point.x() * 20.0)), qint64(std::llround(point.y() * 20.0)) };
    }

    static QString getColorKey(const QColor& color)
    {
        return color.name(QColor::HexRgb);
    }

    static void normalizeOrientation(Clipper2Lib::PathD& path)
    {
        if (Clipper2Lib::Area(path) < 0.0)
        {
            std::reverse(path.begin(), path.end());
        }
    }

    static QString getTitleCase(const QString& text)
    {
        QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (QString& word : words)
        {
            word = word.toLower();
            word[0] = word[0].toUpper();
        }
        return words.join(QLatin1Char(' '));
    }

    static PDFAutoTakeoffProposal createProposal(PDFAutoTakeoffKind kind,
                                                 PDFAutoTakeoffSource source,
                                                 PDFInteger pageIndex,
                                                 const QString& layer,
                                                 const QColor& color,
                                                 PDFReal lineWidth,
                                                 int pathCount)
    {
        PDFAutoTakeoffProposal proposal;
        proposal.kind = kind;
        proposal.source = source;
        proposal.pageIndex = pageIndex;
        proposal.layer = layer;
        proposal.color = color;
        proposal.lineWidth = lineWidth;
        proposal.pathCount = pathCount;
        proposal.isSuggested = PDFAutoTakeoff::isSuggestedLayer(layer, kind);
        return proposal;
    }
};

int PDFAutoTakeoffProposal::getSecondLineCount() const
{
    return int(std::count_if(pieces.cbegin(), pieces.cend(), [](const PDFAutoTakeoffPiece& piece) { return piece.isSecondLine; }));
}

int PDFAutoTakeoffProposal::getMeasuredCount() const
{
    return int(std::count_if(pieces.cbegin(), pieces.cend(), [](const PDFAutoTakeoffPiece& piece) { return piece.isMeasured; }));
}

QRectF PDFAutoTakeoffPiece::getBoundingRect() const
{
    if (points.empty())
    {
        return QRectF();
    }

    PDFReal minX = points.front().x();
    PDFReal maxX = minX;
    PDFReal minY = points.front().y();
    PDFReal maxY = minY;
    for (const QPointF& point : points)
    {
        minX = qMin(minX, point.x());
        maxX = qMax(maxX, point.x());
        minY = qMin(minY, point.y());
        maxY = qMax(maxY, point.y());
    }
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
}

PDFReal PDFAutoTakeoffProposal::getTotal() const
{
    return std::accumulate(pieces.cbegin(), pieces.cend(), 0.0, [](PDFReal value, const PDFAutoTakeoffPiece& piece) { return value + piece.value; });
}

QString PDFAutoTakeoffProposal::getKey() const
{
    const QString kindKey = kind == PDFAutoTakeoffKind::Run ? QStringLiteral("run") : QStringLiteral("area");
    if (kind == PDFAutoTakeoffKind::Area && !layer.isEmpty() && PDFAutoTakeoff::isHatchLayer(layer))
    {
        // Hatch layers are one proposal regardless of the colors
        return QStringLiteral("%1|%2").arg(kindKey, layer);
    }

    QString sourceKey;
    switch (source)
    {
        case PDFAutoTakeoffSource::Lines:
            sourceKey = QStringLiteral("lines");
            break;
        case PDFAutoTakeoffSource::Fill:
            sourceKey = QStringLiteral("fill");
            break;
        case PDFAutoTakeoffSource::Hatch:
            sourceKey = QStringLiteral("hatch");
            break;
    }

    const QString styleKey = lineStyle == PDFAutoTakeoffLineStyle::Dashed ? QStringLiteral("dashed") : QStringLiteral("continuous");
    QString key = QStringLiteral("%1|%2|%3|%4").arg(kindKey, sourceKey, layer, color.name(QColor::HexRgb));
    if (source != PDFAutoTakeoffSource::Fill)
    {
        key += QStringLiteral("|%1|%2").arg(QString::number(lineWidth, 'f', 2), styleKey);
    }
    return key;
}

QString PDFAutoTakeoffProposal::getDescription() const
{
    QStringList parts;
    if (!layer.isEmpty())
    {
        parts << PDFTranslationContext::tr("Layer %1").arg(layer);
    }

    const QString colorName = PDFAutoTakeoff::getColorName(color);
    switch (source)
    {
        case PDFAutoTakeoffSource::Lines:
        {
            const QString width = lineWidth > 0.05 ? PDFTranslationContext::tr("%1 pt").arg(QString::number(lineWidth, 'g', 3)) : PDFTranslationContext::tr("hairline");
            if (lineStyle == PDFAutoTakeoffLineStyle::Dashed)
            {
                parts << PDFTranslationContext::tr("%1 dashed line, %2").arg(colorName, width);
            }
            else
            {
                parts << PDFTranslationContext::tr("%1 line, %2").arg(colorName, width);
            }
            break;
        }

        case PDFAutoTakeoffSource::Fill:
            parts << PDFTranslationContext::tr("%1 fill").arg(colorName);
            break;

        case PDFAutoTakeoffSource::Hatch:
            parts << PDFTranslationContext::tr("%1 hatch").arg(colorName);
            break;
    }

    return parts.join(QStringLiteral(", "));
}

QString PDFAutoTakeoffProposal::getSuggestedName() const
{
    if (!layer.isEmpty())
    {
        // Layer names of CAD standards: discipline prefix, words separated by dashes,
        // hatch suffix ("P-DRIVEWAY-HATCH" -> "Driveway", "E-CONDUIT-UG" -> "Conduit Ug")
        QString name = layer;
        const int dollar = name.lastIndexOf(QLatin1Char('$'));
        if (dollar >= 0)
        {
            // Layers of external references "Drawing$0$LAYER"
            name = name.mid(dollar + 1);
        }

        name.replace(QRegularExpression(QStringLiteral("^[A-Z]{1,2}[-_]"), QRegularExpression::CaseInsensitiveOption), QString());
        name.replace(QRegularExpression(QStringLiteral("[-_ ](HATCH|HTCH|PATT|PAT)$"), QRegularExpression::CaseInsensitiveOption), QString());
        name.replace(QRegularExpression(QStringLiteral("[-_]+")), QStringLiteral(" "));
        name = PDFAutoTakeoffHelper::getTitleCase(name.trimmed());

        // Layer "0" and layers named by numbers only are not names of things
        static const QRegularExpression letterExpression(QStringLiteral("[A-Za-z]"));
        if (name.contains(letterExpression))
        {
            return name;
        }
    }

    const QString colorName = PDFAutoTakeoffHelper::getTitleCase(PDFAutoTakeoff::getColorName(color));
    switch (source)
    {
        case PDFAutoTakeoffSource::Lines:
            return lineStyle == PDFAutoTakeoffLineStyle::Dashed ? PDFTranslationContext::tr("Dashed %1 Line").arg(colorName) : PDFTranslationContext::tr("%1 Line").arg(colorName);

        case PDFAutoTakeoffSource::Fill:
            return PDFTranslationContext::tr("%1 Area").arg(colorName);

        case PDFAutoTakeoffSource::Hatch:
            return PDFTranslationContext::tr("%1 Hatch Area").arg(colorName);
    }

    return QString();
}

std::vector<PDFAutoTakeoff::DrawnPath> PDFAutoTakeoff::readPaths(const PDFDocument* document, PDFInteger pageIndex, const PDFOperationControl* operationControl)
{
    std::vector<DrawnPath> paths;
    if (!document || pageIndex < 0 || size_t(pageIndex) >= document->getCatalog()->getPageCount())
    {
        return paths;
    }

    const PDFPage* page = document->getCatalog()->getPage(size_t(pageIndex));

    std::map<PDFObjectReference, QString> layerNames;
    const PDFOptionalContentProperties* properties = document->getCatalog()->getOptionalContentProperties();
    for (const PDFObjectReference& reference : properties->getAllOptionalContentGroups())
    {
        layerNames[reference] = properties->getOptionalContentGroup(reference).getName();
    }

    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFCMSGeneric cms;
    PDFMeshQualitySettings meshQualitySettings;
    PDFOptionalContentActivity optionalContentActivity(document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(document), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);

    PDFAutoTakeoffCollector collector(page, document, &fontCache, &iccProfileCache, &cms, &optionalContentActivity, meshQualitySettings, &layerNames, &paths);
    collector.setOperationControl(operationControl);
    collector.processContents();

    return paths;
}

PDFAutoTakeoffProposals PDFAutoTakeoff::findProposals(const PDFDocument* document,
                                                      PDFInteger pageIndex,
                                                      const PDFAutoTakeoffSettings& settings,
                                                      const PDFOperationControl* operationControl)
{
    if (!document || pageIndex < 0 || size_t(pageIndex) >= document->getCatalog()->getPageCount())
    {
        return { };
    }

    const PDFPage* page = document->getCatalog()->getPage(size_t(pageIndex));
    const std::vector<DrawnPath> paths = readPaths(document, pageIndex, operationControl);
    if (PDFOperationControl::isOperationCancelled(operationControl))
    {
        return { };
    }

    return createProposals(paths, page->getMediaBox(), pageIndex, settings, operationControl);
}

PDFAutoTakeoffProposals PDFAutoTakeoff::createProposals(const std::vector<DrawnPath>& paths,
                                                        const QRectF& pageRect,
                                                        PDFInteger pageIndex,
                                                        const PDFAutoTakeoffSettings& settings,
                                                        const PDFOperationControl* operationControl)
{
    using Helper = PDFAutoTakeoffHelper;

    // Lines drawn the same way: layer, color and width
    struct LineGroup
    {
        QString layer;
        QColor color;
        PDFReal lineWidth = 0.0;
        int pathCount = 0;
        std::vector<std::vector<QPointF>> lines;
    };

    // Fills drawn the same way: layer and color
    struct FillGroup
    {
        QString layer;
        QColor color;
        bool isShading = false;
        int pathCount = 0;
        std::vector<std::vector<QPolygonF>> fills;
        std::vector<Qt::FillRule> fillRules;
    };

    // Everything of a hatch layer (lines and fills of all colors)
    struct HatchGroup
    {
        QString layer;
        std::map<QRgb, int> colors;
        int pathCount = 0;
        std::vector<std::vector<QPointF>> lines;
        std::vector<QPolygonF> polygons;
    };

    std::map<std::tuple<QString, QRgb, qint64>, LineGroup> lineGroups;
    std::map<std::tuple<QString, QRgb, bool>, FillGroup> fillGroups;
    std::map<QString, HatchGroup> hatchGroups;

    for (const DrawnPath& path : paths)
    {
        if (!path.layer.isEmpty() && isHatchLayer(path.layer))
        {
            HatchGroup& group = hatchGroups[path.layer];
            group.layer = path.layer;
            ++group.pathCount;
            for (const QPolygonF& subpath : path.subpaths)
            {
                if (path.isFilled && subpath.size() >= 3)
                {
                    group.polygons.push_back(subpath);
                    ++group.colors[path.fillColor.rgb()];
                }
                else if (path.isStroked)
                {
                    group.lines.emplace_back(subpath.cbegin(), subpath.cend());
                    ++group.colors[path.strokeColor.rgb()];
                }
            }
            continue;
        }

        if (path.isStroked && !Helper::isNearlyWhite(path.strokeColor))
        {
            const qint64 widthKey = std::llround(path.lineWidth * 100.0);
            LineGroup& group = lineGroups[std::make_tuple(path.layer, path.strokeColor.rgb(), widthKey)];
            group.layer = path.layer;
            group.color = path.strokeColor;
            group.lineWidth = widthKey / 100.0;
            ++group.pathCount;
            for (const QPolygonF& subpath : path.subpaths)
            {
                group.lines.emplace_back(subpath.cbegin(), subpath.cend());
            }
        }

        if (path.isFilled && (path.isShading || !Helper::isNearlyWhite(path.fillColor)))
        {
            FillGroup& group = fillGroups[std::make_tuple(path.layer, path.fillColor.rgb(), path.isShading)];
            group.layer = path.layer;
            group.color = path.fillColor;
            group.isShading = path.isShading;
            ++group.pathCount;

            std::vector<QPolygonF> polygons;
            for (const QPolygonF& subpath : path.subpaths)
            {
                if (subpath.size() >= 3)
                {
                    polygons.push_back(subpath);
                }
            }

            if (!polygons.empty())
            {
                group.fills.push_back(std::move(polygons));
                group.fillRules.push_back(path.fillRule);
            }
        }
    }

    const PDFReal pageArea = pageRect.width() * pageRect.height();
    auto filterPieces = [&](std::vector<PDFAutoTakeoffPiece>& pieces)
    {
        std::erase_if(pieces, [&](const PDFAutoTakeoffPiece& piece)
        {
            // Frames of the sheet and backgrounds of the whole sheet are not a takeoff
            return Helper::isFrame(piece, pageRect) || (pageArea > 0.0 && piece.value > 0.5 * pageArea && piece.holes.empty() && piece.points.size() <= 8);
        });
    };

    auto getHatchDistance = [&](const std::vector<std::vector<QPointF>>& elements, PDFReal lineWidth)
    {
        if (settings.hatchClosing > 0.0)
        {
            return settings.hatchClosing;
        }

        // Elements of a square grid of dots are joined also across the diagonal
        return qBound(0.5, 0.75 * estimateHatchSpacing(elements) + 0.5 * lineWidth, 36.0);
    };

    std::vector<std::function<void(PDFAutoTakeoffProposals&)>> tasks;

    for (auto& item : lineGroups)
    {
        const LineGroup* group = &item.second;
        tasks.emplace_back([&, group](PDFAutoTakeoffProposals& result)
        {
            const std::vector<std::vector<QPointF>> elements = getElements(group->lines, settings.joinTolerance);
            const bool isHatch = isHatchLike(elements, settings.minimalHatchElements);

            std::vector<PDFReal> lengths;
            for (const auto& element : elements)
            {
                lengths.push_back(getPolylineLength(element));
            }
            std::sort(lengths.begin(), lengths.end());
            const PDFReal medianLength = lengths.empty() ? 0.0 : lengths[lengths.size() / 2];

            if (settings.findAreas && isHatch && !PDFOperationControl::isOperationCancelled(operationControl))
            {
                PDFAutoTakeoffProposal proposal = Helper::createProposal(PDFAutoTakeoffKind::Area, PDFAutoTakeoffSource::Hatch, pageIndex, group->layer, group->color, group->lineWidth, group->pathCount);
                proposal.pieces = closeHatch(elements, { }, getHatchDistance(elements, group->lineWidth), settings.minimalArea);
                filterPieces(proposal.pieces);
                if (!proposal.pieces.empty())
                {
                    result.push_back(std::move(proposal));
                }
            }

            // Dots and dashes of a hatch are not runs
            if (settings.findRuns && !(isHatch && medianLength < settings.minimalRunLength) && !PDFOperationControl::isOperationCancelled(operationControl))
            {
                std::vector<PDFAutoTakeoffPiece> runs = joinLines(group->lines, settings.joinTolerance, settings.gapTolerance);
                std::erase_if(runs, [&](const PDFAutoTakeoffPiece& piece) { return piece.value < settings.minimalRunLength; });
                filterPieces(runs);

                PDFAutoTakeoffProposal continuous = Helper::createProposal(PDFAutoTakeoffKind::Run, PDFAutoTakeoffSource::Lines, pageIndex, group->layer, group->color, group->lineWidth, group->pathCount);
                PDFAutoTakeoffProposal dashed = continuous;
                dashed.lineStyle = PDFAutoTakeoffLineStyle::Dashed;

                for (PDFAutoTakeoffPiece& run : runs)
                {
                    // Only the gaps of dashed lines are bridged
                    const bool isDashed = run.gapCount > 0;
                    (isDashed ? dashed : continuous).pieces.push_back(std::move(run));
                }

                for (PDFAutoTakeoffProposal* proposal : { &continuous, &dashed })
                {
                    if (!proposal->pieces.empty())
                    {
                        std::sort(proposal->pieces.begin(), proposal->pieces.end(), [](const auto& l, const auto& r) { return l.value > r.value; });
                        if (settings.doubleLineDistance > 0.0)
                        {
                            markSecondLines(proposal->pieces, settings.doubleLineDistance);
                        }
                        result.push_back(std::move(*proposal));
                    }
                }
            }
        });
    }

    if (settings.findAreas)
    {
        for (auto& item : fillGroups)
        {
            const FillGroup* group = &item.second;
            tasks.emplace_back([&, group](PDFAutoTakeoffProposals& result)
            {
                PDFAutoTakeoffProposal proposal = Helper::createProposal(PDFAutoTakeoffKind::Area, PDFAutoTakeoffSource::Fill, pageIndex, group->layer, group->color, 0.0, group->pathCount);
                proposal.pieces = uniteFills(group->fills, group->fillRules, settings.minimalArea);
                filterPieces(proposal.pieces);

                if (proposal.pieces.empty() && int(group->fills.size()) >= settings.minimalHatchElements)
                {
                    // Small filled shapes of a pattern (dots of a hatch)
                    std::vector<QPolygonF> polygons;
                    std::vector<std::vector<QPointF>> outlines;
                    for (const std::vector<QPolygonF>& fill : group->fills)
                    {
                        for (const QPolygonF& polygon : fill)
                        {
                            polygons.push_back(polygon);
                            outlines.emplace_back(polygon.cbegin(), polygon.cend());
                        }
                    }

                    if (isHatchLike(outlines, settings.minimalHatchElements))
                    {
                        proposal.source = PDFAutoTakeoffSource::Hatch;
                        proposal.pieces = closeHatch({ }, polygons, getHatchDistance(outlines, 0.0), settings.minimalArea);
                        filterPieces(proposal.pieces);
                    }
                }

                if (!proposal.pieces.empty())
                {
                    result.push_back(std::move(proposal));
                }
            });
        }

        for (auto& item : hatchGroups)
        {
            const HatchGroup* group = &item.second;
            tasks.emplace_back([&, group](PDFAutoTakeoffProposals& result)
            {
                // The most used color is the color of the hatch
                QRgb color = 0;
                int colorCount = -1;
                for (const auto& [rgb, count] : group->colors)
                {
                    if (count > colorCount)
                    {
                        color = rgb;
                        colorCount = count;
                    }
                }

                PDFAutoTakeoffProposal proposal = Helper::createProposal(PDFAutoTakeoffKind::Area, PDFAutoTakeoffSource::Hatch, pageIndex, group->layer, QColor::fromRgb(color), 0.0, group->pathCount);
                proposal.isSuggested = proposal.isSuggested || isSuggestedLayer(proposal.getSuggestedName(), PDFAutoTakeoffKind::Area);

                // Filled shapes are united exactly, a pattern of lines or small shapes is closed
                std::vector<std::vector<QPointF>> elements = getElements(group->lines, settings.joinTolerance);
                std::vector<QPolygonF> polygons = group->polygons;
                std::vector<std::vector<QPointF>> spacingElements = elements;
                for (const QPolygonF& polygon : polygons)
                {
                    spacingElements.emplace_back(polygon.cbegin(), polygon.cend());
                }

                proposal.pieces = closeHatch(elements, polygons, getHatchDistance(spacingElements, 0.0), settings.minimalArea);
                filterPieces(proposal.pieces);
                if (!proposal.pieces.empty())
                {
                    result.push_back(std::move(proposal));
                }
            });
        }
    }

    std::vector<PDFAutoTakeoffProposals> results(tasks.size());
    std::vector<size_t> indices(tasks.size());
    std::iota(indices.begin(), indices.end(), size_t(0));
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.begin(), indices.end(), [&](size_t index)
    {
        if (!PDFOperationControl::isOperationCancelled(operationControl))
        {
            tasks[index](results[index]);
        }
    });

    PDFAutoTakeoffProposals proposals;
    for (PDFAutoTakeoffProposals& result : results)
    {
        std::move(result.begin(), result.end(), std::back_inserter(proposals));
    }

    if (PDFOperationControl::isOperationCancelled(operationControl))
    {
        return { };
    }

    std::stable_sort(proposals.begin(), proposals.end(), [](const PDFAutoTakeoffProposal& l, const PDFAutoTakeoffProposal& r)
    {
        return std::make_tuple(!l.isSuggested, int(l.kind), -l.getTotal(), l.getKey()) < std::make_tuple(!r.isSuggested, int(r.kind), -r.getTotal(), r.getKey());
    });

    return proposals;
}

std::vector<std::vector<QPointF>> PDFAutoTakeoff::getElements(const std::vector<std::vector<QPointF>>& lines, PDFReal joinTolerance)
{
    std::vector<std::vector<QPointF>> elements;
    // Dots (lines shorter than the tolerance, which touch nothing) are elements too
    std::vector<QPointF> dots;
    for (PDFAutoTakeoffPiece& piece : joinLines(lines, joinTolerance, 0.0, &dots))
    {
        if (piece.isClosed && !piece.points.empty())
        {
            piece.points.push_back(piece.points.front());
        }
        elements.push_back(std::move(piece.points));
    }

    for (const QPointF& dot : dots)
    {
        elements.push_back({ dot });
    }

    return elements;
}

std::vector<PDFAutoTakeoffPiece> PDFAutoTakeoff::joinLines(const std::vector<std::vector<QPointF>>& lines,
                                                           PDFReal joinTolerance,
                                                           PDFReal gapTolerance,
                                                           std::vector<QPointF>* dots)
{
    using Helper = PDFAutoTakeoffHelper;

    std::vector<PDFAutoTakeoffPiece> pieces;
    joinTolerance = qMax(joinTolerance, 1e-3);

    // 1) Nodes: ends of the segments closer than the tolerance are one node
    std::vector<QPointF> nodes;
    QHash<qint64, std::vector<int>> grid;
    auto getNode = [&](const QPointF& point) -> int
    {
        const qint64 cellX = qint64(std::floor(point.x() / joinTolerance));
        const qint64 cellY = qint64(std::floor(point.y() / joinTolerance));
        int bestNode = -1;
        PDFReal bestDistance = joinTolerance;
        for (qint64 dx = -1; dx <= 1; ++dx)
        {
            for (qint64 dy = -1; dy <= 1; ++dy)
            {
                auto it = grid.constFind(Helper::getCellKey(cellX + dx, cellY + dy));
                if (it == grid.cend())
                {
                    continue;
                }

                for (int node : *it)
                {
                    const PDFReal distance = std::hypot(nodes[node].x() - point.x(), nodes[node].y() - point.y());
                    if (distance <= bestDistance)
                    {
                        bestDistance = distance;
                        bestNode = node;
                    }
                }
            }
        }

        if (bestNode < 0)
        {
            bestNode = int(nodes.size());
            nodes.push_back(point);
            grid[Helper::getCellKey(cellX, cellY)].push_back(bestNode);
        }
        return bestNode;
    };

    // 2) Segments (repeated segments, drawn twice, are taken once)
    struct Segment
    {
        int node1 = -1;
        int node2 = -1;
    };

    std::vector<Segment> drawnSegments;
    {
        std::set<std::pair<int, int>> usedSegments;
        for (const std::vector<QPointF>& line : lines)
        {
            if (line.size() == 1)
            {
                getNode(line.front());
            }

            for (size_t i = 1; i < line.size(); ++i)
            {
                const int node1 = getNode(line[i - 1]);
                const int node2 = getNode(line[i]);
                if (node1 != node2 && usedSegments.insert(std::minmax(node1, node2)).second)
                {
                    drawnSegments.push_back({ node1, node2 });
                }
            }
        }
    }

    // Lines drawn over each other (a line drawn once whole and once in parts, lines
    // overlapping in a part of their length) are split at the ends of the other
    // lines lying on them. Their common parts are the same segments then, taken once.
    std::vector<Segment> segments;
    {
        std::vector<std::vector<int>> nodeSegments(nodes.size());
        for (int i = 0; i < int(drawnSegments.size()); ++i)
        {
            nodeSegments[drawnSegments[i].node1].push_back(i);
            nodeSegments[drawnSegments[i].node2].push_back(i);
        }

        const PDFReal cellSize = 16.0 * joinTolerance;
        QHash<qint64, std::vector<int>> nodeGrid;
        for (int node = 0; node < int(nodes.size()); ++node)
        {
            nodeGrid[Helper::getCellKey(qint64(std::floor(nodes[node].x() / cellSize)), qint64(std::floor(nodes[node].y() / cellSize)))].push_back(node);
        }

        std::set<std::pair<int, int>> usedSegments;
        auto addSegment = [&](int node1, int node2)
        {
            if (node1 != node2 && usedSegments.insert(std::minmax(node1, node2)).second)
            {
                segments.push_back({ node1, node2 });
            }
        };

        std::vector<qint64> cells;
        std::vector<std::pair<PDFReal, int>> splits;
        for (const Segment& segment : drawnSegments)
        {
            const QPointF a = nodes[segment.node1];
            const QPointF b = nodes[segment.node2];
            const QPointF direction = b - a;
            const PDFReal length = std::hypot(direction.x(), direction.y());

            // Cells of the nodes along the segment
            cells.clear();
            const int steps = qMax(1, int(std::ceil(length / cellSize)));
            for (int step = 0; step <= steps; ++step)
            {
                const QPointF point = a + direction * (PDFReal(step) / PDFReal(steps));
                const qint64 cellX = qint64(std::floor(point.x() / cellSize));
                const qint64 cellY = qint64(std::floor(point.y() / cellSize));
                for (qint64 dx = -1; dx <= 1; ++dx)
                {
                    for (qint64 dy = -1; dy <= 1; ++dy)
                    {
                        cells.push_back(Helper::getCellKey(cellX + dx, cellY + dy));
                    }
                }
            }
            std::sort(cells.begin(), cells.end());
            cells.erase(std::unique(cells.begin(), cells.end()), cells.end());

            splits.clear();
            for (qint64 cell : cells)
            {
                auto it = nodeGrid.constFind(cell);
                if (it == nodeGrid.cend())
                {
                    continue;
                }

                for (int node : *it)
                {
                    if (node == segment.node1 || node == segment.node2)
                    {
                        continue;
                    }

                    // A node inside of the segment
                    const QPointF point = nodes[node];
                    const PDFReal position = Helper::dot(point - a, direction) / length;
                    if (position <= joinTolerance || position >= length - joinTolerance || Helper::getLineDistance(point, a, b) > joinTolerance)
                    {
                        continue;
                    }

                    // ... of a line going along the segment (a line crossing or
                    // touching the segment at the node does not split it)
                    for (int other : nodeSegments[node])
                    {
                        const Segment& otherSegment = drawnSegments[other];
                        const QPointF otherPoint = nodes[otherSegment.node1 == node ? otherSegment.node2 : otherSegment.node1];
                        if (Helper::getLineDistance(otherPoint, a, b) <= joinTolerance ||
                            (Helper::getLineDistance(a, point, otherPoint) <= joinTolerance && Helper::getLineDistance(b, point, otherPoint) <= joinTolerance))
                        {
                            splits.emplace_back(position, node);
                            break;
                        }
                    }
                }
            }

            std::sort(splits.begin(), splits.end());
            int previousNode = segment.node1;
            for (const auto& split : splits)
            {
                addSegment(previousNode, split.second);
                previousNode = split.second;
            }
            addSegment(previousNode, segment.node2);
        }
    }

    std::vector<std::vector<int>> adjacency(nodes.size());
    for (int i = 0; i < int(segments.size()); ++i)
    {
        adjacency[segments[i].node1].push_back(i);
        adjacency[segments[i].node2].push_back(i);
    }

    if (dots)
    {
        for (int node = 0; node < int(nodes.size()); ++node)
        {
            if (adjacency[node].empty())
            {
                dots->push_back(nodes[node]);
            }
        }
    }

    // 3) Chains between the ends and the junctions
    struct Chain
    {
        std::vector<int> nodes;
        bool isClosed = false;
    };

    std::vector<Chain> chains;
    std::vector<bool> visited(segments.size(), false);
    auto walk = [&](int startNode, int startSegment) -> Chain
    {
        Chain chain;
        chain.nodes.push_back(startNode);
        int node = startNode;
        int segment = startSegment;
        while (segment >= 0 && !visited[segment])
        {
            visited[segment] = true;
            node = segments[segment].node1 == node ? segments[segment].node2 : segments[segment].node1;
            chain.nodes.push_back(node);

            segment = -1;
            if (adjacency[node].size() == 2 && node != startNode)
            {
                for (int next : adjacency[node])
                {
                    if (!visited[next])
                    {
                        segment = next;
                    }
                }
            }
        }

        if (chain.nodes.size() > 2 && chain.nodes.front() == chain.nodes.back())
        {
            chain.nodes.pop_back();
            chain.isClosed = true;
        }
        return chain;
    };

    for (int node = 0; node < int(nodes.size()); ++node)
    {
        if (adjacency[node].size() != 2)
        {
            for (int segment : adjacency[node])
            {
                if (!visited[segment])
                {
                    chains.push_back(walk(node, segment));
                }
            }
        }
    }

    for (int segment = 0; segment < int(segments.size()); ++segment)
    {
        if (!visited[segment])
        {
            // Cycle, all nodes have two segments
            chains.push_back(walk(segments[segment].node1, segment));
        }
    }

    // 4) Gaps of dashed lines: free ends continuing into each other
    struct End
    {
        int chain = -1;
        bool atStart = false;
        QPointF point;
        QPointF direction;
    };

    auto getChainPoints = [&](const Chain& chain)
    {
        std::vector<QPointF> points;
        points.reserve(chain.nodes.size());
        for (int node : chain.nodes)
        {
            points.push_back(nodes[node]);
        }
        return points;
    };

    std::vector<std::array<int, 2>> bridges(chains.size(), { -1, -1 });    // index of the end joined to the start / end of the chain
    std::vector<End> ends;
    if (gapTolerance > joinTolerance)
    {
        for (int i = 0; i < int(chains.size()); ++i)
        {
            const Chain& chain = chains[i];
            if (chain.isClosed)
            {
                continue;
            }

            const std::vector<QPointF> points = getChainPoints(chain);
            for (bool atStart : { true, false })
            {
                // A free end only - an end at a junction is not a gap
                const int node = atStart ? chain.nodes.front() : chain.nodes.back();
                if (adjacency[node].size() != 1)
                {
                    continue;
                }

                End end;
                end.chain = i;
                end.atStart = atStart;
                end.point = atStart ? points.front() : points.back();
                end.direction = Helper::getEndDirection(points, atStart);
                ends.push_back(end);
            }
        }

        QHash<qint64, std::vector<int>> endGrid;
        for (int i = 0; i < int(ends.size()); ++i)
        {
            endGrid[Helper::getCellKey(qint64(std::floor(ends[i].point.x() / gapTolerance)), qint64(std::floor(ends[i].point.y() / gapTolerance)))].push_back(i);
        }

        // Both pieces continue in the direction of the gap (20 degrees)
        const PDFReal minimalCosine = std::cos(qDegreesToRadians(20.0));

        struct Candidate
        {
            PDFReal score = 0.0;
            int end1 = -1;
            int end2 = -1;
        };

        std::vector<Candidate> candidates;
        for (int i = 0; i < int(ends.size()); ++i)
        {
            const End& end = ends[i];
            const qint64 cellX = qint64(std::floor(end.point.x() / gapTolerance));
            const qint64 cellY = qint64(std::floor(end.point.y() / gapTolerance));
            for (qint64 dx = -1; dx <= 1; ++dx)
            {
                for (qint64 dy = -1; dy <= 1; ++dy)
                {
                    auto it = endGrid.constFind(Helper::getCellKey(cellX + dx, cellY + dy));
                    if (it == endGrid.cend())
                    {
                        continue;
                    }

                    for (int j : *it)
                    {
                        if (j <= i || ends[j].chain == end.chain)
                        {
                            continue;
                        }

                        const End& other = ends[j];
                        const QPointF gap = other.point - end.point;
                        const PDFReal gapLength = std::hypot(gap.x(), gap.y());
                        if (gapLength > gapTolerance || gapLength <= 0.0)
                        {
                            continue;
                        }

                        const QPointF gapDirection = gap / gapLength;
                        const PDFReal cosine1 = Helper::dot(end.direction, gapDirection);
                        const PDFReal cosine2 = -Helper::dot(other.direction, gapDirection);
                        const PDFReal cosine3 = -Helper::dot(end.direction, other.direction);
                        if (cosine1 < minimalCosine || cosine2 < minimalCosine || cosine3 < minimalCosine)
                        {
                            continue;
                        }

                        candidates.push_back({ gapLength / gapTolerance + (3.0 - cosine1 - cosine2 - cosine3), i, j });
                    }
                }
            }
        }

        std::sort(candidates.begin(), candidates.end(), [](const Candidate& l, const Candidate& r) { return l.score < r.score; });
        std::vector<bool> usedEnds(ends.size(), false);
        for (const Candidate& candidate : candidates)
        {
            if (usedEnds[candidate.end1] || usedEnds[candidate.end2])
            {
                continue;
            }

            usedEnds[candidate.end1] = true;
            usedEnds[candidate.end2] = true;
            const End& end1 = ends[candidate.end1];
            const End& end2 = ends[candidate.end2];
            bridges[end1.chain][end1.atStart ? 0 : 1] = candidate.end2;
            bridges[end2.chain][end2.atStart ? 0 : 1] = candidate.end1;
        }
    }

    // 5) Runs: chains joined by the bridges
    std::vector<bool> usedChains(chains.size(), false);
    auto assemble = [&](int startChain, bool startAtStart, std::vector<std::pair<int, bool>>& parts)
    {
        PDFAutoTakeoffPiece piece;
        int chain = startChain;
        bool enterAtStart = startAtStart;
        QPointF lastPoint;
        bool hasLastPoint = false;

        while (chain >= 0 && !usedChains[chain])
        {
            usedChains[chain] = true;
            parts.emplace_back(chain, !enterAtStart);
            std::vector<QPointF> points = getChainPoints(chains[chain]);
            if (!enterAtStart)
            {
                std::reverse(points.begin(), points.end());
            }

            if (hasLastPoint && !points.empty())
            {
                ++piece.gapCount;
                piece.gapLength += std::hypot(points.front().x() - lastPoint.x(), points.front().y() - lastPoint.y());
            }

            piece.points.insert(piece.points.end(), points.begin(), points.end());
            if (!points.empty())
            {
                lastPoint = points.back();
                hasLastPoint = true;
            }

            // Leave the chain at its other end
            const int bridge = bridges[chain][enterAtStart ? 1 : 0];
            if (bridge < 0)
            {
                break;
            }

            chain = ends[bridge].chain;
            enterAtStart = ends[bridge].atStart;
            if (chain == startChain)
            {
                // Dashed line going around
                ++piece.gapCount;
                piece.gapLength += std::hypot(piece.points.front().x() - lastPoint.x(), piece.points.front().y() - lastPoint.y());
                piece.isClosed = true;
                break;
            }
        }

        piece.value = getPolylineLength(piece.points, piece.isClosed);
        return piece;
    };

    // Only the gaps of a dashed line are a part of its length. An opening of
    // a continuous line (a driveway in a curb) is not: its parts are runs of their own.
    auto addRun = [&](int startChain, bool startAtStart)
    {
        std::vector<std::pair<int, bool>> parts;
        PDFAutoTakeoffPiece piece = assemble(startChain, startAtStart, parts);
        if (piece.gapCount == 0 || isDashedRun(piece))
        {
            pieces.push_back(std::move(piece));
            return;
        }

        for (const auto& [chain, isReversed] : parts)
        {
            PDFAutoTakeoffPiece part;
            part.points = getChainPoints(chains[chain]);
            if (isReversed)
            {
                std::reverse(part.points.begin(), part.points.end());
            }
            part.value = getPolylineLength(part.points);
            pieces.push_back(std::move(part));
        }
    };

    for (int i = 0; i < int(chains.size()); ++i)
    {
        if (usedChains[i])
        {
            continue;
        }

        if (chains[i].isClosed)
        {
            usedChains[i] = true;
            PDFAutoTakeoffPiece piece;
            piece.points = getChainPoints(chains[i]);
            piece.isClosed = true;
            piece.value = getPolylineLength(piece.points, true);
            pieces.push_back(std::move(piece));
            continue;
        }

        // Start at an end without a bridge
        if (bridges[i][0] < 0)
        {
            addRun(i, true);
        }
        else if (bridges[i][1] < 0)
        {
            addRun(i, false);
        }
    }

    for (int i = 0; i < int(chains.size()); ++i)
    {
        if (!usedChains[i])
        {
            // Bridged chains going around
            addRun(i, true);
        }
    }

    return pieces;
}

bool PDFAutoTakeoff::isDashedRun(const PDFAutoTakeoffPiece& piece)
{
    if (piece.gapCount <= 0 || piece.gapLength < 0.1 * piece.value)
    {
        return false;
    }

    return piece.gapCount >= 2 || piece.value - piece.gapLength <= 8.0 * piece.gapLength;
}

bool PDFAutoTakeoff::isAlong(const std::vector<QPointF>& points,
                             bool isClosed,
                             const std::vector<QPointF>& otherPoints,
                             bool isOtherClosed,
                             PDFReal distance)
{
    using Helper = PDFAutoTakeoffHelper;

    if (points.size() < 2 || otherPoints.size() < 2)
    {
        return false;
    }

    const PDFReal length = getPolylineLength(points, isClosed);
    if (length <= 0.0)
    {
        return false;
    }

    auto isNear = [&](const QPointF& point)
    {
        const size_t count = isOtherClosed ? otherPoints.size() : otherPoints.size() - 1;
        for (size_t i = 0; i < count; ++i)
        {
            if (Helper::getSegmentDistance(point, otherPoints[i], otherPoints[(i + 1) % otherPoints.size()]) <= distance)
            {
                return true;
            }
        }
        return false;
    };

    // Samples along the polyline, at most 2 units of the page apart for short
    // lines and 64 samples for long ones
    const PDFReal step = qMax(length / 64.0, qMin(2.0, length / 8.0));
    int sampleCount = 0;
    int nearCount = 0;
    const size_t count = isClosed ? points.size() : points.size() - 1;
    for (size_t i = 0; i < count; ++i)
    {
        const QPointF a = points[i];
        const QPointF b = points[(i + 1) % points.size()];
        const PDFReal segmentLength = std::hypot(b.x() - a.x(), b.y() - a.y());
        const int steps = qMax(1, int(std::ceil(segmentLength / step)));
        for (int j = (i == 0 ? 0 : 1); j <= steps; ++j)
        {
            ++sampleCount;
            if (isNear(a + (b - a) * (PDFReal(j) / PDFReal(steps))))
            {
                ++nearCount;
            }
        }
    }

    return sampleCount > 0 && nearCount >= 0.9 * sampleCount;
}

int PDFAutoTakeoff::markSecondLines(std::vector<PDFAutoTakeoffPiece>& pieces, PDFReal distance)
{
    // The longest runs first, a run is the second line of a longer one
    std::vector<size_t> order(pieces.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t l, size_t r) { return pieces[l].value > pieces[r].value; });

    std::vector<QRectF> rects;
    rects.reserve(pieces.size());
    for (const PDFAutoTakeoffPiece& piece : pieces)
    {
        rects.push_back(piece.getBoundingRect());
    }

    int count = 0;
    for (size_t i = 1; i < order.size(); ++i)
    {
        PDFAutoTakeoffPiece& piece = pieces[order[i]];
        piece.isSecondLine = false;
        for (size_t j = 0; j < i; ++j)
        {
            const PDFAutoTakeoffPiece& longer = pieces[order[j]];
            if (longer.isSecondLine || !PDFAutoTakeoffHelper::isInside(rects[order[i]], rects[order[j]], distance))
            {
                continue;
            }

            if (isAlong(piece.points, piece.isClosed, longer.points, longer.isClosed, distance))
            {
                piece.isSecondLine = true;
                ++count;
                break;
            }
        }
    }

    return count;
}

int PDFAutoTakeoff::markMeasuredPieces(PDFAutoTakeoffProposals& proposals, const PDFDocument* document, PDFReal tolerance)
{
    using Helper = PDFAutoTakeoffHelper;

    int count = 0;
    if (!document)
    {
        return count;
    }

    std::map<PDFInteger, std::vector<Helper::MarkupGeometry>> markups;
    for (PDFAutoTakeoffProposal& proposal : proposals)
    {
        auto it = markups.find(proposal.pageIndex);
        if (it == markups.end())
        {
            it = markups.emplace(proposal.pageIndex, Helper::getMarkupGeometry(document, proposal.pageIndex)).first;
        }

        const bool isArea = proposal.kind == PDFAutoTakeoffKind::Area;
        for (PDFAutoTakeoffPiece& piece : proposal.pieces)
        {
            piece.isMeasured = false;
            const QRectF rect = piece.getBoundingRect();
            for (const Helper::MarkupGeometry& markup : it->second)
            {
                // An area is measured by a polygon of its size, a run by a line or a polyline along it
                if (isArea != markup.isClosed || !Helper::isInside(rect, markup.rect, tolerance) || (isArea && !Helper::isInside(markup.rect, rect, 2.0 * tolerance)))
                {
                    continue;
                }

                if (isAlong(piece.points, isArea || piece.isClosed, markup.points, markup.isClosed, tolerance))
                {
                    piece.isMeasured = true;
                    ++count;
                    break;
                }
            }
        }
    }

    return count;
}

std::vector<PDFAutoTakeoffPiece> PDFAutoTakeoff::uniteFills(const std::vector<std::vector<QPolygonF>>& fills,
                                                            const std::vector<Qt::FillRule>& fillRules,
                                                            PDFReal minimalArea)
{
    using Helper = PDFAutoTakeoffHelper;

    Clipper2Lib::PathsD paths;
    for (size_t i = 0; i < fills.size(); ++i)
    {
        Clipper2Lib::PathsD fillPaths;
        for (const QPolygonF& polygon : fills[i])
        {
            Clipper2Lib::PathD path = Helper::toClosedPath(polygon);
            if (path.size() >= 3)
            {
                fillPaths.push_back(std::move(path));
            }
        }

        if (fillPaths.size() == 1)
        {
            // A single polygon of any orientation is filled the same way
            Helper::normalizeOrientation(fillPaths.front());
            paths.push_back(std::move(fillPaths.front()));
        }
        else if (!fillPaths.empty())
        {
            const Clipper2Lib::FillRule fillRule = (i < fillRules.size() && fillRules[i] == Qt::OddEvenFill) ? Clipper2Lib::FillRule::EvenOdd : Clipper2Lib::FillRule::NonZero;
            const Clipper2Lib::PathsD united = Clipper2Lib::Union(fillPaths, fillRule, Helper::CLIPPER_PRECISION);
            paths.insert(paths.end(), united.begin(), united.end());
        }
    }

    if (paths.empty())
    {
        return { };
    }

    // Tiny cracks between the triangles of a solid hatch are closed
    constexpr PDFReal crack = 0.25;
    Clipper2Lib::PathsD united = Clipper2Lib::Union(paths, Clipper2Lib::FillRule::NonZero, Helper::CLIPPER_PRECISION);
    united = Clipper2Lib::InflatePaths(united, crack, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, 2.0, Helper::CLIPPER_PRECISION);
    united = Clipper2Lib::InflatePaths(united, -crack, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, 2.0, Helper::CLIPPER_PRECISION);
    return Helper::createPieces(united, minimalArea);
}

std::vector<PDFAutoTakeoffPiece> PDFAutoTakeoff::closeHatch(const std::vector<std::vector<QPointF>>& elements,
                                                            const std::vector<QPolygonF>& polygons,
                                                            PDFReal distance,
                                                            PDFReal minimalArea)
{
    using Helper = PDFAutoTakeoffHelper;

    if (distance <= 0.0)
    {
        return { };
    }

    const PDFReal arcTolerance = qMax(0.05, distance * 0.05);
    Clipper2Lib::PathsD grown;

    Clipper2Lib::PathsD openPaths;
    for (const std::vector<QPointF>& element : elements)
    {
        if (element.empty())
        {
            continue;
        }

        Clipper2Lib::PathD path = Helper::toPath(element);
        if (path.size() == 1)
        {
            // A dot
            path.emplace_back(path.front().x + 0.01, path.front().y);
        }
        openPaths.push_back(std::move(path));
    }

    if (!openPaths.empty())
    {
        grown = Clipper2Lib::InflatePaths(openPaths, distance, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Round, 2.0, Helper::CLIPPER_PRECISION, arcTolerance);
    }

    Clipper2Lib::PathsD closedPaths;
    for (const QPolygonF& polygon : polygons)
    {
        Clipper2Lib::PathD path = Helper::toClosedPath(polygon);
        if (path.size() >= 3)
        {
            Helper::normalizeOrientation(path);
            closedPaths.push_back(std::move(path));
        }
    }

    if (!closedPaths.empty())
    {
        Clipper2Lib::PathsD grownPolygons = Clipper2Lib::InflatePaths(closedPaths, distance, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2.0, Helper::CLIPPER_PRECISION, arcTolerance);
        grown.insert(grown.end(), grownPolygons.begin(), grownPolygons.end());
        grown = Clipper2Lib::Union(grown, Clipper2Lib::FillRule::NonZero, Helper::CLIPPER_PRECISION);
    }

    if (grown.empty())
    {
        return { };
    }

    // Small holes between the grown elements (the middle between four dots of a grid)
    // are filled, otherwise they would grow back and eat the area
    const Clipper2Lib::PathsD filled = Helper::removeSmallHoles(grown, std::pow(2.5 * distance, 2.0));
    const Clipper2Lib::PathsD closed = Clipper2Lib::InflatePaths(filled, -distance, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2.0, Helper::CLIPPER_PRECISION, arcTolerance);
    std::vector<PDFAutoTakeoffPiece> pieces = Helper::createPieces(closed, minimalArea);

    // A hatch area has elements inside of it. Corners between long lines, which
    // were filled by the closing, have none - such pieces are left out.
    // (a filled shape is enough, it is a part of the area)
    std::vector<std::pair<QPointF, int>> centers;
    centers.reserve(elements.size() + polygons.size());
    for (const std::vector<QPointF>& element : elements)
    {
        if (!element.empty())
        {
            centers.emplace_back(element.size() == 1 ? element.front() : (element[element.size() / 2 - (element.size() % 2 == 0 ? 1 : 0)] + element[element.size() / 2]) * 0.5, 1);
        }
    }
    for (const QPolygonF& polygon : polygons)
    {
        centers.emplace_back(polygon.boundingRect().center(), 3);
    }

    std::erase_if(pieces, [&centers](const PDFAutoTakeoffPiece& piece)
    {
        const QRectF bounds = piece.getBoundingRect();
        const QPolygonF outline(piece.points.cbegin(), piece.points.cend());
        int count = 0;
        for (const auto& [center, weight] : centers)
        {
            if (bounds.contains(center) && outline.containsPoint(center, Qt::OddEvenFill) && (count += weight) >= 3)
            {
                return false;
            }
        }
        return true;
    });

    return pieces;
}

PDFReal PDFAutoTakeoff::estimateHatchSpacing(const std::vector<std::vector<QPointF>>& elements)
{
    using Helper = PDFAutoTakeoffHelper;

    if (elements.size() < 2)
    {
        return 0.0;
    }

    // Typical length of an element - long lines are sampled at this step
    std::vector<PDFReal> lengths;
    lengths.reserve(elements.size());
    for (const auto& element : elements)
    {
        lengths.push_back(getPolylineLength(element));
    }
    std::vector<PDFReal> sortedLengths = lengths;
    std::sort(sortedLengths.begin(), sortedLengths.end());
    const PDFReal step = qBound(1.0, sortedLengths[sortedLengths.size() / 2], 12.0);

    struct Sample
    {
        QPointF point;
        int element = -1;
    };

    // At most about 40000 samples (every n-th element of large hatches)
    constexpr size_t maximalSamples = 40000;
    const PDFReal totalLength = std::accumulate(lengths.cbegin(), lengths.cend(), 0.0);
    const size_t expectedSamples = size_t(totalLength / step) + elements.size();
    const size_t stride = qMax<size_t>(1, expectedSamples / maximalSamples + 1);

    std::vector<Sample> samples;
    for (size_t i = 0; i < elements.size(); i += stride)
    {
        const std::vector<QPointF>& element = elements[i];
        if (element.empty())
        {
            continue;
        }

        samples.push_back({ element.front(), int(i) });
        PDFReal carry = 0.0;
        for (size_t j = 1; j < element.size(); ++j)
        {
            const QPointF a = element[j - 1];
            const QPointF b = element[j];
            const PDFReal length = std::hypot(b.x() - a.x(), b.y() - a.y());
            PDFReal position = step - carry;
            while (position < length)
            {
                samples.push_back({ a + (b - a) * (position / length), int(i) });
                position += step;
            }
            carry = length - (position - step);
        }

        if (element.size() > 1)
        {
            samples.push_back({ element.back(), int(i) });
        }
    }

    if (samples.size() < 2)
    {
        return 0.0;
    }

    // Grid of a cell size of a few typical distances
    QRectF bounds(samples.front().point, QSizeF(0.0, 0.0));
    for (const Sample& sample : samples)
    {
        bounds |= QRectF(sample.point, QSizeF(0.001, 0.001));
    }

    const PDFReal cellSize = qMax(1.0, std::sqrt(bounds.width() * bounds.height() / samples.size()) * 2.0);
    QHash<qint64, std::vector<int>> grid;
    for (int i = 0; i < int(samples.size()); ++i)
    {
        grid[Helper::getCellKey(qint64(std::floor(samples[i].point.x() / cellSize)), qint64(std::floor(samples[i].point.y() / cellSize)))].push_back(i);
    }

    std::vector<PDFReal> distances;
    for (int i = 0; i < int(samples.size()); ++i)
    {
        const Sample& sample = samples[i];
        const qint64 cellX = qint64(std::floor(sample.point.x() / cellSize));
        const qint64 cellY = qint64(std::floor(sample.point.y() / cellSize));

        PDFReal best = std::numeric_limits<PDFReal>::infinity();
        for (qint64 ring = 1; ring <= 3 && !std::isfinite(best); ++ring)
        {
            for (qint64 dx = -ring; dx <= ring; ++dx)
            {
                for (qint64 dy = -ring; dy <= ring; ++dy)
                {
                    auto it = grid.constFind(Helper::getCellKey(cellX + dx, cellY + dy));
                    if (it == grid.cend())
                    {
                        continue;
                    }

                    for (int j : *it)
                    {
                        if (samples[j].element != sample.element)
                        {
                            best = qMin(best, std::hypot(samples[j].point.x() - sample.point.x(), samples[j].point.y() - sample.point.y()));
                        }
                    }
                }
            }
        }

        if (std::isfinite(best))
        {
            distances.push_back(best);
        }
    }

    if (distances.empty())
    {
        return 0.0;
    }

    std::sort(distances.begin(), distances.end());
    return distances[distances.size() * 3 / 4];
}

bool PDFAutoTakeoff::isHatchLike(const std::vector<std::vector<QPointF>>& elements, int minimalElements)
{
    if (int(elements.size()) < qMax(minimalElements, 3))
    {
        return false;
    }

    std::vector<PDFReal> lengths;
    lengths.reserve(elements.size());
    for (const auto& element : elements)
    {
        lengths.push_back(getPolylineLength(element));
    }

    std::vector<PDFReal> sortedLengths = lengths;
    std::sort(sortedLengths.begin(), sortedLengths.end());
    const PDFReal median = sortedLengths[sortedLengths.size() / 2];

    // Dots and dashes of the same size
    if (median <= 24.0)
    {
        const size_t similar = std::count_if(lengths.cbegin(), lengths.cend(), [median](PDFReal length) { return std::abs(length - median) <= 0.25 * median + 0.1; });
        if (similar >= 0.6 * lengths.size())
        {
            // Elements of a hatch stand alone, strokes of a text drawn by lines meet each other
            const PDFReal tolerance = qMax(0.3, 0.15 * median);
            QHash<qint64, std::vector<std::pair<int, QPointF>>> grid;
            auto getCell = [tolerance](const QPointF& point) { return std::make_pair(qint64(std::floor(point.x() / tolerance)), qint64(std::floor(point.y() / tolerance))); };
            for (int i = 0; i < int(elements.size()); ++i)
            {
                for (const QPointF& point : { elements[i].front(), elements[i].back() })
                {
                    const auto [x, y] = getCell(point);
                    grid[PDFAutoTakeoffHelper::getCellKey(x, y)].emplace_back(i, point);
                }
            }

            size_t isolated = 0;
            for (int i = 0; i < int(elements.size()); ++i)
            {
                bool isTouching = false;
                for (const QPointF& point : { elements[i].front(), elements[i].back() })
                {
                    const auto [x, y] = getCell(point);
                    for (qint64 dx = -1; dx <= 1 && !isTouching; ++dx)
                    {
                        for (qint64 dy = -1; dy <= 1 && !isTouching; ++dy)
                        {
                            auto it = grid.constFind(PDFAutoTakeoffHelper::getCellKey(x + dx, y + dy));
                            if (it == grid.cend())
                            {
                                continue;
                            }

                            for (const auto& [element, otherPoint] : *it)
                            {
                                if (element != i && std::hypot(otherPoint.x() - point.x(), otherPoint.y() - point.y()) <= tolerance)
                                {
                                    isTouching = true;
                                    break;
                                }
                            }
                        }
                    }
                }

                if (!isTouching)
                {
                    ++isolated;
                }
            }

            if (isolated >= 0.7 * elements.size())
            {
                return true;
            }
        }
    }

    // Lines of one or two directions (a hatch of parallel or crossing lines)
    std::array<int, 36> directions = { };
    int straightCount = 0;
    for (const auto& element : elements)
    {
        if (element.size() < 2)
        {
            continue;
        }

        const QPointF vector = element.back() - element.front();
        const PDFReal chord = std::hypot(vector.x(), vector.y());
        if (chord < 0.5 || chord < 0.98 * getPolylineLength(element))
        {
            // Dots and bent lines are not lines of a hatch
            continue;
        }

        PDFReal angle = qRadiansToDegrees(std::atan2(vector.y(), vector.x()));
        if (angle < 0.0)
        {
            angle += 180.0;
        }
        ++directions[size_t(std::lround(angle / 5.0)) % directions.size()];
        ++straightCount;
    }

    // Two strongest directions, at least one of them oblique - lines of tables,
    // frames and buildings are horizontal and vertical
    std::array<size_t, 36> order = { };
    std::iota(order.begin(), order.end(), size_t(0));
    std::sort(order.begin(), order.end(), [&directions](size_t l, size_t r) { return directions[l] > directions[r]; });
    auto isAxis = [](size_t bin) { return bin == 0 || bin == 18; };
    const bool isOblique = !isAxis(order[0]) || (directions[order[1]] > 0.25 * directions[order[0]] && !isAxis(order[1]));
    return straightCount >= minimalElements && isOblique && directions[order[0]] + directions[order[1]] >= 0.85 * elements.size();
}

bool PDFAutoTakeoff::isSuggestedLayer(const QString& layer, PDFAutoTakeoffKind kind)
{
    if (layer.isEmpty())
    {
        return false;
    }

    static const QRegularExpression runExpression(QStringLiteral("CONDUIT|TRENCH|ELEC|POWER|CABLE|WIRE|CIRCUIT|CURB|DUCT|FEEDER|BORE|(^|[-_ ])UG([-_ ]|$)|UNDERGROUND"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression areaExpression(QStringLiteral("PAV|ASPH|CONC|SIDEWALK|WALK|DRIVE|PARKING|RESTOR|SOD|SEED|LAWN|TURF|GRAVEL|STONE"), QRegularExpression::CaseInsensitiveOption);
    return (kind == PDFAutoTakeoffKind::Run ? runExpression : areaExpression).match(layer).hasMatch();
}

bool PDFAutoTakeoff::isHatchLayer(const QString& layer)
{
    static const QRegularExpression expression(QStringLiteral("(^|[-_ ])(HATCH|HTCH|PATT|PAT)([-_ ]|$)"), QRegularExpression::CaseInsensitiveOption);
    return expression.match(layer).hasMatch();
}

QString PDFAutoTakeoff::getColorName(const QColor& color)
{
    const QColor hsl = color.toHsl();
    const PDFReal lightness = hsl.lightnessF();
    const PDFReal saturation = hsl.hslSaturationF();

    if (saturation < 0.2 || hsl.hslHue() < 0)
    {
        if (lightness < 0.15)
        {
            return PDFTranslationContext::tr("black");
        }
        if (lightness < 0.45)
        {
            return PDFTranslationContext::tr("dark gray");
        }
        if (lightness < 0.8)
        {
            return PDFTranslationContext::tr("gray");
        }
        return PDFTranslationContext::tr("light gray");
    }

    const int hue = hsl.hslHue();
    QString name;
    if (hue < 15 || hue >= 345)
    {
        name = PDFTranslationContext::tr("red");
    }
    else if (hue < 40)
    {
        name = lightness < 0.4 ? PDFTranslationContext::tr("brown") : PDFTranslationContext::tr("orange");
    }
    else if (hue < 70)
    {
        name = PDFTranslationContext::tr("yellow");
    }
    else if (hue < 160)
    {
        name = PDFTranslationContext::tr("green");
    }
    else if (hue < 200)
    {
        name = PDFTranslationContext::tr("cyan");
    }
    else if (hue < 260)
    {
        name = PDFTranslationContext::tr("blue");
    }
    else if (hue < 290)
    {
        name = PDFTranslationContext::tr("purple");
    }
    else
    {
        name = PDFTranslationContext::tr("magenta");
    }

    if (lightness < 0.3)
    {
        return PDFTranslationContext::tr("dark %1").arg(name);
    }
    if (lightness > 0.75)
    {
        return PDFTranslationContext::tr("light %1").arg(name);
    }
    return name;
}

PDFReal PDFAutoTakeoff::getPolylineLength(const std::vector<QPointF>& points, bool isClosed)
{
    PDFReal length = 0.0;
    for (size_t i = 1; i < points.size(); ++i)
    {
        length += std::hypot(points[i].x() - points[i - 1].x(), points[i].y() - points[i - 1].y());
    }

    if (isClosed && points.size() > 2)
    {
        length += std::hypot(points.front().x() - points.back().x(), points.front().y() - points.back().y());
    }
    return length;
}

PDFReal PDFAutoTakeoff::getPolygonArea(const std::vector<QPointF>& points)
{
    PDFReal area = 0.0;
    for (size_t i = 0; i < points.size(); ++i)
    {
        const QPointF& a = points[i];
        const QPointF& b = points[(i + 1) % points.size()];
        area += a.x() * b.y() - b.x() * a.y();
    }
    return std::abs(area) * 0.5;
}

std::vector<QPointF> PDFAutoTakeoff::simplify(const std::vector<QPointF>& points, PDFReal tolerance)
{
    if (points.size() <= 2 || tolerance <= 0.0)
    {
        return points;
    }

    const Clipper2Lib::PathD simplified = Clipper2Lib::RamerDouglasPeucker(PDFAutoTakeoffHelper::toPath(points), tolerance);
    return PDFAutoTakeoffHelper::toPoints(simplified);
}

}   // namespace pdf
