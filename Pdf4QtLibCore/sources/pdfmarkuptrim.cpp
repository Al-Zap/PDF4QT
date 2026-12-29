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

#include "pdfmarkuptrim.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdfmarkupcaption.h"
#include "pdfmarkuplayout.h"
#include "pdfsheetstitch.h"
#include "pdftakeoffruns.h"

#include <QLineF>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "pdfdbgheap.h"

namespace pdf
{

/// File-local helpers of PDFMarkupTrim
class PDFMarkupTrimHelper
{
public:
    PDFMarkupTrimHelper() = delete;

    /// Points closer than this are the same point (page units)
    static constexpr PDFReal POINT_EPSILON = 1e-6;

    /// Cuts closer than this are the same cut (page units)
    static constexpr PDFReal CUT_EPSILON = 0.01;

    /// Sine of the angle of the lines, which are taken as parallel
    static constexpr PDFReal PARALLEL_EPSILON = 1e-6;

    /// Count of the segments of a circle, which becomes a polyline
    static constexpr int CIRCLE_SEGMENTS = 180;

    static constexpr const char* FIXTURE_TYPE_KEY = "PDF4QT_FixtureType";

    static PDFReal cross(const QPointF& a, const QPointF& b)
    {
        return a.x() * b.y() - a.y() * b.x();
    }

    static PDFReal length(const QPointF& vector)
    {
        return std::hypot(vector.x(), vector.y());
    }

    static PDFMarkupTrim::Path createPath(const std::vector<QPointF>& points, bool isClosed)
    {
        PDFMarkupTrim::Path path;
        path.isClosed = isClosed;
        path.points.reserve(points.size());
        for (const QPointF& point : points)
        {
            if (path.points.empty() || length(point - path.points.back()) > POINT_EPSILON)
            {
                path.points.push_back(point);
            }
        }

        // An open line returning to its start is a closed one, its start is not an end to trim to
        if (!isClosed && path.points.size() >= 4 && length(path.points.front() - path.points.back()) <= PDFMarkupTrim::TOUCH_TOLERANCE)
        {
            path.isClosed = true;
        }

        while (path.isClosed && path.points.size() > 1 && length(path.points.front() - path.points.back()) <= PDFMarkupTrim::TOUCH_TOLERANCE)
        {
            path.points.pop_back();
        }

        return path;
    }

    static void addPath(PDFMarkupTrim::Paths& paths, PDFMarkupTrim::Path path)
    {
        if (path.isValid())
        {
            paths.push_back(std::move(path));
        }
    }

    /// Adds the subpaths of the painter path, curves are divided to short segments
    static void addPainterPath(PDFMarkupTrim::Paths& paths, const QPainterPath& painterPath, bool isClosed)
    {
        // The curves are divided with the precision of a quarter of an unit
        constexpr PDFReal SCALE = 32.0;
        for (const QPolygonF& polygon : painterPath.toSubpathPolygons(QTransform::fromScale(SCALE, SCALE)))
        {
            std::vector<QPointF> points;
            points.reserve(polygon.size());
            for (const QPointF& point : polygon)
            {
                points.push_back(point / SCALE);
            }
            addPath(paths, createPath(points, isClosed));
        }
    }

    static bool hasCurves(const QPainterPath& path)
    {
        for (int i = 0; i < path.elementCount(); ++i)
        {
            if (path.elementAt(i).isCurveTo())
            {
                return true;
            }
        }
        return false;
    }

    /// Returns true, if the closed shape has data, which an open polyline can't have (takeoff item
    /// of an area, cutouts, earthwork)
    static bool hasAreaData(const PDFDictionary* dictionary)
    {
        for (size_t i = 0; i < dictionary->getCount(); ++i)
        {
            const QByteArray key = dictionary->getKey(i).getString();
            if (key.startsWith("PDF4QT_") &&
                key != PDFMarkupCaption::CAPTION_KEY &&
                key != PDFMarkupCaption::FIELDS_KEY &&
                key != PDFMarkupColumnSet::VALUES_KEY &&
                key != PDFSheetStitch::STITCH_ORIGIN_KEY)
            {
                return true;
            }
        }
        return dictionary->hasKey("Measure");
    }

