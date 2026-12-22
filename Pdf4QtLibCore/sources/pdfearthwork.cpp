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

#include "pdfearthwork.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfoperationcontrol.h"
#include "pdfexecutionpolicy.h"
#include "pdfutils.h"

#include "clipper2/clipper.h"

#include <QLocale>
#include <QRegularExpression>
#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace pdf
{

/// Geometry of the earthwork calculation
class PDFEarthworkHelper
{
public:
    PDFEarthworkHelper() = delete;

    /// Nearest point of the contour (the distance to it is returned)
    static PDFReal findNearestPoint(const QPointF& point, const PDFEarthworkSurfaceData::Contour& contour, QPointF& nearest)
    {
        PDFReal distance = std::numeric_limits<PDFReal>::infinity();
        forEachSegment(contour, [&](const QPointF& a, const QPointF& b)
        {
            const QPointF ab = b - a;
            const PDFReal lengthSquared = QPointF::dotProduct(ab, ab);
            const PDFReal t = lengthSquared > 0.0 ? qBound(0.0, QPointF::dotProduct(point - a, ab) / lengthSquared, 1.0) : 0.0;
            const QPointF candidate = a + t * ab;
            const PDFReal candidateDistance = std::hypot(point.x() - candidate.x(), point.y() - candidate.y());
            if (candidateDistance < distance)
            {
                distance = candidateDistance;
                nearest = candidate;
            }
        });
        return distance;
    }

    /// Returns true, if the line crosses the contour
    static bool isCrossing(const QPointF& p1, const QPointF& p2, const PDFEarthworkSurfaceData::Contour& contour)
    {
        auto side = [](const QPointF& a, const QPointF& b, const QPointF& c) { return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x()); };
        bool crossing = false;
        forEachSegment(contour, [&](const QPointF& a, const QPointF& b)
        {
            crossing = crossing || ((side(p1, p2, a) < 0.0) != (side(p1, p2, b) < 0.0) && (side(a, b, p1) < 0.0) != (side(a, b, p2) < 0.0));
        });
        return crossing;
    }

    template<typename Function>
    static void forEachSegment(const PDFEarthworkSurfaceData::Contour& contour, Function function)
    {
        const size_t count = contour.points.size();
        if (count == 1)
        {
            function(contour.points.front(), contour.points.front());
        }
        for (size_t i = 0; i + 1 < count; ++i)
        {
            function(contour.points[i], contour.points[i + 1]);
        }
        if (contour.closed && count > 2)
        {
            function(contour.points.back(), contour.points.front());
        }
    }

    /// Area of a polygon (absolute value)
    static PDFReal getArea(const QPolygonF& polygon)
    {
        PDFReal area = 0.0;
        for (qsizetype i = 0, count = polygon.size(); i < count; ++i)
        {
            const QPointF& a = polygon[i];
            const QPointF& b = polygon[(i + 1) % count];
            area += a.x() * b.y() - b.x() * a.y();
        }
        return std::abs(area) * 0.5;
    }

    /// Path of a polygon for Clipper2, always of the positive orientation, so the
    /// overlapping polygons are united by the non-zero fill rule
    static Clipper2Lib::PathD getPath(const QPolygonF& polygon)
    {
        Clipper2Lib::PathD path;
        path.reserve(size_t(polygon.size()));
        for (const QPointF& point : polygon)
        {
            path.emplace_back(point.x(), point.y());
        }
        if (!Clipper2Lib::IsPositive(path))
        {
            std::reverse(path.begin(), path.end());
        }
        return path;
    }

    /// Area of the cutouts inside of the area, overlapping cutouts are counted once
    static PDFReal getCutoutArea(const QPolygonF& area, const std::vector<QPolygonF>& cutouts)
    {
        if (cutouts.empty())
        {
            return 0.0;
        }

        try
        {
            Clipper2Lib::PathsD cutoutPaths;
            for (const QPolygonF& cutout : cutouts)
            {
                if (cutout.size() >= 3)
                {
                    cutoutPaths.push_back(getPath(cutout));
                }
            }
            const Clipper2Lib::PathsD paths = Clipper2Lib::Intersect(Clipper2Lib::PathsD{ getPath(area) }, cutoutPaths, Clipper2Lib::FillRule::NonZero, 6);
            return std::abs(Clipper2Lib::Area(paths));
        }
        catch (const Clipper2Lib::Clipper2Exception&)
        {
            // Coordinates out of the range - each cutout alone
            PDFReal cutoutArea = 0.0;
            for (const QPolygonF& cutout : cutouts)
            {
                cutoutArea += getArea(cutout.intersected(area));
            }
            return cutoutArea;
        }
    }

    /// Number of an elevation label: 102.5, 1,203.25 (thousands) or 102,5 (decimal comma)
    static bool parseLabelNumber(QString text, PDFReal& value)
    {
        const qsizetype comma = text.indexOf(QLatin1Char(','));
        if (comma >= 0)
        {
            if (text.size() - comma - 1 <= 2)
            {
                text[comma] = QLatin1Char('.');
            }
            else
            {
                text.remove(QLatin1Char(','));
            }
        }

        bool ok = false;
        value = text.toDouble(&ok);
        return ok && std::isfinite(value);
    }

    static QByteArray number(PDFReal value)
    {
        QByteArray text = QByteArray::number(value, 'f', 3);
        while (text.contains('.') && (text.endsWith('0') || text.endsWith('.')))
        {
            const bool dot = text.endsWith('.');
            text.chop(1);
            if (dot)
            {
                break;
            }
        }
        return text.isEmpty() || text == "-0" ? QByteArray("0") : text;
    }
};

