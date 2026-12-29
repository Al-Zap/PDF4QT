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

#include "pdfmarkupshapes.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdfmarkupslist.h"
#include "pdftakeoffitems.h"

#include "clipper2/clipper.h"

#include <QUuid>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace pdf
{

/// File-local helpers of PDFMarkupShapes
class PDFMarkupShapesHelper
{
public:
    PDFMarkupShapesHelper() = delete;

    /// Points closer than this are the same point (page units)
    static constexpr PDFReal POINT_EPSILON = 1e-6;

    /// Longest miter of a corner of an offset polyline, in multiples of the distance
    static constexpr PDFReal MITER_LIMIT = 4.0;

    /// Count of decimal places of the integer grid of Clipper2 (page units)
    static constexpr int CLIPPER_PRECISION = 4;

    static PDFReal getLength(const QPointF& vector)
    {
        return std::sqrt(QPointF::dotProduct(vector, vector));
    }

    static QPointF normalized(const QPointF& vector)
    {
        const PDFReal length = getLength(vector);
        return length > POINT_EPSILON ? vector / length : QPointF();
    }

    static PDFReal cross(const QPointF& a, const QPointF& b)
    {
        return a.x() * b.y() - a.y() * b.x();
    }

    /// Removes repeated consecutive points (and the repeated first point of a closed shape)
    static std::vector<QPointF> removeDuplicates(const std::vector<QPointF>& points, bool isClosed)
    {
        std::vector<QPointF> result;
        result.reserve(points.size());
        for (const QPointF& point : points)
        {
            if (result.empty() || getLength(point - result.back()) > POINT_EPSILON)
            {
                result.push_back(point);
            }
        }

        if (isClosed)
        {
            while (result.size() > 1 && getLength(result.front() - result.back()) <= POINT_EPSILON)
            {
                result.pop_back();
            }
        }

        return result;
    }

    static PDFReal getBorderWidth(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        if (const PDFDictionary* borderStyle = storage->getDictionaryFromObject(dictionary->get("BS")))
        {
            if (borderStyle->hasKey("W"))
            {
                return loader.readNumberFromDictionary(borderStyle, "W", 1.0);
            }
        }

        const std::vector<PDFReal> border = loader.readNumberArrayFromDictionary(dictionary, "Border");
        if (border.size() >= 3)
        {
            return border[2];
        }

        return 1.0;
    }

    static bool isCloud(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        const PDFDictionary* borderEffect = storage->getDictionaryFromObject(dictionary->get("BE"));
        return borderEffect && loader.readNameFromDictionary(borderEffect, "S") == "C";
    }

    static PDFObject createNumberArray(const std::vector<PDFReal>& numbers)
    {
        PDFObjectFactory factory;
        factory << numbers;
        return factory.takeObject();
    }

    static PDFObject createPointArray(const std::vector<QPointF>& points)
    {
        std::vector<PDFReal> numbers;
        numbers.reserve(points.size() * 2);
        for (const QPointF& point : points)
        {
            numbers.push_back(point.x());
            numbers.push_back(point.y());
        }
        return createNumberArray(numbers);
    }

    static QRectF getBoundingRectangle(const std::vector<QPointF>& points)
    {
        QPolygonF polygon;
        for (const QPointF& point : points)
        {
            polygon << point;
        }
        return polygon.boundingRect();
    }

    static PDFObject createRectangle(const QRectF& rectangle)
    {
        return createNumberArray({ rectangle.left(), rectangle.top(), rectangle.right(), rectangle.bottom() });
    }

    static PDFObject createName(const char* name)
    {
        PDFObjectFactory factory;
        factory << WrapName(name);
        return factory.takeObject();
    }

    static PDFObject createString(const QString& text)
    {
        PDFObjectFactory factory;
        factory << text;
        return factory.takeObject();
    }

    static PDFObject createUniqueName()
    {
        return createString(QUuid::createUuid().toString(QUuid::WithoutBraces));
    }

    /// Removes all entries, which describe the geometry or the measurement of a markup
    static void removeGeometry(PDFDictionaryBuilder& dictionary)
    {
        for (const char* key : { "L", "LL", "LLE", "LLO", "Cap", "CP", "CO", "Vertices", "Path", "InkList", "RD", "QuadPoints", "AP", "AS" })
        {
            dictionary.removeEntry(key);
        }
    }

    static void removeMeasurement(PDFDictionaryBuilder& dictionary)
    {
        dictionary.removeEntry("IT");
        dictionary.removeEntry("Measure");
        dictionary.removeEntry(PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY);
    }

    /// Returns the parts of the cutouts, which lie inside of the polygon
    static std::vector<std::vector<QPointF>> getCutoutsInPolygon(const std::vector<std::vector<QPointF>>& cutouts, const std::vector<QPointF>& polygon)
    {
        auto createPath = [](const std::vector<QPointF>& points)
        {
            Clipper2Lib::PathD path;
            path.reserve(points.size());
            for (const QPointF& point : points)
            {
                path.emplace_back(point.x(), point.y());
            }
            return path;
        };

        std::vector<std::vector<QPointF>> result;
        try
        {
            const Clipper2Lib::PathsD clip = { createPath(polygon) };
            for (const std::vector<QPointF>& cutout : cutouts)
            {
                const Clipper2Lib::PathsD parts = Clipper2Lib::Intersect(Clipper2Lib::PathsD{ createPath(cutout) }, clip, Clipper2Lib::FillRule::NonZero, CLIPPER_PRECISION);
                for (const Clipper2Lib::PathD& part : parts)
                {
                    std::vector<QPointF> points;
                    points.reserve(part.size());
                    for (const Clipper2Lib::PointD& point : part)
                    {
                        points.emplace_back(point.x, point.y);
                    }
                    if (points.size() >= 3)
                    {
                        result.push_back(std::move(points));
                    }
                }
            }
        }
        catch (const Clipper2Lib::Clipper2Exception&)
        {
            return cutouts;
        }
        return result;
    }

    /// Returns cutouts of a polygon annotation
    static std::vector<std::vector<QPointF>> getCutouts(const PDFObjectStorage* storage, PDFObjectReference annotation)
    {
        const PDFAnnotationPtr parsedAnnotation = PDFAnnotation::parse(storage, annotation);
        const PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(parsedAnnotation.data());
        return polygon ? polygon->getCutouts() : std::vector<std::vector<QPointF>>();
    }

    /// Returns the kind of the markup created by the conversion (nothing, if the kind of the shape is kept)
    static std::optional<PDFMarkupKind> getConvertedKind(PDFMarkupShapes::Target target)
    {
        switch (target)
        {
            case PDFMarkupShapes::Target::Polyline:
                return PDFMarkupKind::Polyline;
            case PDFMarkupShapes::Target::Polygon:
                return PDFMarkupKind::Polygon;
            case PDFMarkupShapes::Target::Rectangle:
                return PDFMarkupKind::Rectangle;
            case PDFMarkupShapes::Target::LengthMeasurement:
                return PDFMarkupKind::Length;
            case PDFMarkupShapes::Target::AreaMeasurement:
                return PDFMarkupKind::Area;
            case PDFMarkupShapes::Target::PlainMarkup:
                break;
        }
        return std::nullopt;
    }

    /// Sets the geometry entries of the markup of the subtype
    static void setGeometry(PDFDictionaryBuilder& dictionary, const QByteArray& subtype, const std::vector<QPointF>& points, PDFReal borderWidth)
    {
        dictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), createName(subtype.constData()));

        QRectF rectangle = getBoundingRectangle(points);
        if (subtype == "Line")
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("L"), createPointArray({ points.front(), points.back() }));
        }
        else if (subtype == "Square")
        {
            // The border is drawn inside of the rectangle of the square
            const PDFReal halfWidth = borderWidth * 0.5;
            rectangle.adjust(-halfWidth, -halfWidth, halfWidth, halfWidth);
        }
        else
        {
            dictionary.setEntry(PDFInplaceOrMemoryString("Vertices"), createPointArray(points));
        }

        if (subtype != "Square")
        {
            // Regenerated appearance stream sets the exact rectangle
            const PDFReal margin = std::max(1.0, borderWidth) * 5.0;
            rectangle.adjust(-margin, -margin, margin, margin);
        }

        dictionary.setEntry(PDFInplaceOrMemoryString("Rect"), createRectangle(rectangle));
    }

    /// Returns the points of an arc from the start to the end around the center,
    /// along the shorter way, without the start and with the end point
    static void appendArc(std::vector<QPointF>& result, const QPointF& center, const QPointF& start, const QPointF& end, PDFReal radius)
    {
        const PDFReal startAngle = std::atan2(start.y() - center.y(), start.x() - center.x());
        const PDFReal endAngle = std::atan2(end.y() - center.y(), end.x() - center.x());
        PDFReal sweep = endAngle - startAngle;
        while (sweep > std::numbers::pi)
        {
            sweep -= 2.0 * std::numbers::pi;
        }
        while (sweep < -std::numbers::pi)
        {
            sweep += 2.0 * std::numbers::pi;
        }

        // A segment for each 7.5 degrees of the arc
        const int segments = std::clamp(int(std::ceil(std::abs(sweep) / (std::numbers::pi / 24.0))), 2, PDFMarkupShapes::MAXIMAL_ARC_SEGMENTS);
        for (int i = 1; i < segments; ++i)
        {
            const PDFReal angle = startAngle + sweep * PDFReal(i) / PDFReal(segments);
            result.emplace_back(center.x() + radius * std::cos(angle), center.y() + radius * std::sin(angle));
        }
        result.push_back(end);
    }
};