    /// Returns the start positions of the points of the path, the last one is the length of the path
    static std::vector<PDFReal> getPositions(const PDFMarkupTrim::Path& path)
    {
        std::vector<PDFReal> positions = { 0.0 };
        const size_t segmentCount = getSegmentCount(path);
        positions.reserve(segmentCount + 1);
        for (size_t i = 0; i < segmentCount; ++i)
        {
            positions.push_back(positions.back() + getSegment(path, i).length());
        }
        return positions;
    }

    static size_t getSegmentCount(const PDFMarkupTrim::Path& path)
    {
        return path.points.size() < 2 ? 0 : (path.isClosed ? path.points.size() : path.points.size() - 1);
    }

    static QLineF getSegment(const PDFMarkupTrim::Path& path, size_t index)
    {
        return QLineF(path.points[index], path.points[(index + 1) % path.points.size()]);
    }

    /// Calculates the intersection of two segments
    /// \param[out] position Distance of the intersection from the start of the first segment
    static bool intersect(const QLineF& first, const QLineF& second, PDFReal tolerance, PDFReal* position)
    {
        // Most of the segments are far from each other
        if (std::max(first.x1(), first.x2()) < std::min(second.x1(), second.x2()) - tolerance ||
            std::min(first.x1(), first.x2()) > std::max(second.x1(), second.x2()) + tolerance ||
            std::max(first.y1(), first.y2()) < std::min(second.y1(), second.y2()) - tolerance ||
            std::min(first.y1(), first.y2()) > std::max(second.y1(), second.y2()) + tolerance)
        {
            return false;
        }

        const QPointF u = first.p2() - first.p1();
        const QPointF v = second.p2() - second.p1();
        const PDFReal lengthU = length(u);
        const PDFReal lengthV = length(v);
        const PDFReal denominator = cross(u, v);
        if (lengthU <= POINT_EPSILON || lengthV <= POINT_EPSILON || std::abs(denominator) <= PARALLEL_EPSILON * lengthU * lengthV)
        {
            return false;
        }

        const QPointF w = second.p1() - first.p1();
        const PDFReal distanceU = cross(w, v) / denominator * lengthU;
        const PDFReal distanceV = cross(w, u) / denominator * lengthV;
        if (distanceU < -tolerance || distanceU > lengthU + tolerance || distanceV < -tolerance || distanceV > lengthV + tolerance)
        {
            return false;
        }

        *position = std::clamp(distanceU, 0.0, lengthU);
        return true;
    }

    static void addCrossings(std::vector<PDFReal>& result, const PDFMarkupTrim::Path& path, const std::vector<PDFReal>& positions, const PDFMarkupTrim::Path& edge, PDFReal tolerance)
    {
        const size_t pathSegmentCount = getSegmentCount(path);
        const size_t edgeSegmentCount = getSegmentCount(edge);
        for (size_t j = 0; j < edgeSegmentCount; ++j)
        {
            const QLineF edgeSegment = getSegment(edge, j);
            for (size_t i = 0; i < pathSegmentCount; ++i)
            {
                PDFReal position = 0.0;
                if (intersect(getSegment(path, i), edgeSegment, tolerance, &position))
                {
                    result.push_back(positions[i] + position);
                }
            }
        }
    }