PDFReal PDFEarthworkSurfaceData::getElevation(const QPointF& point) const
{
    if (flat)
    {
        return flatElevation;
    }

    if (contours.empty())
    {
        if (spots.empty())
        {
            return qQNaN();
        }

        // Inverse distance weighting of the spot elevations
        PDFReal weights = 0.0;
        PDFReal sum = 0.0;
        for (const Spot& spot : spots)
        {
            const QPointF difference = point - spot.point;
            const PDFReal distanceSquared = QPointF::dotProduct(difference, difference);
            if (distanceSquared < 1e-12)
            {
                return spot.elevation;
            }
            const PDFReal weight = 1.0 / distanceSquared;
            weights += weight;
            sum += weight * spot.elevation;
        }
        return sum / weights;
    }

    // Two nearest sources of different elevations (contours and spots)
    PDFReal nearestDistance = std::numeric_limits<PDFReal>::infinity();
    PDFReal nearestElevation = 0.0;
    struct Source
    {
        PDFReal distance = 0.0;
        PDFReal elevation = 0.0;
        QPointF nearest;
    };
    std::vector<Source> sources;
    sources.reserve(contours.size() + spots.size());
    for (const Contour& contour : contours)
    {
        Source source;
        source.elevation = contour.elevation;
        source.distance = PDFEarthworkHelper::findNearestPoint(point, contour, source.nearest);
        sources.push_back(source);
    }
    for (const Spot& spot : spots)
    {
        const QPointF difference = point - spot.point;
        sources.push_back(Source{ std::hypot(difference.x(), difference.y()), spot.elevation, spot.point });
    }
    for (const Source& source : sources)
    {
        if (source.distance < nearestDistance)
        {
            nearestDistance = source.distance;
            nearestElevation = source.elevation;
        }
    }
    if (nearestDistance < 1e-9)
    {
        return nearestElevation;
    }

    // A source behind a contour of the nearest elevation says nothing about this side of the
    // contour: a hilltop inside of the highest contour does not descend to the lower ones again
    auto isHidden = [&](const Source& source)
    {
        return std::any_of(contours.cbegin(), contours.cend(), [&](const Contour& contour)
        {
            return contour.elevation == nearestElevation && PDFEarthworkHelper::isCrossing(point, source.nearest, contour);
        });
    };

    std::sort(sources.begin(), sources.end(), [](const Source& left, const Source& right) { return left.distance < right.distance; });
    for (const Source& source : sources)
    {
        if (source.elevation != nearestElevation && std::isfinite(source.distance) && !isHidden(source))
        {
            return (nearestElevation * source.distance + source.elevation * nearestDistance) / (nearestDistance + source.distance);
        }
    }
    return nearestElevation;
}

QJsonObject PDFEarthworkSettings::toJson() const
{
    QJsonObject object;
    object["grid"] = gridSpacing;
    object["strip"] = stripDepth;
    object["shrink"] = shrinkPercent;
    object["swell"] = swellPercent;
    object["pad"] = usePad;
    object["padElevation"] = padElevation;
    return object;
}