PDFMarkupShapes::Shape PDFMarkupShapes::getShape(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    Shape shape;
    if (!storage || !annotation.isValid())
    {
        return shape;
    }

    const PDFObject object = storage->getObjectByReference(annotation);
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(object);
    if (!dictionary)
    {
        return shape;
    }

    const PDFAnnotationPtr parsedAnnotation = PDFAnnotation::parse(storage, annotation);
    if (!parsedAnnotation)
    {
        return shape;
    }

    shape.isMeasurement = dictionary->hasKey("Measure");
    shape.isCloud = PDFMarkupShapesHelper::isCloud(storage, dictionary);

    switch (parsedAnnotation->getType())
    {
        case AnnotationType::Line:
        {
            const PDFLineAnnotation* lineAnnotation = dynamic_cast<const PDFLineAnnotation*>(parsedAnnotation.get());
            const QLineF line = lineAnnotation ? lineAnnotation->getLine() : QLineF();
            if (!line.isNull())
            {
                shape.points = { line.p1(), line.p2() };
                shape.isLine = true;
            }
            break;
        }

        case AnnotationType::Polyline:
        case AnnotationType::Polygon:
        {
            const PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(parsedAnnotation.get());
            if (!polygonalAnnotation || polygonalAnnotation->isSpace() || PDFAnnotationManipulator::isAngularMeasurement(parsedAnnotation.get()))
            {
                // Spaces of the takeoff have their own commands, angles have no length
                break;
            }

            // Points of a path with curves are not returned
            const PDFAnnotationManipulator::EditablePoints points = PDFAnnotationManipulator::getEditablePoints(parsedAnnotation.get());
            shape.isClosed = parsedAnnotation->getType() == AnnotationType::Polygon;
            shape.points = PDFMarkupShapesHelper::removeDuplicates(points.points, shape.isClosed);
            break;
        }

        case AnnotationType::Square:
        {
            PDFDocumentDataLoaderDecorator loader(storage);
            QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
            const std::vector<PDFReal> differences = loader.readNumberArrayFromDictionary(dictionary, "RD");
            if (differences.size() == 4)
            {
                rectangle.adjust(differences[0], differences[1], -differences[2], -differences[3]);
            }

            // Corners are the points on the middle of the border
            const PDFReal halfWidth = PDFMarkupShapesHelper::getBorderWidth(storage, dictionary) * 0.5;
            if (rectangle.width() > 2.0 * halfWidth && rectangle.height() > 2.0 * halfWidth)
            {
                rectangle.adjust(halfWidth, halfWidth, -halfWidth, -halfWidth);
            }

            if (rectangle.isValid())
            {
                shape.points = { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft() };
                shape.isClosed = true;
                shape.isRectangle = true;
            }
            break;
        }

        default:
            break;
    }

    if (!shape.isValid())
    {
        return Shape();
    }

    return shape;
}