    static void sortCuts(std::vector<PDFReal>& cuts, PDFReal pathLength, bool isClosed)
    {
        if (isClosed)
        {
            for (PDFReal& cut : cuts)
            {
                cut = cut >= pathLength - CUT_EPSILON ? 0.0 : cut;
            }
        }

        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end(), [](PDFReal first, PDFReal second) { return second - first < CUT_EPSILON; }), cuts.end());
    }

    static PDFObject createName(const char* name)
    {
        PDFObjectFactory factory;
        factory << WrapName(name);
        return factory.takeObject();
    }

    static PDFObject createNumberArray(const std::vector<PDFReal>& numbers)
    {
        PDFObjectFactory factory;
        factory << numbers;
        return factory.takeObject();
    }

    /// Removes the arrows of the ends, which were cut off
    static void removeLineEndings(PDFDocumentBuilder* builder, PDFObjectReference annotation, bool isStart, bool isEnd)
    {
        if (!isStart && !isEnd)
        {
            return;
        }

        const PDFObjectStorage* storage = builder->getStorage();
        const PDFObject object = storage->getObjectByReference(annotation);
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(object);
        const PDFObject lineEndings = storage->getObject(dictionary->get("LE"));
        if (!lineEndings.isArray() || lineEndings.getArray()->getCount() != 2)
        {
            return;
        }

        PDFObjectFactory factory;
        factory.beginArray();
        factory << (isStart ? createName("None") : lineEndings.getArray()->getItem(0));
        factory << (isEnd ? createName("None") : lineEndings.getArray()->getItem(1));
        factory.endArray();

        PDFDictionaryBuilder modifiedDictionary(*dictionary);
        modifiedDictionary.setEntry(PDFInplaceOrMemoryString("LE"), factory.takeObject());
        builder->setObject(annotation, PDFObject::createDictionary(std::move(modifiedDictionary)));
    }

    /// Creates a copy of the markup without its comments, attached files and popup
    static PDFObjectReference copyMarkup(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFObjectReference page)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFObject object = storage->getObjectByReference(annotation);
        PDFDictionaryBuilder dictionary(*storage->getDictionaryFromObject(object));
        for (const char* key : { "P", "Popup", "IRT", "RT", "StructParent", "NM", "AP", "AS" })
        {
            dictionary.removeEntry(key);
        }

        PDFObjectFactory nameFactory;
        nameFactory << QUuid::createUuid().toString(QUuid::WithoutBraces);
        dictionary.setEntry(PDFInplaceOrMemoryString("NM"), nameFactory.takeObject());
        dictionary.setEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(page));

        const PDFObjectReference copy = builder->addObject(PDFObject::createDictionary(std::move(dictionary)));

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Annots");
        factory << std::vector<PDFObjectReference>{ copy };
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->appendTo(page, factory.takeObject());

        return copy;
    }

    /// Writes the points of a line or of a polyline into the markup. The measured
    /// value of a measurement is computed again.
    static bool setPoints(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFMarkupTrim::Kind kind, const std::vector<QPointF>& points)
    {
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFAnnotationPtr originalAnnotation = PDFAnnotation::parse(storage, annotation);
        if (!originalAnnotation || points.size() < 2)
        {
            return false;
        }

        if (kind == PDFMarkupTrim::Kind::Line)
        {
            // The dimension line can be drawn aside of the measured points
            const PDFLineAnnotation* lineAnnotation = dynamic_cast<const PDFLineAnnotation*>(originalAnnotation.get());
            const QPointF offset = lineAnnotation ? getDimensionLineOffset(lineAnnotation) : QPointF();
            return PDFAnnotationManipulator::setEditablePoints(builder, annotation, { points.front() - offset, points.back() - offset });
        }

        const PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(originalAnnotation.get());
        if (kind == PDFMarkupTrim::Kind::Polyline && polygonalAnnotation &&
            polygonalAnnotation->getIntent() == PDFPolygonalGeometryAnnotation::Intent::Dimension && !polygonalAnnotation->isLengthMeasurement())
        {
            // A part of three points of a measured length is still a length, not an angle
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem(PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY);
            factory << WrapName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH);
            factory.endDictionaryItem();
            factory.endDictionary();
            builder->mergeTo(annotation, factory.takeObject());
        }

        if (kind == PDFMarkupTrim::Kind::Polyline && PDFAnnotationManipulator::setEditablePoints(builder, annotation, points))
        {
            return true;
        }

        // An outline becomes a polyline, and a measured arc a polyline following the arc
        const PDFObject object = storage->getObjectByReference(annotation);
        PDFDictionaryBuilder dictionary(*storage->getDictionaryFromObject(object));
        for (const char* key : { "Path", "RD", "AP", "AS" })
        {
            dictionary.removeEntry(key);
        }
        if (kind == PDFMarkupTrim::Kind::Outline)
        {
            for (const char* key : { "BE", "IC", "IT", "LE" })
            {
                dictionary.removeEntry(key);
            }
            dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), createName("PolyLine"));
        }

        std::vector<PDFReal> numbers;
        numbers.reserve(points.size() * 2);
        for (const QPointF& point : points)
        {
            numbers.push_back(point.x());
            numbers.push_back(point.y());
        }
        dictionary.setEntry(PDFInplaceOrMemoryString("Vertices"), createNumberArray(numbers));

        // Regenerated appearance stream sets the exact rectangle
        const PDFReal margin = std::max(1.0, originalAnnotation->getBorder().getWidth()) * 5.0;
        const QRectF rectangle = QPolygonF(QList<QPointF>(points.cbegin(), points.cend())).boundingRect().adjusted(-margin, -margin, margin, margin);
        dictionary.setEntry(PDFInplaceOrMemoryString("Rect"), createNumberArray({ rectangle.left(), rectangle.top(), rectangle.right(), rectangle.bottom() }));

        builder->setObject(annotation, PDFObject::createDictionary(std::move(dictionary)));
        if (kind == PDFMarkupTrim::Kind::Polyline)
        {
            PDFAnnotationManipulator::updateMeasurement(builder, annotation, originalAnnotation.get());
        }
        builder->updateAnnotationAppearanceStreams(annotation);
        return true;
    }

    /// Returns the offset of the drawn dimension line from the measured points (leader lines)
    static QPointF getDimensionLineOffset(const PDFLineAnnotation* annotation)
    {
        const PDFReal leaderLength = annotation->getLeaderLineLength();
        const QPointF vector = annotation->getLine().p2() - annotation->getLine().p1();
        const PDFReal lineLength = length(vector);
        if (qFuzzyIsNull(leaderLength) || lineLength <= POINT_EPSILON)
        {
            return QPointF();
        }

        const PDFReal distance = leaderLength + (leaderLength >= 0.0 ? 1.0 : -1.0) * annotation->getLeaderLineOffset();
        return QPointF(-vector.y(), vector.x()) / lineLength * distance;
    }
};