PDFEarthworkSettings PDFEarthworkSettings::fromJson(const QJsonObject& object)
{
    PDFEarthworkSettings settings;
    settings.gridSpacing = object["grid"].toDouble(settings.gridSpacing);
    if (!(settings.gridSpacing > 0.0))
    {
        settings.gridSpacing = PDFEarthworkSettings().gridSpacing;
    }
    settings.stripDepth = qMax(0.0, object["strip"].toDouble(settings.stripDepth));
    settings.shrinkPercent = qBound(-50.0, object["shrink"].toDouble(settings.shrinkPercent), 100.0);
    settings.swellPercent = qBound(-50.0, object["swell"].toDouble(settings.swellPercent), 100.0);
    settings.usePad = object["pad"].toBool(settings.usePad);
    settings.padElevation = object["padElevation"].toDouble(settings.padElevation);
    return settings;
}

PDFEarthworkResult PDFEarthwork::calculate(const QPolygonF& area,
                                           const std::vector<QPolygonF>& cutouts,
                                           const PDFEarthworkSurfaceData& existing,
                                           const PDFEarthworkSurfaceData& proposed,
                                           const PDFEarthworkSettings& settings,
                                           PDFReal realPerPageUnit,
                                           const PDFOperationControl* operationControl)
{
    PDFEarthworkResult result;
    if (area.size() < 3 || PDFEarthworkHelper::getArea(area) <= 0.0)
    {
        result.errorMessage = QCoreApplication::translate("pdf::PDFEarthwork", "Select a closed area of the site.");
        return result;
    }
    if (existing.isEmpty())
    {
        result.errorMessage = QCoreApplication::translate("pdf::PDFEarthwork", "The existing surface has no contours or spot elevations.");
        return result;
    }
    if (proposed.isEmpty())
    {
        result.errorMessage = QCoreApplication::translate("pdf::PDFEarthwork", "The proposed surface has no contours, spot elevations or pad elevation.");
        return result;
    }
    if (!(realPerPageUnit > 0.0) || !(settings.gridSpacing > 0.0))
    {
        result.errorMessage = QCoreApplication::translate("pdf::PDFEarthwork", "The scale of the sheet is not known.");
        return result;
    }

    // Exact area of the site in the page space
    const PDFReal pageArea = qMax(PDFEarthworkHelper::getArea(area) - PDFEarthworkHelper::getCutoutArea(area, cutouts), 0.0);

    // Grid of the bounding rectangle, enlarged when there would be too many cells
    const QRectF bounds = area.boundingRect();
    PDFReal cellSize = settings.gridSpacing / realPerPageUnit;
    while ((bounds.width() / cellSize) * (bounds.height() / cellSize) > MAX_CELLS)
    {
        cellSize *= 1.25;
    }
    const int columns = qMax(1, int(std::ceil(bounds.width() / cellSize)));
    const int rows = qMax(1, int(std::ceil(bounds.height() / cellSize)));
    result.gridSpacing = cellSize * realPerPageUnit;

    std::vector<std::vector<PDFEarthworkResult::Cell>> rowCells(rows);
    std::vector<int> rowIndices(rows);
    std::iota(rowIndices.begin(), rowIndices.end(), 0);
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, rowIndices.begin(), rowIndices.end(), [&](int row)
    {
        if (operationControl && operationControl->isOperationCancelled())
        {
            return;
        }

        for (int column = 0; column < columns; ++column)
        {
            const QRectF cellRect(bounds.left() + column * cellSize, bounds.top() + row * cellSize, cellSize, cellSize);
            const QPointF center = cellRect.center();
            if (!area.containsPoint(center, Qt::OddEvenFill))
            {
                continue;
            }
            if (std::any_of(cutouts.cbegin(), cutouts.cend(), [&center](const QPolygonF& cutout) { return cutout.containsPoint(center, Qt::OddEvenFill); }))
            {
                continue;
            }

            const PDFReal existingElevation = existing.getElevation(center) - settings.stripDepth;
            const PDFReal proposedElevation = proposed.getElevation(center);
            if (!std::isfinite(existingElevation) || !std::isfinite(proposedElevation))
            {
                continue;
            }
            rowCells[row].push_back(PDFEarthworkResult::Cell{ cellRect, proposedElevation - existingElevation });
        }
    });

    if (operationControl && operationControl->isOperationCancelled())
    {
        result.errorMessage = QCoreApplication::translate("pdf::PDFEarthwork", "The calculation was cancelled.");
        return result;
    }

    for (std::vector<PDFEarthworkResult::Cell>& cells : rowCells)
    {
        result.cells.insert(result.cells.end(), cells.begin(), cells.end());
    }

    // Areas of the cells scaled to the exact area of the site (cells at the boundary
    // are counted by their centers)
    const PDFReal realArea = pageArea * realPerPageUnit * realPerPageUnit;
    result.area = realArea;
    if (result.cells.empty())
    {
        if (realArea > 0.0)
        {
            // Area smaller than a cell - the elevations at its center
            const QPointF center = area.boundingRect().center();
            const PDFReal depth = proposed.getElevation(center) - (existing.getElevation(center) - settings.stripDepth);
            result.cells.push_back(PDFEarthworkResult::Cell{ area.boundingRect(), std::isfinite(depth) ? depth : 0.0 });
        }
        else
        {
            result.errorMessage = QCoreApplication::translate("pdf::PDFEarthwork", "The area of the site is empty.");
            return result;
        }
    }

    const PDFReal cellArea = realArea / PDFReal(result.cells.size());
    for (const PDFEarthworkResult::Cell& cell : result.cells)
    {
        if (cell.depth > 0.0)
        {
            result.fillVolume += cell.depth * cellArea;
            result.fillArea += cellArea;
            result.maxFill = qMax(result.maxFill, cell.depth);
        }
        else if (cell.depth < 0.0)
        {
            result.cutVolume -= cell.depth * cellArea;
            result.cutArea += cellArea;
            result.maxCut = qMax(result.maxCut, -cell.depth);
        }
    }

    result.stripVolume = realArea * settings.stripDepth;
    result.adjustedFillVolume = result.fillVolume * (1.0 + settings.shrinkPercent / 100.0);
    result.netVolume = result.cutVolume - result.adjustedFillVolume;
    result.haulVolume = result.netVolume > 0.0 ? result.netVolume * (1.0 + settings.swellPercent / 100.0) : 0.0;
    return result;
}