std::vector<PDFMarkupShapes::Target> PDFMarkupShapes::getTargets(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    std::vector<Target> targets;
    const Shape shape = getShape(storage, annotation);
    if (!shape.isValid())
    {
        return targets;
    }

    if (shape.isLine)
    {
        targets = { Target::Polyline };
        targets.push_back(shape.isMeasurement ? Target::PlainMarkup : Target::LengthMeasurement);
    }
    else if (!shape.isClosed)
    {
        if (shape.points.size() >= 3)
        {
            targets.push_back(Target::Polygon);
            targets.push_back(Target::AreaMeasurement);
        }
        targets.push_back(shape.isMeasurement ? Target::PlainMarkup : Target::LengthMeasurement);
    }
    else if (shape.isRectangle)
    {
        targets.push_back(Target::Polygon);
        if (shape.isCloud)
        {
            targets.push_back(Target::Rectangle);
        }
        targets.push_back(shape.isMeasurement ? Target::PlainMarkup : Target::AreaMeasurement);
    }
    else
    {
        targets.push_back(Target::Polyline);
        if (shape.isCloud)
        {
            targets.push_back(Target::Rectangle);
        }
        targets.push_back(shape.isMeasurement ? Target::PlainMarkup : Target::AreaMeasurement);
    }

    return targets;
}

