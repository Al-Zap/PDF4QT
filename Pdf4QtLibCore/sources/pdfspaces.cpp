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

#include "pdfspaces.h"
#include "pdfannotation.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfmeasure.h"

#include <array>

#include <algorithm>
#include <map>

namespace pdf
{

/// Helper functions of the spaces
class PDFSpacesHelper
{
public:
    PDFSpacesHelper() = delete;

    /// Returns the signed area of the polygon (shoelace formula)
    static PDFReal getSignedArea(const QPolygonF& polygon);

    /// Returns the conversion factor of the first number format, or 1
    static PDFReal getFactor(const std::vector<PDFNumberFormat>& formats);

    /// Computes the area and the perimeter of the space in the units of the viewport
    /// of the page, which contains the space
    static void computeMeasuredValues(const PDFObjectStorage* storage, const PDFPage* page, PDFSpace& space);

    /// Returns the outline of the polygonal annotation (its vertices, or the
    /// first subpath of its path)
    static QPolygonF getOutline(const PDFPolygonalGeometryAnnotation* annotation);
};

bool PDFSpace::contains(const QPointF& point) const
{
    return polygon.size() >= 3 && polygon.containsPoint(point, Qt::OddEvenFill);
}

PDFReal PDFSpacesHelper::getSignedArea(const QPolygonF& polygon)
{
    PDFReal area = 0.0;
    const int count = int(polygon.size());
    for (int i = 0; i < count; ++i)
    {
        const QPointF& start = polygon[i];
        const QPointF& end = polygon[(i + 1) % count];
        area += start.x() * end.y() - start.y() * end.x();
    }
    return area * 0.5;
}

PDFReal PDFSpacesHelper::getFactor(const std::vector<PDFNumberFormat>& formats)
{
    return formats.empty() ? 1.0 : formats.front().getConversionFactor();
}

void PDFSpacesHelper::computeMeasuredValues(const PDFObjectStorage* storage, const PDFPage* page, PDFSpace& space)
{
    if (!page || space.polygon.size() < 3)
    {
        return;
    }

    const std::vector<PDFViewport> viewports = PDFViewport::parseViewports(storage, page->getViewports(storage));
    if (viewports.empty())
    {
        return;
    }

    // The viewport at the center of the space defines its scale (scale regions
    // drawn by the user and viewports of CAD applications are both used)
    const PDFViewport* viewport = PDFViewport::findViewportForPoint(viewports, space.polygon.boundingRect().center());
    if (!viewport)
    {
        for (const QPointF& point : space.polygon)
        {
            if ((viewport = PDFViewport::findViewportForPoint(viewports, point)))
            {
                break;
            }
        }
    }

    if (!viewport || !viewport->getMeasure().isRectilinear() || viewport->getMeasure().getUnitsPerUserSpaceUnit() <= 0.0)
    {
        return;
    }

    const PDFMeasure& measure = viewport->getMeasure();
    const PDFReal scaleX = getFactor(measure.getXFormat());
    const PDFReal scaleY = getFactor(measure.getYFormat()) * measure.getFactorYX();

    QPolygonF scaled;
    PDFReal perimeter = 0.0;
    for (int i = 0; i < space.polygon.size(); ++i)
    {
        const QPointF point(space.polygon[i].x() * scaleX, space.polygon[i].y() * scaleY);
        if (!scaled.isEmpty())
        {
            perimeter += QLineF(scaled.back(), point).length();
        }
        scaled << point;
    }
    if (!space.polygon.isClosed())
    {
        perimeter += QLineF(scaled.back(), scaled.front()).length();
    }

    const bool hasDistanceFormat = !measure.getDistanceFormat().empty();
    const std::vector<PDFNumberFormat>& distanceFormat = hasDistanceFormat ? measure.getDistanceFormat() : measure.getXFormat();
    space.perimeter = (hasDistanceFormat ? perimeter : perimeter / scaleX) * getFactor(distanceFormat);
    space.lengthUnit = distanceFormat.empty() ? QString() : distanceFormat.front().getUnitLabel();
    space.area = std::abs(getSignedArea(scaled)) * getFactor(measure.getAreaFormat());
    space.areaUnit = measure.getAreaFormat().empty() ? QString() : measure.getAreaFormat().front().getUnitLabel();
}

QPolygonF PDFSpacesHelper::getOutline(const PDFPolygonalGeometryAnnotation* annotation)
{
    QPolygonF polygon;
    if (!annotation->getPath().isEmpty())
    {
        const QList<QPolygonF> subpaths = annotation->getPath().toSubpathPolygons();
        if (!subpaths.isEmpty())
        {
            polygon = subpaths.front();
        }
    }
    else
    {
        for (const QPointF& point : annotation->getVertices())
        {
            polygon << point;
        }
    }

    // The closing point is not needed for the tests of the points
    if (polygon.size() > 1 && polygon.isClosed())
    {
        polygon.removeLast();
    }

    return polygon;
}

bool PDFSpaces::isSpace(const PDFDictionary* dictionary)
{
    if (!dictionary)
    {
        return false;
    }

    const PDFObject& object = dictionary->get(SPACE_KEY);
    return object.isBool() ? object.getBool() : !object.isNull();
}

PDFSpaceList PDFSpaces::collect(const PDFDocument* document)
{
    PDFSpaceList spaces;

    if (!document)
    {
        return spaces;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    const size_t pageCount = catalog->getPageCount();

    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        for (const PDFObjectReference& annotationReference : page->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotationReference));
            if (!isSpace(dictionary))
            {
                continue;
            }

            PDFAnnotationPtr annotation = PDFAnnotation::parse(storage, annotationReference);
            const PDFPolygonalGeometryAnnotation* polygonAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.data());
            if (!polygonAnnotation || polygonAnnotation->getType() != AnnotationType::Polygon)
            {
                continue;
            }