bool PDFEarthwork::readElevation(const PDFObjectStorage* storage, const PDFDictionary* annotation, PDFEarthworkSurface& surface, PDFReal& elevation)
{
    surface = PDFEarthworkSurface::None;
    elevation = 0.0;
    if (!storage || !annotation)
    {
        return false;
    }

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(annotation->get(ELEVATION_KEY));
    if (!dictionary)
    {
        return false;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const QByteArray name = loader.readNameFromDictionary(dictionary, "S");
    if (name == "Existing")
    {
        surface = PDFEarthworkSurface::Existing;
    }
    else if (name == "Proposed")
    {
        surface = PDFEarthworkSurface::Proposed;
    }
    elevation = loader.readNumberFromDictionary(dictionary, "Z", qQNaN());
    if (surface == PDFEarthworkSurface::None || !std::isfinite(elevation))
    {
        surface = PDFEarthworkSurface::None;
        elevation = 0.0;
        return false;
    }
    return true;
}

void PDFEarthwork::writeElevation(PDFDocumentBuilder* builder, PDFObjectReference annotation, PDFEarthworkSurface surface, PDFReal elevation)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(ELEVATION_KEY);
    factory << PDFObject();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());

    if (surface == PDFEarthworkSurface::None)
    {
        return;
    }

    factory.beginDictionary();
    factory.beginDictionaryItem(ELEVATION_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << WrapName(surface == PDFEarthworkSurface::Existing ? "Existing" : "Proposed");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Z");
    factory << elevation;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
}