const char* PDFMarkupShapes::getTargetName(Target target)
{
    switch (target)
    {
        case Target::Polyline:
            return QT_TRANSLATE_NOOP("pdf::PDFMarkupShapes", "Polyline");
        case Target::Polygon:
            return QT_TRANSLATE_NOOP("pdf::PDFMarkupShapes", "Polygon");
        case Target::Rectangle:
            return QT_TRANSLATE_NOOP("pdf::PDFMarkupShapes", "Rectangle");
        case Target::LengthMeasurement:
            return QT_TRANSLATE_NOOP("pdf::PDFMarkupShapes", "Length Measurement");
        case Target::AreaMeasurement:
            return QT_TRANSLATE_NOOP("pdf::PDFMarkupShapes", "Area Measurement");
        case Target::PlainMarkup:
            return QT_TRANSLATE_NOOP("pdf::PDFMarkupShapes", "Markup without Measurement");
    }

    return "";
}

std::vector<QPointF> PDFMarkupShapes::getConvertedPoints(const Shape& shape, Target target)
{
    std::vector<QPointF> points = shape.points;
    if (points.empty())
    {
        return points;
    }

    switch (target)
    {
        case Target::Polyline:
        case Target::LengthMeasurement:
            if (shape.isClosed)
            {
                // The outline of the closed shape is kept as it was drawn
                points.push_back(points.front());
            }
            break;

        case Target::Polygon:
        case Target::AreaMeasurement:
            points = PDFMarkupShapesHelper::removeDuplicates(points, true);
            break;

        case Target::Rectangle:
        {
            const QRectF rectangle = PDFMarkupShapesHelper::getBoundingRectangle(points);
            points = { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft() };
            break;
        }

        case Target::PlainMarkup:
            break;
    }

    return points;
}