            PDFSpace space;
            space.annotation = annotationReference;
            space.pageIndex = PDFInteger(pageIndex);
            space.name = polygonAnnotation->getContents().simplified();
            space.polygon = PDFSpacesHelper::getOutline(polygonAnnotation);
            space.color = PDFAnnotation::getFillColorFromAnnotationColor(polygonAnnotation->getColor(), 1.0);
            space.pageArea = std::abs(PDFSpacesHelper::getSignedArea(space.polygon));

            if (space.polygon.size() < 3)
            {
                continue;
            }

            if (space.name.isEmpty())
            {
                space.name = PDFTranslationContext::tr("Space");
            }

            PDFSpacesHelper::computeMeasuredValues(storage, page, space);
            spaces.push_back(std::move(space));
        }
    }

    return spaces;
}

void PDFSpaces::measureSpace(const PDFDocument* document, PDFSpace& space)
{
    if (!document || space.pageIndex < 0 || size_t(space.pageIndex) >= document->getCatalog()->getPageCount())
    {
        return;
    }

    if (space.polygon.size() > 1 && space.polygon.isClosed())
    {
        space.polygon.removeLast();
    }

    PDFSpacesHelper::computeMeasuredValues(&document->getStorage(), document->getCatalog()->getPage(space.pageIndex), space);
}

const PDFSpace* PDFSpaces::findSpace(const PDFSpaceList& spaces, PDFInteger pageIndex, const QPointF& point)
{
    const PDFSpace* result = nullptr;
    for (const PDFSpace& space : spaces)
    {
        if (space.pageIndex == pageIndex && space.contains(point) && (!result || space.pageArea < result->pageArea))
        {
            result = &space;
        }
    }
    return result;
}

QString PDFSpaces::findSpaceName(const PDFSpaceList& spaces, PDFInteger pageIndex, const std::vector<QPointF>& points)
{
    if (points.empty())
    {
        return QString();
    }

    // Spaces of other pages are not searched
    const bool hasSpaceOnPage = std::any_of(spaces.cbegin(), spaces.cend(), [pageIndex](const PDFSpace& space) { return space.pageIndex == pageIndex; });
    if (!hasSpaceOnPage)
    {
        return QString();
    }

    if (const PDFSpace* space = findSpace(spaces, pageIndex, points.front()))
    {
        return space->name;
    }

    // Center is outside of all spaces, the space containing most of the points wins
    // (the first one of them in the order of the points, if more spaces have the same count)
    std::map<QString, int> counts;
    std::vector<QString> order;
    for (size_t i = 1; i < points.size(); ++i)
    {
        if (const PDFSpace* space = findSpace(spaces, pageIndex, points[i]))
        {
            if (counts[space->name]++ == 0)
            {
                order.push_back(space->name);
            }
        }
    }

    QString result;
    int bestCount = 0;
    for (const QString& name : order)
    {
        // Half of the points at least, so a run passing through a corner of a space stays outside of it
        const int count = counts[name];
        if (count > bestCount && 2 * count >= int(points.size() - 1))
        {
            bestCount = count;
            result = name;
        }
    }

    return result;
}