bool PDFEarthwork::guessElevation(const QString& text, PDFEarthworkSurface& surface, PDFReal& elevation)
{
    surface = PDFEarthworkSurface::None;
    elevation = 0.0;

    // Abbreviations written with dots (T.C. 98.6, F.G. 103)
    QString label = text.simplified();
    static const QRegularExpression dottedExpression(QStringLiteral("(?<![A-Za-z])(?:[A-Z]\\.){2,}"));
    for (QRegularExpressionMatch match = dottedExpression.match(label); match.hasMatch(); match = dottedExpression.match(label, match.capturedStart() + 1))
    {
        label.replace(match.capturedStart(), match.capturedLength(), match.captured().remove(QLatin1Char('.')) + QLatin1Char(' '));
    }

    // A number, which is not a part of a longer number, of a list of numbers or a percentage,
    // and its unit
    const QString number = QStringLiteral("(-?(?:\\d{1,2},\\d{3}(?:\\.\\d+)?|\\d+,\\d{1,2}|\\d+(?:\\.\\d+)?))(?![\\d%]|[.,]\\d)");
    const QString unit = QStringLiteral("(?:\\s?(?:(?:ft|feet|foot|m)(?![A-Za-z])|['\\x{2032}])\\.?)?");

    // Abbreviations of the grades are labels also with other words around them, common words
    // (existing, new...) only when the number ends the text, so "Existing 3 poles to remain"
    // is no elevation. Proposed: finished grade / floor / surface, top of curb / wall, flow line, pad
    const QString proposedAbbreviations = QStringLiteral("FG|FGL|FFE|FF|FS|TC|TOC|TW|BW|BC|FL");
    const QString existingAbbreviations = QStringLiteral("EG|EGL|OG|NG|EL|ELEV");
    const QString proposedWords = QStringLiteral("PAD|PROP|PROPOSED|DESIGN|FINISH|FINISHED|NEW");
    const QString existingWords = QStringLiteral("EX|EXIST|EXISTING|ELEVATION|CONTOUR|SPOT|GRADE|GROUND|TOPO");
    static const QRegularExpression proposedExpression(QStringLiteral("^(?:%1|%2)$").arg(proposedAbbreviations, proposedWords), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression existingFeatureExpression(QStringLiteral("\\b(?:EX|EXG|EXIST|EXISTING)\\.?\\s+$"), QRegularExpression::CaseInsensitiveOption);

    // The proposed grade wins, when both grades are written (EG 100.0 FG 102.5),
    // a feature marked as existing (EX TC 98.25) is an existing grade
    QString numberText;
    auto addLabel = [&](const QString& keyword, const QString& keywordNumber, qsizetype position)
    {
        const bool isProposed = proposedExpression.match(keyword).hasMatch() && !label.left(position).contains(existingFeatureExpression);
        if (numberText.isEmpty() || (isProposed && surface != PDFEarthworkSurface::Proposed))
        {
            numberText = keywordNumber;
            surface = isProposed ? PDFEarthworkSurface::Proposed : PDFEarthworkSurface::Existing;
        }
    };

    // 98.60TC, 103.25 FG; also more of them (103.25 FG 101.5 EG), when the text starts by the number
    static const QRegularExpression numberKeywordExpression(QStringLiteral("(?<![\\w.,])%1%2\\s*(%3|%4)\\b").arg(number, unit, proposedAbbreviations, existingAbbreviations),
                                                            QRegularExpression::CaseInsensitiveOption);
    auto addNumbersBeforeKeywords = [&]()
    {
        for (QRegularExpressionMatchIterator it = numberKeywordExpression.globalMatch(label); it.hasNext();)
        {
            const QRegularExpressionMatch match = it.next();
            addLabel(match.captured(2), match.captured(1), match.capturedStart());
        }
    };
    if (numberKeywordExpression.match(label).capturedStart() == 0)
    {
        addNumbersBeforeKeywords();
    }

    if (numberText.isEmpty())
    {
        // EG 102.5, FG=103, EG-101, TC101.5, Pad -3, Contour 100
        static const QRegularExpression keywordNumberExpression(QStringLiteral("\\b(?:(%1|%2)|(%3|%4))(?![A-Za-z])(?:-(?=\\d))?([\\s.:=@]*)%5%6")
                                                                .arg(proposedAbbreviations, existingAbbreviations, proposedWords, existingWords, number, unit),
                                                                QRegularExpression::CaseInsensitiveOption);
        for (QRegularExpressionMatchIterator it = keywordNumberExpression.globalMatch(label); it.hasNext();)
        {
            const QRegularExpressionMatch match = it.next();
            const bool isAbbreviation = !match.captured(1).isEmpty();
            const QString keyword = isAbbreviation ? match.captured(1) : match.captured(2);
            const QString keywordNumber = match.captured(4);
            if (match.capturedStart(4) == match.capturedStart() + keyword.size() && !keywordNumber.contains(QLatin1Char('.')) && keywordNumber.size() < 3)
            {
                // A tag (FL1, EL2) is not an elevation
                continue;
            }
            if (isAbbreviation || QStringView(label).mid(match.capturedEnd()).trimmed().isEmpty())
            {
                addLabel(keyword, keywordNumber, match.capturedStart());
            }
        }
    }

    if (numberText.isEmpty())
    {
        addNumbersBeforeKeywords();
    }

    if (numberText.isEmpty())
    {
        // The text is only a number: 845, 102.5ft
        static const QRegularExpression numberOnlyExpression(QStringLiteral("^%1%2$").arg(number, unit), QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch match = numberOnlyExpression.match(label);
        if (match.hasMatch())
        {
            numberText = match.captured(1);
            surface = PDFEarthworkSurface::Existing;
        }
    }

    if (numberText.isEmpty() || !PDFEarthworkHelper::parseLabelNumber(numberText, elevation))
    {
        surface = PDFEarthworkSurface::None;
        elevation = 0.0;
        return false;
    }

    return true;
}

void PDFEarthwork::writeCalculation(PDFDocumentBuilder* builder, PDFObjectReference area, const PDFEarthworkSettings& settings,
                                    const PDFEarthworkResult& result, const QString& unit)
{
    auto createCalculation = [&settings, &result, &unit](const PDFObject* time)
    {
        PDFObjectFactory factory;
        auto addNumber = [&factory](const char* key, PDFReal value)
        {
            factory.beginDictionaryItem(key);
            factory << value;
            factory.endDictionaryItem();
        };

        factory.beginDictionary();
        addNumber("Grid", settings.gridSpacing);
        addNumber("Strip", settings.stripDepth);
        addNumber("Shrink", settings.shrinkPercent);
        addNumber("Swell", settings.swellPercent);
        if (settings.usePad)
        {
            addNumber("Pad", settings.padElevation);
        }
        addNumber("Area", result.area);
        addNumber("Cut", result.cutVolume);
        addNumber("Fill", result.fillVolume);
        addNumber("StripVolume", result.stripVolume);
        addNumber("AdjustedFill", result.adjustedFillVolume);
        addNumber("Net", result.netVolume);
        factory.beginDictionaryItem("Unit");
        factory << unit;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("M");
        if (time)
        {
            factory << *time;
        }
        else
        {
            factory << WrapCurrentDateTime();
        }
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    };

    // The same calculation keeps its time, so a calculation repeated without a change
    // does not change the document
    PDFObject calculation;
    if (const PDFDictionary* areaDictionary = builder->getDictionaryFromObject(builder->getObjectByReference(area)))
    {
        const PDFObject oldCalculation = builder->getObject(areaDictionary->get(EARTHWORK_KEY));
        if (oldCalculation.isDictionary() && oldCalculation.getDictionary()->hasKey("M"))
        {
            const PDFObject oldTime = oldCalculation.getDictionary()->get("M");
            calculation = createCalculation(&oldTime);
            if (calculation != oldCalculation)
            {
                calculation = PDFObject();
            }
        }
    }
    if (calculation.isNull())
    {
        calculation = createCalculation(nullptr);
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(EARTHWORK_KEY);
    factory << PDFObject();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(area, factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem(EARTHWORK_KEY);
    factory << calculation;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(area, factory.takeObject());
}

PDFEarthworkSettings PDFEarthwork::readSettings(const PDFObjectStorage* storage, const PDFDictionary* area)
{
    PDFEarthworkSettings settings;
    const PDFDictionary* dictionary = (storage && area) ? storage->getDictionaryFromObject(area->get(EARTHWORK_KEY)) : nullptr;
    if (!dictionary)
    {
        return settings;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    QJsonObject object;
    object["grid"] = loader.readNumberFromDictionary(dictionary, "Grid", settings.gridSpacing);
    object["strip"] = loader.readNumberFromDictionary(dictionary, "Strip", settings.stripDepth);
    object["shrink"] = loader.readNumberFromDictionary(dictionary, "Shrink", settings.shrinkPercent);
    object["swell"] = loader.readNumberFromDictionary(dictionary, "Swell", settings.swellPercent);
    const PDFReal pad = loader.readNumberFromDictionary(dictionary, "Pad", qQNaN());
    object["pad"] = std::isfinite(pad);
    object["padElevation"] = std::isfinite(pad) ? pad : 0.0;
    return PDFEarthworkSettings::fromJson(object);
}

QColor PDFEarthwork::getDepthColor(PDFReal depth, PDFReal range)
{
    if (!(range > 0.0))
    {
        range = 1.0;
    }

    // Steps of the scale, so the map is made of few colors
    constexpr int STEPS = 6;
    const PDFReal ratio = qBound(-1.0, depth / range, 1.0);
    const int step = int(std::ceil(std::abs(ratio) * STEPS - 1e-9));
    if (step == 0)
    {
        return QColor(Qt::white);
    }

    const PDFReal strength = PDFReal(step) / STEPS;
    const int fade = int(std::round(255.0 * (1.0 - strength * 0.85)));
    return ratio < 0.0 ? QColor(230, fade, fade) : QColor(fade, 200, fade);
}

PDFObjectReference PDFEarthwork::createMap(PDFDocumentBuilder* builder, const PDFDocument* document, PDFInteger pageIndex,
                                           PDFObjectReference area, const PDFEarthworkResult& result, const QString& summary)
{
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount() || result.cells.empty())
    {
        return PDFObjectReference();
    }

    const PDFPage* page = catalog->getPage(pageIndex);
    const PDFObjectReference pageReference = page->getPageReference();

    // The earlier map of the area is replaced
    PDFDocumentDataLoaderDecorator loader(document);
    removeMaps(builder, document, pageIndex, area);

    QRectF bounds;
    for (const PDFEarthworkResult::Cell& cell : result.cells)
    {
        bounds = bounds.united(cell.rect);
    }

    // Cells of one row and one color are joined into one rectangle
    const PDFReal range = qMax(result.maxCut, result.maxFill);
    std::vector<PDFEarthworkResult::Cell> cells = result.cells;
    std::sort(cells.begin(), cells.end(), [](const PDFEarthworkResult::Cell& left, const PDFEarthworkResult::Cell& right)
    {
        return std::make_pair(left.rect.top(), left.rect.left()) < std::make_pair(right.rect.top(), right.rect.left());
    });

    QByteArray content = "/G0 gs\n";
    QRgb currentColor = 0;
    bool hasColor = false;
    for (size_t i = 0; i < cells.size();)
    {
        const QColor color = getDepthColor(cells[i].depth, range);
        QRectF rect = cells[i].rect;
        size_t next = i + 1;
        while (next < cells.size() && qFuzzyCompare(cells[next].rect.top(), rect.top()) &&
               std::abs(cells[next].rect.left() - rect.right()) < rect.height() * 1e-6 &&
               getDepthColor(cells[next].depth, range) == color)
        {
            rect.setRight(cells[next].rect.right());
            ++next;
        }

        if (!hasColor || currentColor != color.rgb())
        {
            content += PDFEarthworkHelper::number(color.redF()) + " " + PDFEarthworkHelper::number(color.greenF()) + " " +
                       PDFEarthworkHelper::number(color.blueF()) + " rg\n";
            currentColor = color.rgb();
            hasColor = true;
        }
        content += PDFEarthworkHelper::number(rect.left()) + " " + PDFEarthworkHelper::number(rect.top()) + " " +
                   PDFEarthworkHelper::number(rect.width()) + " " + PDFEarthworkHelper::number(rect.height()) + " re f\n";
        i = next;
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("XObject");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Form");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("BBox");
    factory << bounds;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Resources");
    factory.beginDictionary();
    factory.beginDictionaryItem("ExtGState");
    factory.beginDictionary();
    factory.beginDictionaryItem("G0");
    factory.beginDictionary();
    factory.beginDictionaryItem("ca");
    factory << PDFReal(0.45);
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Length");
    factory << PDFInteger(content.size());
    factory.endDictionaryItem();
    factory.endDictionary();
    PDFObject formDictionaryObject = factory.takeObject();
    const PDFDictionary* formDictionary = formDictionaryObject.getDictionary();
    const PDFObjectReference form = builder->addObject(PDFObject::createStream(PDFStream(PDFDictionaryBuilder(*formDictionary), QByteArray(content))));

    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Annot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Stamp");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << pageReference;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << WrapName("PDF4QT_CutFillMap");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subj");
    factory << QCoreApplication::translate("pdf::PDFEarthwork", "Cut/Fill Map");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Contents");
    factory << summary;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("T");
    factory << PDFAuthorSettings::getAuthorName();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("CreationDate");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("F");
    factory << PDFInteger(4); // Print
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << bounds;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("AP");
    factory.beginDictionary();
    factory.beginDictionaryItem("N");
    factory << form;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem(MAP_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("Area");
    factory << area;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObjectReference annotation = builder->addObject(factory.takeObject());

    // The map is placed under the other markups (first in the annotations of the page)
    std::vector<PDFObjectReference> annotations = { annotation };
    for (const PDFObjectReference& reference : page->getAnnotations())
    {
        if (document->getStorage().getObject(reference).isNull())
        {
            continue;
        }
        const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(reference));
        const PDFDictionary* mapDictionary = dictionary ? document->getDictionaryFromObject(dictionary->get(MAP_KEY)) : nullptr;
        if (!(mapDictionary && loader.readReferenceFromDictionary(mapDictionary, "Area") == area))
        {
            annotations.push_back(reference);
        }
    }

    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory << annotations;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(pageReference, factory.takeObject());
    return annotation;
}

bool PDFEarthwork::removeMaps(PDFDocumentBuilder* builder, const PDFDocument* document, PDFInteger pageIndex, PDFObjectReference area)
{
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return false;
    }

    bool removed = false;
    const PDFPage* page = catalog->getPage(pageIndex);
    PDFDocumentDataLoaderDecorator loader(document);
    for (const PDFObjectReference& annotation : page->getAnnotations())
    {
        const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotation));
        const PDFDictionary* mapDictionary = dictionary ? document->getDictionaryFromObject(dictionary->get(MAP_KEY)) : nullptr;
        if (mapDictionary && loader.readReferenceFromDictionary(mapDictionary, "Area") == area)
        {
            builder->removeAnnotation(page->getPageReference(), annotation);
            removed = true;
        }
    }
    return removed;
}

PDFReal PDFEarthwork::convertVolume(PDFReal volume, const QString& unit, QString* volumeUnit)
{
    const QString key = unit.trimmed().toLower();
    QString resultUnit;
    PDFReal result = volume;
    if (key == QLatin1String("ft") || key == QLatin1String("'") || key == QLatin1String("feet"))
    {
        result = volume / 27.0;
        resultUnit = QCoreApplication::translate("pdf::PDFEarthwork", "CY");
    }
    else if (key == QLatin1String("in") || key == QLatin1String("\""))
    {
        result = volume / 46656.0;
        resultUnit = QCoreApplication::translate("pdf::PDFEarthwork", "CY");
    }
    else if (key == QLatin1String("yd"))
    {
        resultUnit = QCoreApplication::translate("pdf::PDFEarthwork", "CY");
    }
    else if (key == QLatin1String("m"))
    {
        resultUnit = QStringLiteral("m³");
    }
    else if (key == QLatin1String("cm"))
    {
        result = volume / 1e6;
        resultUnit = QStringLiteral("m³");
    }
    else if (key == QLatin1String("mm"))
    {
        result = volume / 1e9;
        resultUnit = QStringLiteral("m³");
    }
    else
    {
        resultUnit = unit + QStringLiteral("³");
    }

    if (volumeUnit)
    {
        *volumeUnit = resultUnit;
    }
    return result;
}

QString PDFEarthwork::getSummary(const PDFEarthworkResult& result, const QString& unit)
{
    QString volumeUnit;
    QLocale locale;
    auto format = [&](PDFReal volume)
    {
        return QStringLiteral("%1 %2").arg(locale.toString(convertVolume(volume, unit, &volumeUnit), 'f', 0), volumeUnit);
    };

    QString text = QCoreApplication::translate("pdf::PDFEarthwork", "Cut %1, Fill %2").arg(format(result.cutVolume), format(result.fillVolume));
    if (result.stripVolume > 0.0)
    {
        text += QCoreApplication::translate("pdf::PDFEarthwork", ", Strip %1").arg(format(result.stripVolume));
    }
    if (result.netVolume >= 0.0)
    {
        text += QCoreApplication::translate("pdf::PDFEarthwork", ", Net %1 export").arg(format(result.netVolume));
    }
    else
    {
        text += QCoreApplication::translate("pdf::PDFEarthwork", ", Net %1 import").arg(format(-result.netVolume));
    }
    return text;
}

QString PDFEarthwork::getSurfaceName(PDFEarthworkSurface surface)
{
    switch (surface)
    {
        case PDFEarthworkSurface::Existing:
            return QCoreApplication::translate("pdf::PDFEarthwork", "Existing");
        case PDFEarthworkSurface::Proposed:
            return QCoreApplication::translate("pdf::PDFEarthwork", "Proposed");
        default:
            return QCoreApplication::translate("pdf::PDFEarthwork", "Not used");
    }
}

}   // namespace pdf