PDFReal PDFMarkupTrim::Path::getLength() const
{
    return PDFMarkupTrimHelper::getPositions(*this).back();
}

PDFMarkupTrim::Markup PDFMarkupTrim::getMarkup(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    Markup markup;
    markup.annotation = annotation;

    if (!storage || !annotation.isValid())
    {
        return markup;
    }

    const PDFObject object = storage->getObjectByReference(annotation);
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(object);
    const PDFAnnotationPtr parsedAnnotation = dictionary ? PDFAnnotation::parse(storage, annotation) : PDFAnnotationPtr();
    if (!parsedAnnotation)
    {
        return markup;
    }

    if (dictionary->hasKey(PDFMarkupTrimHelper::FIXTURE_TYPE_KEY))
    {
        // Count markers are symbols, not lines: they are neither trimmed, nor do they trim
        markup.refusal = Refusal::Count;
        return markup;
    }

    auto setKind = [&markup](Kind kind)
    {
        markup.kind = kind;
        markup.refusal = Refusal::None;
    };

    switch (parsedAnnotation->getType())
    {
        case AnnotationType::Line:
        {
            const PDFLineAnnotation* lineAnnotation = dynamic_cast<const PDFLineAnnotation*>(parsedAnnotation.get());
            if (lineAnnotation && !lineAnnotation->getLine().isNull())
            {
                const QPointF offset = PDFMarkupTrimHelper::getDimensionLineOffset(lineAnnotation);
                PDFMarkupTrimHelper::addPath(markup.paths, PDFMarkupTrimHelper::createPath({ lineAnnotation->getLine().p1() + offset, lineAnnotation->getLine().p2() + offset }, false));
                setKind(Kind::Line);
                markup.isExtendable = true;
            }
            break;
        }

        case AnnotationType::Polyline:
        case AnnotationType::Polygon:
        {
            const PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(parsedAnnotation.get());
            if (!polygonalAnnotation)
            {
                break;
            }

            const bool isPolygon = parsedAnnotation->getType() == AnnotationType::Polygon;
            const QPainterPath& painterPath = polygonalAnnotation->getPath();
            if (painterPath.isEmpty())
            {
                PDFMarkupTrimHelper::addPath(markup.paths, PDFMarkupTrimHelper::createPath(polygonalAnnotation->getVertices(), isPolygon));
            }
            else
            {
                PDFMarkupTrimHelper::addPainterPath(markup.paths, painterPath, isPolygon);
            }

            if (polygonalAnnotation->isSpace())
            {
                markup.refusal = Refusal::Space;
            }
            else if (isPolygon && (polygonalAnnotation->getIntent() == PDFPolygonalGeometryAnnotation::Intent::Cloud || polygonalAnnotation->getBorderEffect().isCloudy()))
            {
                markup.refusal = Refusal::Cloud;
            }
            else if (isPolygon && PDFMarkupTrimHelper::hasAreaData(dictionary))
            {
                markup.refusal = Refusal::Area;
            }
            else if (PDFAnnotationManipulator::isAngularMeasurement(parsedAnnotation.get()))
            {
                markup.refusal = Refusal::Angle;
            }
            else if (markup.paths.size() == 1)
            {
                setKind(isPolygon ? Kind::Outline : Kind::Polyline);
                markup.isExtendable = !markup.paths.front().isClosed && !PDFMarkupTrimHelper::hasCurves(painterPath);
            }

            // Islands of an area are edges too
            for (const std::vector<QPointF>& cutout : polygonalAnnotation->getCutouts())
            {
                PDFMarkupTrimHelper::addPath(markup.paths, PDFMarkupTrimHelper::createPath(cutout, true));
            }
            break;
        }

        case AnnotationType::Square:
        case AnnotationType::Circle:
        {
            const PDFSimpleGeometryAnnotation* geometryAnnotation = dynamic_cast<const PDFSimpleGeometryAnnotation*>(parsedAnnotation.get());
            if (!geometryAnnotation)
            {
                break;
            }

            // The line is where the markup draws it
            PDFDocumentDataLoaderDecorator loader(storage);
            QRectF rectangle = parsedAnnotation->getRectangle();
            const std::vector<PDFReal> differences = loader.readNumberArrayFromDictionary(dictionary, "RD");
            if (differences.size() == 4)
            {
                rectangle.adjust(differences[0], differences[1], -differences[2], -differences[3]);
            }

            std::vector<QPointF> points;
            if (parsedAnnotation->getType() == AnnotationType::Square)
            {
                points = { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft() };
            }
            else
            {
                const PDFReal width = parsedAnnotation->getBorder().getWidth();
                if (rectangle.width() > 2.0 * width && rectangle.height() > 2.0 * width)
                {
                    rectangle.adjust(width, width, -width, -width);
                }

                const QPointF center = rectangle.center();
                points.reserve(PDFMarkupTrimHelper::CIRCLE_SEGMENTS);
                for (int i = 0; i < PDFMarkupTrimHelper::CIRCLE_SEGMENTS; ++i)
                {
                    const PDFReal angle = 2.0 * std::numbers::pi * PDFReal(i) / PDFReal(PDFMarkupTrimHelper::CIRCLE_SEGMENTS);
                    points.emplace_back(center.x() + rectangle.width() * 0.5 * std::cos(angle), center.y() + rectangle.height() * 0.5 * std::sin(angle));
                }
            }

            if (rectangle.isValid())
            {
                PDFMarkupTrimHelper::addPath(markup.paths, PDFMarkupTrimHelper::createPath(points, true));
            }

            if (geometryAnnotation->getBorderEffect().isCloudy())
            {
                markup.refusal = Refusal::Cloud;
            }
            else if (PDFMarkupTrimHelper::hasAreaData(dictionary))
            {
                markup.refusal = Refusal::Area;
            }
            else if (!markup.paths.empty())
            {
                setKind(Kind::Outline);
            }
            break;
        }

        case AnnotationType::Ink:
        {
            if (dictionary->hasKey(PDFMarkupLayout::LAYOUT_KEY))
            {
                markup.refusal = Refusal::Layout;
            }

            const PDFAnnotationManipulator::Parts parts = PDFAnnotationManipulator::getParts(storage, annotation);
            if (parts.isSupported)
            {
                // Each stroke has its path, also a dot, so the indices of the paths are the indices of the strokes
                for (const QPolygonF& stroke : parts.shapes)
                {
                    markup.paths.push_back(PDFMarkupTrimHelper::createPath(std::vector<QPointF>(stroke.cbegin(), stroke.cend()), false));
                }

                if (markup.refusal != Refusal::Layout && !markup.paths.empty())
                {
                    setKind(Kind::Ink);
                }
            }
            else if (const PDFInkAnnotation* inkAnnotation = dynamic_cast<const PDFInkAnnotation*>(parsedAnnotation.get()))
            {
                PDFMarkupTrimHelper::addPainterPath(markup.paths, inkAnnotation->getInkPath(), false);
            }
            break;
        }

        default:
            break;
    }

    if (markup.paths.empty())
    {
        markup.kind = Kind::NotTrimmed;
        markup.refusal = Refusal::Shape;
        markup.isExtendable = false;
    }

    markup.isEdge = !markup.paths.empty();
    return markup;
}