std::vector<QPointF> PDFSpaces::getReferencePoints(const PDFAnnotation* annotation)
{
    std::vector<QPointF> points;
    if (!annotation)
    {
        return points;
    }

    points.push_back(annotation->getRectangle().center());

    if (const PDFLineAnnotation* lineAnnotation = dynamic_cast<const PDFLineAnnotation*>(annotation))
    {
        points.push_back(lineAnnotation->getLine().p1());
        points.push_back(lineAnnotation->getLine().p2());
    }
    else if (const PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation))
    {
        const QPolygonF outline = PDFSpacesHelper::getOutline(polygonalAnnotation);
        if (annotation->getType() == AnnotationType::Polygon && outline.size() >= 3)
        {
            // Center of an outline lies in the space, which holds the outline; the center
            // of the rectangle is used only, when the vertices are around it
            points.front() = outline.boundingRect().center();
        }
        points.insert(points.end(), outline.cbegin(), outline.cend());
    }
    else if (const PDFInkAnnotation* inkAnnotation = dynamic_cast<const PDFInkAnnotation*>(annotation))
    {
        for (const QPolygonF& polygon : inkAnnotation->getInkPath().toSubpathPolygons())
        {
            points.insert(points.end(), polygon.cbegin(), polygon.cend());
        }
    }

    return points;
}

int PDFSpaces::compareNames(const QString& left, const QString& right)
{
    if (left.isEmpty() || right.isEmpty())
    {
        return int(left.isEmpty()) - int(right.isEmpty());
    }

    // Natural order: runs of digits are compared as numbers (QCollator has no numeric
    // mode without ICU), the other characters ignoring the letter case
    int leftIndex = 0;
    int rightIndex = 0;
    while (leftIndex < left.size() && rightIndex < right.size())
    {
        const bool isLeftDigit = left[leftIndex].isDigit();
        const bool isRightDigit = right[rightIndex].isDigit();

        if (isLeftDigit && isRightDigit)
        {
            int leftEnd = leftIndex;
            int rightEnd = rightIndex;
            while (leftEnd < left.size() && left[leftEnd].isDigit())
            {
                ++leftEnd;
            }
            while (rightEnd < right.size() && right[rightEnd].isDigit())
            {
                ++rightEnd;
            }

            // Leading zeros don't change the number
            QStringView leftNumber = QStringView(left).mid(leftIndex, leftEnd - leftIndex);
            QStringView rightNumber = QStringView(right).mid(rightIndex, rightEnd - rightIndex);
            while (leftNumber.size() > 1 && leftNumber.front() == QChar('0'))
            {
                leftNumber = leftNumber.mid(1);
            }
            while (rightNumber.size() > 1 && rightNumber.front() == QChar('0'))
            {
                rightNumber = rightNumber.mid(1);
            }

            if (leftNumber.size() != rightNumber.size())
            {
                return leftNumber.size() < rightNumber.size() ? -1 : 1;
            }

            const int result = leftNumber.compare(rightNumber);
            if (result != 0)
            {
                return result;
            }

            leftIndex = leftEnd;
            rightIndex = rightEnd;
            continue;
        }

        const int result = QStringView(left).mid(leftIndex, 1).compare(QStringView(right).mid(rightIndex, 1), Qt::CaseInsensitive);
        if (result != 0)
        {
            return result;
        }

        ++leftIndex;
        ++rightIndex;
    }

    const int leftRemaining = int(left.size()) - leftIndex;
    const int rightRemaining = int(right.size()) - rightIndex;
    if (leftRemaining != rightRemaining)
    {
        return leftRemaining < rightRemaining ? -1 : 1;
    }

    return left.compare(right);
}

QStringList PDFSpaces::getSpaceNames(const PDFSpaceList& spaces)
{
    QStringList names;
    for (const PDFSpace& space : spaces)
    {
        if (!names.contains(space.name))
        {
            names << space.name;
        }
    }

    std::stable_sort(names.begin(), names.end(), [](const QString& left, const QString& right) { return compareNames(left, right) < 0; });
    return names;
}