bool PDFMarkupShapes::convert(PDFDocumentBuilder* builder,
                              PDFObjectReference annotation,
                              Target target,
                              const MeasurementFunction& measurementFunction,
                              const QStringList& genericSubjects)
{
    if (!builder || !annotation.isValid())
    {
        return false;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    const std::vector<Target> targets = getTargets(storage, annotation);
    if (std::find(targets.cbegin(), targets.cend(), target) == targets.cend())
    {
        return false;
    }

    const bool isMeasurementTarget = target == Target::LengthMeasurement || target == Target::AreaMeasurement;
    if (isMeasurementTarget && !measurementFunction)
    {
        return false;
    }

    const Shape shape = getShape(storage, annotation);
    const std::vector<QPointF> points = getConvertedPoints(shape, target);
    if (points.size() < 2)
    {
        return false;
    }

    // The object keeps the dictionary alive
    const PDFObject object = storage->getObjectByReference(annotation);
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(object);
    PDFDocumentDataLoaderDecorator loader(storage);
    const QByteArray sourceSubtype = loader.readNameFromDictionary(dictionary, "Subtype");
    const PDFReal borderWidth = PDFMarkupShapesHelper::getBorderWidth(storage, dictionary);

    QByteArray subtype;
    switch (target)
    {
        case Target::Polyline:
            subtype = "PolyLine";
            break;
        case Target::Polygon:
        case Target::AreaMeasurement:
            subtype = "Polygon";
            break;
        case Target::Rectangle:
            subtype = "Square";
            break;
        case Target::LengthMeasurement:
            subtype = shape.isLine ? "Line" : "PolyLine";
            break;
        case Target::PlainMarkup:
            subtype = sourceSubtype;
            break;
    }

    Measurement measurement;
    if (isMeasurementTarget)
    {
        measurement = measurementFunction(target, points);
        if (!measurement.isValid())
        {
            return false;
        }
    }

    PDFDictionaryBuilder modifiedDictionary(*dictionary);
    PDFMarkupShapesHelper::removeGeometry(modifiedDictionary);
    PDFMarkupShapesHelper::removeMeasurement(modifiedDictionary);

    if (subtype != "Polygon")
    {
        // Only an area has cutouts
        modifiedDictionary.removeEntry(PDFPolygonalGeometryAnnotation::CUTOUTS_KEY);
    }

    // A length can't be counted as a takeoff item of an area
    const PDFTakeoffItemAssignment takeoffItem = PDFTakeoffItems::getAssignment(storage, dictionary);
    const std::optional<PDFMarkupKind> convertedKind = PDFMarkupShapesHelper::getConvertedKind(target);
    if (takeoffItem.isValid() && convertedKind && !PDFTakeoffItems::isCompatible(takeoffItem.kind, *convertedKind))
    {
        modifiedDictionary.removeEntry(PDFTakeoffItems::TAKEOFF_ITEM_KEY);
    }

    if (subtype != "Line" && subtype != "PolyLine")
    {
        // Line endings belong only to the lines
        modifiedDictionary.removeEntry("LE");
    }

    if (subtype != "Polygon" && subtype != "Square")
    {
        // Border effects (clouds) belong only to the closed shapes
        modifiedDictionary.removeEntry("BE");
    }

    if (target == Target::Rectangle)
    {
        modifiedDictionary.removeEntry("BE");
    }

    PDFMarkupShapesHelper::setGeometry(modifiedDictionary, subtype, points, borderWidth);

    if (target == Target::PlainMarkup && sourceSubtype == "Square")
    {
        // A square keeps its rectangle, the border effect of a cloud needs its difference rectangle
        modifiedDictionary.setEntry(PDFInplaceOrMemoryString("Rect"), dictionary->get("Rect"));
        if (dictionary->hasKey("RD"))
        {
            modifiedDictionary.setEntry(PDFInplaceOrMemoryString("RD"), dictionary->get("RD"));
        }
    }

    if (isMeasurementTarget)
    {
        const char* intent = "PolygonDimension";
        if (target == Target::LengthMeasurement)
        {
            intent = shape.isLine ? "LineDimension" : "PolyLineDimension";
        }

        modifiedDictionary.setEntry(PDFInplaceOrMemoryString("IT"), PDFMarkupShapesHelper::createName(intent));
        modifiedDictionary.setEntry(PDFInplaceOrMemoryString("Measure"), measurement.measure);

        if (target == Target::LengthMeasurement && !shape.isLine)
        {
            // A dimension polyline with three points would be an angle otherwise
            modifiedDictionary.setEntry(PDFInplaceOrMemoryString(PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY),
                                        PDFMarkupShapesHelper::createName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH));
        }

        if (shape.isLine)
        {
            // The measured value is displayed along the dimension line
            modifiedDictionary.setEntry(PDFInplaceOrMemoryString("Cap"), PDFObject::createBool(true));
            modifiedDictionary.setEntry(PDFInplaceOrMemoryString("CP"), PDFMarkupShapesHelper::createName("Top"));
        }

        // The displayed value replaces the value of an earlier measurement, a comment
        // of an ordinary markup is kept below the value
        const QString oldContents = loader.readTextStringFromDictionary(dictionary, "Contents", QString());
        QString contents = measurement.contents;
        if (!shape.isMeasurement && !oldContents.trimmed().isEmpty())
        {
            contents = QString("%1\n%2").arg(measurement.contents, oldContents);
        }
        modifiedDictionary.setEntry(PDFInplaceOrMemoryString("Contents"), PDFMarkupShapesHelper::createString(contents));

        const QString oldSubject = loader.readTextStringFromDictionary(dictionary, "Subj", QString()).trimmed();
        const bool isGenericSubject = oldSubject.isEmpty() ||
                                      std::any_of(genericSubjects.cbegin(), genericSubjects.cend(),
                                                  [&oldSubject](const QString& subject) { return subject.compare(oldSubject, Qt::CaseInsensitive) == 0; });
        if (isGenericSubject && !measurement.subject.isEmpty())
        {
            modifiedDictionary.setEntry(PDFInplaceOrMemoryString("Subj"), PDFMarkupShapesHelper::createString(measurement.subject));
        }
    }

    // The area was measured without the cutouts, so they are set after it, which subtracts them
    std::vector<std::vector<QPointF>> cutouts;
    if (target == Target::AreaMeasurement)
    {
        cutouts = PDFMarkupShapesHelper::getCutouts(storage, annotation);
        modifiedDictionary.removeEntry(PDFPolygonalGeometryAnnotation::CUTOUTS_KEY);
    }

    builder->setObject(annotation, PDFObject::createDictionary(std::move(modifiedDictionary)));

    if (cutouts.empty() || !PDFAnnotationManipulator::setCutouts(builder, annotation, cutouts))
    {
        builder->updateAnnotationAppearanceStreams(annotation);
    }
    return true;
}