std::optional<PDFMarkupTrim::Place> PDFMarkupTrim::findPlace(const Paths& paths, const QPointF& point, PDFReal tolerance)
{
    std::optional<Place> place;
    for (size_t pathIndex = 0; pathIndex < paths.size(); ++pathIndex)
    {
        const Path& path = paths[pathIndex];
        PDFReal start = 0.0;
        for (size_t i = 0, count = PDFMarkupTrimHelper::getSegmentCount(path); i < count; ++i)
        {
            const QLineF segment = PDFMarkupTrimHelper::getSegment(path, i);
            const PDFReal length = segment.length();
            const QPointF vector = segment.p2() - segment.p1();
            const PDFReal parameter = length > 0.0 ? std::clamp(QPointF::dotProduct(point - segment.p1(), vector) / (length * length), 0.0, 1.0) : 0.0;
            const PDFReal distance = PDFMarkupTrimHelper::length(point - segment.p1() - vector * parameter);
            if (distance <= tolerance && (!place || distance < place->distance))
            {
                place = Place{ pathIndex, start + parameter * length, distance };
            }
            start += length;
        }
    }
    return place;
}

QPointF PDFMarkupTrim::getPoint(const Path& path, PDFReal position)
{
    if (path.points.empty())
    {
        return QPointF();
    }

    const std::vector<PDFReal> positions = PDFMarkupTrimHelper::getPositions(path);
    if (path.isClosed && positions.back() > 0.0)
    {
        position = std::fmod(position, positions.back());
    }

    for (size_t i = 0, count = PDFMarkupTrimHelper::getSegmentCount(path); i < count; ++i)
    {
        if (position <= positions[i + 1] || i + 1 == count)
        {
            const PDFReal length = positions[i + 1] - positions[i];
            return PDFMarkupTrimHelper::getSegment(path, i).pointAt(length > 0.0 ? std::clamp((position - positions[i]) / length, 0.0, 1.0) : 0.0);
        }
    }

    return path.points.front();
}