PDFSpaceTotals PDFSpaces::getTotals(const PDFSpaceList& spaces, const QStringList& sheetNames)
{
    PDFSpaceTotals totals;

    for (const QString& name : getSpaceNames(spaces))
    {
        PDFSpaceTotal total;
        total.name = name;

        for (const PDFSpace& space : spaces)
        {
            if (space.name != name)
            {
                continue;
            }

            ++total.count;

            const QString sheet = space.pageIndex >= 0 && space.pageIndex < sheetNames.size() ? sheetNames[space.pageIndex] : PDFTranslationContext::tr("Page %1").arg(space.pageIndex + 1);
            if (!total.sheets.contains(sheet))
            {
                total.sheets << sheet;
            }

            // Areas in other units (sheets of other scales) can't be summed up
            if (space.hasArea() && (!total.hasArea || total.areaUnit == space.areaUnit))
            {
                total.area += space.area;
                total.areaUnit = space.areaUnit;
                total.hasArea = true;
            }
        }

        totals.push_back(std::move(total));
    }

    return totals;
}

QString PDFSpaces::getNoSpaceText()
{
    return PDFTranslationContext::tr("No Space");
}

QString PDFSpaces::getDisplayName(const QString& name)
{
    return name.isEmpty() ? getNoSpaceText() : name;
}

QColor PDFSpaces::getDefaultColor(int index)
{
    static const std::array<QColor, 8> colors = {
        QColor(0, 114, 178),
        QColor(213, 94, 0),
        QColor(0, 158, 115),
        QColor(204, 121, 167),
        QColor(230, 159, 0),
        QColor(86, 180, 233),
        QColor(120, 94, 240),
        QColor(160, 160, 0)
    };

    return colors[size_t(qAbs(index)) % colors.size()];
}

PDFObjectReference PDFSpaces::createSpace(PDFDocumentBuilder* builder,
                                          PDFObjectReference page,
                                          const QPolygonF& polygon,
                                          const QString& name,
                                          const QColor& color,
                                          const QString& author)
{
    QPolygonF outline = polygon;
    if (outline.size() > 1 && outline.isClosed())
    {
        outline.removeLast();
    }

    if (!builder || !page.isValid() || outline.size() < 3)
    {
        return PDFObjectReference();
    }

    constexpr PDFReal borderWidth = 2.0;
    const QString spaceName = name.simplified().isEmpty() ? PDFTranslationContext::tr("Space") : name.simplified();
    const PDFObjectReference annotation = builder->createAnnotationPolygon(page, outline, borderWidth, color, color, author, PDFTranslationContext::tr("Space"), spaceName);

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(SPACE_KEY);
    factory << true;
    factory.endDictionaryItem();
    // Interior is nearly transparent, so the drawing stays readable, the outline is opaque
    factory.beginDictionaryItem("ca");
    factory << FILL_OPACITY;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);

    // The space is moved to the beginning of the annotation array, so it is drawn
    // below the markers and the measurements and it doesn't catch their clicks
    const PDFObjectStorage* storage = builder->getStorage();
    if (const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(storage->getObjectByReference(page)))
    {
        PDFDocumentDataLoaderDecorator loader(storage);
        std::vector<PDFObjectReference> annotations = loader.readReferenceArrayFromDictionary(pageDictionary, "Annots");
        auto it = std::find(annotations.begin(), annotations.end(), annotation);
        if (it != annotations.end() && it != annotations.begin())
        {
            annotations.erase(it);
            annotations.insert(annotations.begin(), annotation);

            factory.beginDictionary();
            factory.beginDictionaryItem("Annots");
            factory << annotations;
            factory.endDictionaryItem();
            factory.endDictionary();
            builder->mergeTo(page, factory.takeObject());
        }
    }

    return annotation;
}

bool PDFSpaces::renameSpace(PDFDocumentBuilder* builder, PDFObjectReference annotation, const QString& name)
{
    const PDFObjectStorage* storage = builder->getStorage();
    if (!isSpace(storage->getDictionaryFromObject(storage->getObjectByReference(annotation))))
    {
        return false;
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Contents");
    factory << name.simplified();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);
    return true;
}

int PDFSpaces::renameSpaces(PDFDocumentBuilder* builder, const PDFSpaceList& spaces, const QString& oldName, const QString& newName)
{
    int count = 0;
    for (const PDFSpace& space : spaces)
    {
        if (space.name == oldName && renameSpace(builder, space.annotation, newName))
        {
            ++count;
        }
    }
    return count;
}

}   // namespace pdf