QPolygonF PDFMarkupShapes::offsetPolyline(const QPolygonF& polyline, PDFReal distance)
{
    using Helper = PDFMarkupShapesHelper;

    const std::vector<QPointF> points = Helper::removeDuplicates(std::vector<QPointF>(polyline.cbegin(), polyline.cend()), false);
    if (points.size() < 2)
    {
        return QPolygonF();
    }

    // Each segment moved to the left of its direction (the y axis of the page points up)
    struct OffsetSegment
    {
        QPointF start;
        QPointF end;
        QPointF direction;
    };

    std::vector<OffsetSegment> segments;
    segments.reserve(points.size() - 1);
    for (size_t i = 0; i + 1 < points.size(); ++i)
    {
        const QPointF direction = Helper::normalized(points[i + 1] - points[i]);
        const QPointF normal(-direction.y(), direction.x());
        segments.push_back({ points[i] + normal * distance, points[i + 1] + normal * distance, direction });
    }

    QPolygonF result;
    result << segments.front().start;
    for (size_t i = 1; i < segments.size(); ++i)
    {
        const OffsetSegment& previous = segments[i - 1];
        const OffsetSegment& next = segments[i];
        const PDFReal denominator = Helper::cross(previous.direction, next.direction);

        if (std::abs(denominator) < 1e-9)
        {
            if (QPointF::dotProduct(previous.direction, next.direction) > 0.0)
            {
                // Straight continuation
                result << previous.end;
            }
            else
            {
                // The line turns back
                result << previous.end << next.start;
            }
            continue;
        }

        // Intersection of the two moved lines
        const PDFReal t = Helper::cross(next.start - previous.start, next.direction) / denominator;
        const QPointF miter = previous.start + previous.direction * t;

        if (Helper::getLength(miter - points[i]) > Helper::MITER_LIMIT * std::abs(distance))
        {
            // Too sharp corner is beveled
            result << previous.end << next.start;
        }
        else
        {
            result << miter;
        }
    }
    result << segments.back().end;

    return result;
}

std::vector<QPolygonF> PDFMarkupShapes::offsetPolygon(const QPolygonF& polygon, PDFReal distance)
{
    std::vector<QPolygonF> result;
    const std::vector<QPointF> points = PDFMarkupShapesHelper::removeDuplicates(std::vector<QPointF>(polygon.cbegin(), polygon.cend()), true);
    if (points.size() < 3)
    {
        return result;
    }

    try
    {
        Clipper2Lib::PathD path;
        path.reserve(points.size());
        for (const QPointF& point : points)
        {
            path.emplace_back(point.x(), point.y());
        }

        // Clipper2 grows the outer polygons by a positive distance regardless of their orientation
        const Clipper2Lib::PathsD offset = Clipper2Lib::InflatePaths(Clipper2Lib::PathsD{ path }, distance,
                                                                     Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon,
                                                                     PDFMarkupShapesHelper::MITER_LIMIT, PDFMarkupShapesHelper::CLIPPER_PRECISION);

        for (const Clipper2Lib::PathD& offsetPath : offset)
        {
            QPolygonF resultPolygon;
            for (const Clipper2Lib::PointD& point : offsetPath)
            {
                resultPolygon << QPointF(point.x, point.y);
            }

            // Holes (a shrunk ring) cannot be a polygon markup
            if (resultPolygon.size() >= 3 && Clipper2Lib::IsPositive(offsetPath) == Clipper2Lib::IsPositive(path))
            {
                result.push_back(resultPolygon);
            }
        }
    }
    catch (const Clipper2Lib::Clipper2Exception&)
    {
        result.clear();
    }

    return result;
}