std::vector<QPointF> PDFMarkupTrim::getPiecePoints(const Path& path, PDFReal from, PDFReal to)
{
    std::vector<QPointF> points = { getPoint(path, from) };

    const std::vector<PDFReal> positions = PDFMarkupTrimHelper::getPositions(path);
    const int turns = path.isClosed ? 2 : 1;
    for (int turn = 0; turn < turns; ++turn)
    {
        for (size_t i = 0; i < path.points.size(); ++i)
        {
            const PDFReal position = positions[i] + turn * positions.back();
            if (position > from + PDFMarkupTrimHelper::CUT_EPSILON && position < to - PDFMarkupTrimHelper::CUT_EPSILON)
            {
                points.push_back(path.points[i]);
            }
        }
    }

    points.push_back(getPoint(path, to));
    return points;
}

std::vector<PDFReal> PDFMarkupTrim::findCuts(const Path& path, const std::vector<const Path*>& edges, bool isCutByItself)
{
    std::vector<PDFReal> cuts;
    if (!path.isValid())
    {
        return cuts;
    }

    const std::vector<PDFReal> positions = PDFMarkupTrimHelper::getPositions(path);
    for (const Path* edge : edges)
    {
        PDFMarkupTrimHelper::addCrossings(cuts, path, positions, *edge, TOUCH_TOLERANCE);
    }

    // Crossings of the path with itself, neighbouring segments always touch each other
    const size_t segmentCount = isCutByItself ? PDFMarkupTrimHelper::getSegmentCount(path) : 0;
    for (size_t i = 0; i < segmentCount; ++i)
    {
        const QLineF first = PDFMarkupTrimHelper::getSegment(path, i);
        for (size_t j = i + 2; j < segmentCount; ++j)
        {
            if (path.isClosed && i == 0 && j + 1 == segmentCount)
            {
                continue;
            }

            const QLineF second = PDFMarkupTrimHelper::getSegment(path, j);
            PDFReal firstPosition = 0.0;
            PDFReal secondPosition = 0.0;
            if (PDFMarkupTrimHelper::intersect(first, second, PDFMarkupTrimHelper::POINT_EPSILON, &firstPosition) &&
                PDFMarkupTrimHelper::intersect(second, first, PDFMarkupTrimHelper::POINT_EPSILON, &secondPosition))
            {
                cuts.push_back(positions[i] + firstPosition);
                cuts.push_back(positions[j] + secondPosition);
            }
        }
    }

    const PDFReal length = positions.back();
    PDFMarkupTrimHelper::sortCuts(cuts, length, path.isClosed);
    if (!path.isClosed)
    {
        // A line ending at an edge is not cut there
        std::erase_if(cuts, [length](PDFReal cut) { return cut <= TOUCH_TOLERANCE || cut >= length - TOUCH_TOLERANCE; });
    }
    return cuts;
}

std::vector<PDFReal> PDFMarkupTrim::findCrossings(const Path& path, const std::vector<QPointF>& polyline)
{
    std::vector<PDFReal> crossings;
    if (path.isValid())
    {
        Path edge;
        edge.points = polyline;
        const std::vector<PDFReal> positions = PDFMarkupTrimHelper::getPositions(path);
        PDFMarkupTrimHelper::addCrossings(crossings, path, positions, edge, PDFMarkupTrimHelper::POINT_EPSILON);
        PDFMarkupTrimHelper::sortCuts(crossings, positions.back(), path.isClosed);
    }
    return crossings;
}

std::optional<PDFMarkupTrim::Piece> PDFMarkupTrim::findPiece(const Path& path, const std::vector<PDFReal>& cuts, PDFReal position)
{
    if (cuts.empty() || (path.isClosed && cuts.size() < 2))
    {
        return std::nullopt;
    }

    const PDFReal length = path.getLength();
    auto it = std::upper_bound(cuts.cbegin(), cuts.cend(), position);

    Piece piece;
    if (path.isClosed)
    {
        const bool isOverStart = it == cuts.cbegin() || it == cuts.cend();
        piece.from = isOverStart ? cuts.back() : *std::prev(it);
        piece.to = isOverStart ? cuts.front() + length : *it;
    }
    else
    {
        piece.from = it == cuts.cbegin() ? 0.0 : *std::prev(it);
        piece.to = it == cuts.cend() ? length : *it;
    }
    return piece;
}

PDFMarkupTrim::Piece PDFMarkupTrim::getWholePiece(const Path& path)
{
    Piece piece;
    piece.to = path.getLength();
    return piece;
}

std::vector<std::vector<QPointF>> PDFMarkupTrim::getRemainingParts(const Path& path, const Pieces& pieces)
{
    std::vector<std::vector<QPointF>> parts;
    if (!path.isValid())
    {
        return parts;
    }

    const PDFReal length = path.getLength();
    Pieces sortedPieces = pieces;
    std::sort(sortedPieces.begin(), sortedPieces.end(), [](const Piece& first, const Piece& second) { return first.from < second.from; });

    auto addPart = [&parts, &path](PDFReal from, PDFReal to)
    {
        if (to - from > TOUCH_TOLERANCE)
        {
            parts.push_back(getPiecePoints(path, from, to));
        }
    };

    if (sortedPieces.empty())
    {
        parts.push_back(path.points);
        if (path.isClosed)
        {
            parts.back().push_back(path.points.front());
        }
        return parts;
    }

    PDFReal position = path.isClosed ? sortedPieces.front().from : 0.0;
    const PDFReal end = path.isClosed ? position + length : length;
    for (const Piece& piece : sortedPieces)
    {
        addPart(position, piece.from);
        position = std::max(position, piece.to);
    }
    addPart(position, end);
    return parts;
}

std::optional<PDFMarkupTrim::Extension> PDFMarkupTrim::findExtension(const Path& path, PDFReal position, const std::vector<const Path*>& edges)
{
    if (!path.isValid() || path.isClosed)
    {
        return std::nullopt;
    }

    Extension extension;
    extension.isStart = position < path.getLength() * 0.5;
    extension.from = extension.isStart ? path.points.front() : path.points.back();

    const QPointF previous = extension.isStart ? path.points[1] : path.points[path.points.size() - 2];
    const QPointF vector = extension.from - previous;
    const QPointF direction = vector / PDFMarkupTrimHelper::length(vector);

    // The ray is as long as the largest sheet
    constexpr PDFReal RAY_LENGTH = 100000.0;
    const QLineF ray(extension.from, extension.from + direction * RAY_LENGTH);
    PDFReal nearestDistance = std::numeric_limits<PDFReal>::max();
    for (const Path* edge : edges)
    {
        for (size_t i = 0, count = PDFMarkupTrimHelper::getSegmentCount(*edge); i < count; ++i)
        {
            PDFReal distance = 0.0;
            if (PDFMarkupTrimHelper::intersect(ray, PDFMarkupTrimHelper::getSegment(*edge, i), TOUCH_TOLERANCE, &distance) && distance > TOUCH_TOLERANCE)
            {
                nearestDistance = std::min(nearestDistance, distance);
            }
        }
    }

    if (nearestDistance > RAY_LENGTH)
    {
        return std::nullopt;
    }

    extension.to = extension.from + direction * nearestDistance;
    return extension;
}