std::vector<QPolygonF> PDFMarkupShapes::getOffsetShapes(const Shape& shape, PDFReal distance, OffsetSide side)
{
    std::vector<QPolygonF> result;
    if (!shape.isValid() || !(distance > 0.0))
    {
        return result;
    }

    const QPolygonF polygon(QList<QPointF>(shape.points.cbegin(), shape.points.cend()));
    auto addOffset = [&](PDFReal signedDistance)
    {
        if (shape.isClosed)
        {
            const std::vector<QPolygonF> offset = offsetPolygon(polygon, signedDistance);
            result.insert(result.end(), offset.cbegin(), offset.cend());
        }
        else
        {
            const QPolygonF offset = offsetPolyline(polygon, signedDistance);
            if (offset.size() >= 2)
            {
                result.push_back(offset);
            }
        }
    };

    if (side == OffsetSide::Left || side == OffsetSide::Both)
    {
        addOffset(distance);
    }

    if (side == OffsetSide::Right || side == OffsetSide::Both)
    {
        addOffset(-distance);
    }

    return result;
}

std::vector<PDFObjectReference> PDFMarkupShapes::createOffsetCopies(PDFDocumentBuilder* builder,
                                                                    PDFObjectReference annotation,
                                                                    PDFReal distance,
                                                                    OffsetSide side)
{
    std::vector<PDFObjectReference> copies;
    if (!builder || !annotation.isValid())
    {
        return copies;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    const Shape shape = getShape(storage, annotation);
    const PDFObjectReference page = PDFAnnotationManipulator::findAnnotationPage(storage, annotation);
    if (!shape.isValid() || !page.isValid())
    {
        return copies;
    }

    const std::vector<QPolygonF> offsetShapes = getOffsetShapes(shape, distance, side);
    if (offsetShapes.empty())
    {
        return copies;
    }

    // The object keeps the dictionary alive, because adding of an object
    // can replace the objects in the storage
    const PDFObject object = storage->getObjectByReference(annotation);
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(object);
    const PDFReal borderWidth = PDFMarkupShapesHelper::getBorderWidth(storage, dictionary);

    for (const QPolygonF& offsetShape : offsetShapes)
    {
        const std::vector<QPointF> points(offsetShape.cbegin(), offsetShape.cend());
        if (shape.isLine && points.size() != 2)
        {
            continue;
        }

        // The copy is the same markup without its comment thread
        PDFDictionaryBuilder copyDictionary(*dictionary);
        for (const char* key : { "P", "Popup", "IRT", "RT", "StructParent", "NM", "Path", "AP", "AS" })
        {
            copyDictionary.removeEntry(key);
        }
        copyDictionary.setEntry(PDFInplaceOrMemoryString("NM"), PDFMarkupShapesHelper::createUniqueName());
        copyDictionary.setEntry(PDFInplaceOrMemoryString("P"), PDFObject::createReference(page));

        // The copy is created with the original shape first, so the measured value
        // of a measurement is then recomputed for the new shape
        QByteArray subtype = shape.isLine ? "Line" : (shape.isClosed ? "Polygon" : "PolyLine");
        if (shape.isRectangle)
        {
            copyDictionary.removeEntry("RD");
        }
        PDFMarkupShapesHelper::setGeometry(copyDictionary, subtype, shape.points, borderWidth);

        const PDFObjectReference copy = builder->addObject(PDFObject::createDictionary(std::move(copyDictionary)));

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Annots");
        factory << std::vector<PDFObjectReference>{ copy };
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->appendTo(page, factory.takeObject());

        if (!PDFAnnotationManipulator::setEditablePoints(builder, copy, points))
        {
            builder->updateAnnotationAppearanceStreams(copy);
        }

        // Cutouts of an area are cut by the new boundary (a shrunk area does not contain them all)
        const std::vector<std::vector<QPointF>> cutouts = PDFMarkupShapesHelper::getCutouts(storage, copy);
        if (!cutouts.empty())
        {
            PDFAnnotationManipulator::setCutouts(builder, copy, PDFMarkupShapesHelper::getCutoutsInPolygon(cutouts, points));
        }

        copies.push_back(copy);
    }

    return copies;
}

std::vector<QPointF> PDFMarkupShapes::roundCorners(const std::vector<QPointF>& inputPoints, bool isClosed, PDFReal radius)
{
    using Helper = PDFMarkupShapesHelper;

    const std::vector<QPointF> points = Helper::removeDuplicates(inputPoints, isClosed);
    const size_t count = points.size();
    if (!(radius > 0.0) || count < 3)
    {
        return points;
    }

    std::vector<QPointF> result;
    result.reserve(count * MAXIMAL_ARC_SEGMENTS);

    for (size_t i = 0; i < count; ++i)
    {
        const bool isEndPoint = !isClosed && (i == 0 || i + 1 == count);
        if (isEndPoint)
        {
            result.push_back(points[i]);
            continue;
        }

        const size_t previousIndex = (i + count - 1) % count;
        const size_t nextIndex = (i + 1) % count;
        const QPointF& point = points[i];
        const QPointF toPrevious = points[previousIndex] - point;
        const QPointF toNext = points[nextIndex] - point;
        const PDFReal previousLength = Helper::getLength(toPrevious);
        const PDFReal nextLength = Helper::getLength(toNext);
        const QPointF u = toPrevious / previousLength;
        const QPointF v = toNext / nextLength;

        // Interior angle of the corner
        const PDFReal angle = std::acos(std::clamp(QPointF::dotProduct(u, v), -1.0, 1.0));
        if (angle > std::numbers::pi - 1e-3 || angle < 1e-3)
        {
            // Straight line, or a line turning back, has no corner to round
            result.push_back(point);
            continue;
        }

        // The arc may use a half of a segment shared with another corner,
        // the whole segment going to the end of an open polyline
        const bool isPreviousEndPoint = !isClosed && previousIndex == 0;
        const bool isNextEndPoint = !isClosed && nextIndex + 1 == count;
        const PDFReal maximalTangent = std::min(isPreviousEndPoint ? previousLength : previousLength * 0.5,
                                                isNextEndPoint ? nextLength : nextLength * 0.5);

        const PDFReal halfTangent = std::tan(angle * 0.5);
        const PDFReal tangentLength = std::min(radius / halfTangent, maximalTangent);
        const PDFReal effectiveRadius = tangentLength * halfTangent;
        if (effectiveRadius <= Helper::POINT_EPSILON)
        {
            result.push_back(point);
            continue;
        }

        const QPointF start = point + u * tangentLength;
        const QPointF end = point + v * tangentLength;
        const QPointF bisector = Helper::normalized(u + v);
        const QPointF center = point + bisector * (effectiveRadius / std::sin(angle * 0.5));

        if (result.empty() || Helper::getLength(result.back() - start) > Helper::POINT_EPSILON)
        {
            result.push_back(start);
        }
        Helper::appendArc(result, center, start, end, effectiveRadius);
    }

    return Helper::removeDuplicates(result, isClosed);
}

bool PDFMarkupShapes::canRoundCorners(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    const Shape shape = getShape(storage, annotation);
    return shape.isValid() && !shape.isLine && shape.points.size() >= 3;
}

bool PDFMarkupShapes::roundCorners(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFReal radius)
{
    if (!builder || !canRoundCorners(builder->getStorage(), annotation) || !(radius > 0.0))
    {
        return false;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    const Shape shape = getShape(storage, annotation);
    const std::vector<QPointF> points = roundCorners(shape.points, shape.isClosed, radius);
    if (points.size() <= shape.points.size())
    {
        // No corner was rounded
        return false;
    }

    if (shape.isRectangle)
    {
        // A rectangle with round corners is a polygon
        const PDFObject object = storage->getObjectByReference(annotation);
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(object);
        PDFDictionaryBuilder modifiedDictionary(*dictionary);
        modifiedDictionary.removeEntry("RD");
        modifiedDictionary.removeEntry("AP");
        PDFMarkupShapesHelper::setGeometry(modifiedDictionary, "Polygon", shape.points, PDFMarkupShapesHelper::getBorderWidth(storage, dictionary));
        builder->setObject(annotation, PDFObject::createDictionary(std::move(modifiedDictionary)));
    }

    return PDFAnnotationManipulator::setEditablePoints(builder, annotation, points);
}

}   // namespace pdf