PDFMarkupTrim::Result PDFMarkupTrim::trim(PDFDocumentBuilder* builder, const Markup& markup, const Pieces& pieces, const PDFMarkupColumns& columns)
{
    Result result;
    if (!builder || !markup.isTrimmable() || pieces.empty())
    {
        return result;
    }

    const PDFObjectReference page = PDFAnnotationManipulator::findAnnotationPage(builder->getStorage(), markup.annotation);
    if (!page.isValid())
    {
        return result;
    }

    auto removeMarkup = [&]()
    {
        builder->removeAnnotation(page, markup.annotation);
        result.isChanged = true;
        result.isRemoved = true;
    };

    if (markup.kind == Kind::Ink)
    {
        // The strokes stay in the markup, a stroke cut in the middle becomes two strokes
        std::vector<QPolygonF> strokes;
        const PDFAnnotationManipulator::Parts parts = PDFAnnotationManipulator::getParts(builder->getStorage(), markup.annotation);
        for (size_t i = 0; i < parts.shapes.size() && i < markup.paths.size(); ++i)
        {
            Pieces strokePieces;
            std::copy_if(pieces.cbegin(), pieces.cend(), std::back_inserter(strokePieces), [i](const Piece& piece) { return piece.path == i; });
            if (strokePieces.empty())
            {
                if (parts.shapes[i].size() >= 2)
                {
                    strokes.push_back(parts.shapes[i]);
                }
                continue;
            }

            for (const std::vector<QPointF>& part : getRemainingParts(markup.paths[i], strokePieces))
            {
                strokes.push_back(QPolygonF(QList<QPointF>(part.cbegin(), part.cend())));
            }
        }

        if (strokes.empty())
        {
            removeMarkup();
        }
        else if (PDFAnnotationManipulator::setParts(builder, markup.annotation, strokes))
        {
            result.isChanged = true;
            result.markups = { markup.annotation };
        }
        return result;
    }

    const Path& path = markup.paths.front();
    const std::vector<std::vector<QPointF>> parts = getRemainingParts(path, pieces);
    if (parts.empty())
    {
        removeMarkup();
        return result;
    }

    // The new markups are copies of the markup before it is changed
    result.markups = { markup.annotation };
    while (result.markups.size() < parts.size())
    {
        result.markups.push_back(PDFMarkupTrimHelper::copyMarkup(builder, markup.annotation, page));
    }

    const PDFDictionary* dictionary = builder->getStorage()->getDictionaryFromObject(builder->getStorage()->getObjectByReference(markup.annotation));
    const bool isMeasurement = dictionary->hasKey("Measure");
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const PDFObjectReference annotation = result.markups[i];
        const std::vector<QPointF>& points = parts[i];

        if (!isMeasurement && markup.kind != Kind::Outline)
        {
            // An arrow stays only at its own end, a dimension line has both of its ends
            const bool isStartCut = path.isClosed || PDFMarkupTrimHelper::length(points.front() - path.points.front()) > TOUCH_TOLERANCE;
            const bool isEndCut = path.isClosed || PDFMarkupTrimHelper::length(points.back() - path.points.back()) > TOUCH_TOLERANCE;
            PDFMarkupTrimHelper::removeLineEndings(builder, annotation, isStartCut, isEndCut);
        }

        if (i > 0)
        {
            // The homerun of a run and other quantities of the whole markup belong to its first part
            PDFTakeoffRuns::clearQuantitiesOfWholeMarkup(builder, annotation, columns);
        }

        PDFMarkupTrimHelper::setPoints(builder, annotation, markup.kind, points);
    }

    result.isChanged = true;
    return result;
}

bool PDFMarkupTrim::extend(PDFDocumentBuilder* builder, const Markup& markup, const Extension& extension)
{
    if (!builder || !markup.isExtendable || extension.path >= markup.paths.size())
    {
        return false;
    }

    std::vector<QPointF> points = markup.paths[extension.path].points;
    (extension.isStart ? points.front() : points.back()) = extension.to;
    return PDFMarkupTrimHelper::setPoints(builder, markup.annotation, markup.kind, points);
}

}   // namespace pdf
