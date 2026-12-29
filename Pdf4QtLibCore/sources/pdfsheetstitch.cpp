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

#include "pdfsheetstitch.h"
#include "pdfsheetlinks.h"
#include "pdfredact.h"
#include "pdfmeasure.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdfdocumentbuilder.h"
#include "pdfstreamfilters.h"
#include "pdftextlayout.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfmarkupslist.h"
#include "pdfmarkupcolumns.h"
#include "pdftakeoffruns.h"

#include <QPainterPath>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <numeric>
#include <set>

namespace pdf
{

/// Helper functions of the stitching of the sheets
class PDFSheetStitchHelper
{
public:
    PDFSheetStitchHelper() = delete;

    /// Finds the current pages of the sheets in the source document, whose pages could be moved,
    /// inserted or deleted after the sheets were stitched. Throws PDFException, if a sheet is
    /// not found, so the markups are never written to another sheet.
    static void updateSheetPages(PDFSheetStitchInfo& info, const PDFDocument* sourceDocument)
    {
        const PDFCatalog* catalog = sourceDocument->getCatalog();
        const PDFInteger pageCount = PDFInteger(catalog->getPageCount());
        const QStringList sheetNames = PDFMarkupsList::getSheetNames(sourceDocument);
        const bool isSameSource = info.sourcePageCount > 0 && info.sourceId == getDocumentId(sourceDocument);

        // Pages of the sheets by their page objects, which keep their numbers, when the pages
        // are organized. If none of them is found, then the objects of the document were
        // numbered again (an optimized copy), and nothing is known about a missing page.
        std::map<PDFInteger, PDFInteger> pageIndices;
        for (PDFInteger i = 0; isSameSource && i < pageCount; ++i)
        {
            pageIndices[catalog->getPage(size_t(i))->getPageReference().objectNumber] = i;
        }
        const bool isAnyPageFound = std::any_of(info.sheets.cbegin(), info.sheets.cend(), [&pageIndices](const PDFSheetStitchSource& sheet) { return pageIndices.count(sheet.pageObject) > 0; });

        std::set<PDFInteger> usedPages;
        for (PDFSheetStitchSource& sheet : info.sheets)
        {
            PDFInteger pageIndex = -1;

            // Stitched pages of the older versions have just the name of the sheet
            const QString& name = info.sourcePageCount > 0 ? sheet.sheetName : sheet.name;
            if (!name.isEmpty() && sheetNames.count(name) == 1)
            {
                pageIndex = sheetNames.indexOf(name);
            }

            bool isDeleted = false;
            if (pageIndex == -1 && isSameSource)
            {
                const auto it = pageIndices.find(sheet.pageObject);
                if (it != pageIndices.cend())
                {
                    pageIndex = it->second;
                }
                isDeleted = pageIndex == -1 && (isAnyPageFound || pageCount != info.sourcePageCount);
            }

            if (pageIndex == -1 && !isDeleted && sheet.pageIndex < pageCount)
            {
                // A page of another name is another sheet
                const QString& currentName = sheetNames[qsizetype(sheet.pageIndex)];
                if (sheet.sheetName.isEmpty() || currentName == sheet.sheetName || currentName == getDefaultSheetName(sheet.pageIndex))
                {
                    pageIndex = sheet.pageIndex;
                }
            }

            if (pageIndex == -1 || !usedPages.insert(pageIndex).second)
            {
                throw PDFException(PDFTranslationContext::tr("Sheet %1 (page %2) is not in the document with the sheets.").arg(sheet.name).arg(sheet.pageIndex + 1));
            }
            sheet.pageIndex = pageIndex;
        }
    }

    /// Returns the permanent identifier of the document as a text
    static QString getDocumentId(const PDFDocument* document)
    {
        return QString::fromLatin1(document->getIdPart(0).toHex());
    }

    /// Returns the name of a page without an own name (see PDFMarkupsList::getSheetNames)
    static QString getDefaultSheetName(PDFInteger pageIndex)
    {
        return PDFTranslationContext::tr("Page %1").arg(pageIndex + 1);
    }

    /// Interval of a collinear segment: offset from the line and the interval along it
    struct Item
    {
        PDFReal offset = 0.0;
        PDFReal start = 0.0;
        PDFReal end = 0.0;
        PDFReal startOffset = 0.0;  ///< Offset at the start of the interval
        PDFReal endOffset = 0.0;    ///< Offset at the end of the interval
    };

    /// Run of collinear segments (dashes joined over the gaps)
    struct Run
    {
        PDFReal start = 0.0;
        PDFReal end = 0.0;
        PDFReal covered = 0.0;  ///< Length really covered by the segments (gaps and the note not counted)
        PDFReal total = 0.0;    ///< Total length of the segments (both edges of the dashes drawn as rectangles)
        PDFReal offset = 0.0;   ///< Offset of the run from the line (weighted by the lengths)
    };

    static constexpr PDFReal PARALLEL_SINE = 0.035;     ///< About 2 degrees
    static constexpr PDFReal CROSSING_SINE = 0.26;      ///< About 15 degrees
    static constexpr PDFReal OFFSET_TOLERANCE = 2.5;    ///< Dashes drawn as filled rectangles have two edges
    static constexpr PDFReal MARGIN = 36.0;             ///< Margin of the stitched page

    static PDFReal dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
    static PDFReal cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
    static PDFReal length(QPointF a) { return std::hypot(a.x(), a.y()); }

    static QPointF normalized(QPointF a)
    {
        const PDFReal l = length(a);
        return l > 0.0 ? a / l : QPointF();
    }

    static QPointF getUnitDirection(const QLineF& line) { return normalized(line.p2() - line.p1()); }

    /// Returns the area of a polygon (absolute value)
    static PDFReal getArea(const QPolygonF& polygon)
    {
        PDFReal area = 0.0;
        const qsizetype count = polygon.size();
        for (qsizetype i = 0; i < count; ++i)
        {
            area += cross(polygon[i], polygon[(i + 1) % count]);
        }
        return std::abs(area) * 0.5;
    }

    /// Returns the centroid of a polygon (average of its vertices for degenerate polygons)
    static QPointF getCentroid(const QPolygonF& polygon)
    {
        const qsizetype count = polygon.size();
        if (count == 0)
        {
            return QPointF();
        }

        PDFReal area = 0.0;
        QPointF centroid;
        for (qsizetype i = 0; i < count; ++i)
        {
            const QPointF a = polygon[i];
            const QPointF b = polygon[(i + 1) % count];
            const PDFReal c = cross(a, b);
            area += c;
            centroid += (a + b) * c;
        }

        if (std::abs(area) < 1e-9)
        {
            QPointF average;
            for (const QPointF& point : polygon)
            {
                average += point;
            }
            return average / PDFReal(count);
        }

        return centroid / (3.0 * area);
    }

    /// Clips the polygon by the half plane of the points with nonnegative signed distance
    static QPolygonF clipByHalfPlane(const QPolygonF& polygon, QPointF origin, QPointF normal)
    {
        QPolygonF result;
        const qsizetype count = polygon.size();
        for (qsizetype i = 0; i < count; ++i)
        {
            const QPointF a = polygon[i];
            const QPointF b = polygon[(i + 1) % count];
            const PDFReal da = dot(a - origin, normal);
            const PDFReal db = dot(b - origin, normal);

            if (da >= 0.0)
            {
                result << a;
            }
            if ((da > 0.0 && db < 0.0) || (da < 0.0 && db > 0.0))
            {
                const PDFReal t = da / (da - db);
                result << a + (b - a) * t;
            }
        }
        return result;
    }

    /// Joins the intervals of the items into runs over gaps not larger than \p gap.
    /// The interval of the note (\p noteStart, \p noteEnd) is a part of the line, if valid.
    static std::vector<Run> getRuns(std::vector<Item> items, PDFReal gap, PDFReal noteStart, PDFReal noteEnd)
    {
        std::vector<Run> runs;
        const bool hasNote = noteEnd > noteStart;

        if (hasNote)
        {
            items.push_back(Item{ qQNaN(), noteStart, noteEnd, 0.0, 0.0 });
        }

        std::sort(items.begin(), items.end(), [](const Item& l, const Item& r) { return l.start < r.start; });

        PDFReal coveredEnd = -std::numeric_limits<PDFReal>::infinity();
        PDFReal offsetSum = 0.0;
        PDFReal weightSum = 0.0;
        for (const Item& item : items)
        {
            const bool isNote = std::isnan(item.offset);
            if (runs.empty() || item.start > runs.back().end + gap)
            {
                if (!runs.empty())
                {
                    runs.back().offset = weightSum > 0.0 ? offsetSum / weightSum : 0.0;
                }
                runs.push_back(Run{ item.start, item.end, 0.0, 0.0, 0.0 });
                coveredEnd = item.start;
                offsetSum = 0.0;
                weightSum = 0.0;
            }

            Run& run = runs.back();
            run.end = qMax(run.end, item.end);
            if (!isNote)
            {
                const PDFReal from = qMax(coveredEnd, item.start);
                if (item.end > from)
                {
                    run.covered += item.end - from;
                }
                const PDFReal weight = item.end - item.start;
                offsetSum += item.offset * weight;
                weightSum += weight;
                run.total += weight;
            }
            coveredEnd = qMax(coveredEnd, item.end);
        }

        if (!runs.empty())
        {
            runs.back().offset = weightSum > 0.0 ? offsetSum / weightSum : 0.0;
        }

        return runs;
    }

    /// Finds the longest run of the segments parallel to the direction, which lies within
    /// the band around the line through the center and which passes the interval [from, to]
    /// (the note). Returns the line of the run.
    static std::optional<QLineF> findRun(const PDFSheetStitchGeometry& geometry,
                                         QPointF center,
                                         QPointF direction,
                                         PDFReal band,
                                         PDFReal gap,
                                         PDFReal from,
                                         PDFReal to,
                                         PDFReal noteHalfHeight,
                                         PDFReal minimalCoveredLength)
    {
        const QPointF normal(-direction.y(), direction.x());

        std::vector<Item> items;
        for (const PDFSheetStitchGeometry::Segment& segment : geometry.getSegments())
        {
            const QPointF p1 = segment.p1();
            const QPointF p2 = segment.p2();
            const QPointF vector = p2 - p1;
            const PDFReal segmentLength = length(vector);
            if (segmentLength < 0.3)
            {
                continue;
            }

            if (std::abs(cross(vector, direction)) > PARALLEL_SINE * segmentLength)
            {
                continue;
            }

            const PDFReal o1 = dot(p1 - center, normal);
            const PDFReal o2 = dot(p2 - center, normal);
            const PDFReal offset = (o1 + o2) * 0.5;
            if (std::abs(offset) > band + OFFSET_TOLERANCE)
            {
                continue;
            }

            const PDFReal t1 = dot(p1 - center, direction);
            const PDFReal t2 = dot(p2 - center, direction);
            if (t1 <= t2)
            {
                items.push_back(Item{ offset, t1, t2, o1, o2 });
            }
            else
            {
                items.push_back(Item{ offset, t2, t1, o2, o1 });
            }
        }

        if (items.empty())
        {
            return std::nullopt;
        }

        // Each offset (in steps of a half of a point) is tried, the segments within
        // the tolerance of the offset form the runs, the run passing the note wins
        std::optional<Run> bestRun;
        PDFReal bestScore = 0.0;
        std::vector<Item> selected;
        for (PDFReal offset = -band; offset <= band + 1e-9; offset += 0.5)
        {
            selected.clear();
            for (const Item& item : items)
            {
                if (std::abs(item.offset - offset) <= OFFSET_TOLERANCE)
                {
                    selected.push_back(item);
                }
            }

            if (selected.empty())
            {
                continue;
            }

            // The note interrupts the line, if it lies on it
            const bool noteOnLine = std::abs(offset) <= noteHalfHeight;
            for (const Run& run : getRuns(selected, gap, noteOnLine ? from : 0.0, noteOnLine ? to : 0.0))
            {
                if (run.end < from - gap || run.start > to + gap || run.covered < minimalCoveredLength)
                {
                    continue;
                }

                // Longer runs win, but the matchline is on the note or right next to it
                // (distance in the heights of the note, the half height of the note is given with a margin of 1.5)
                const PDFReal distance = qMax(std::abs(offset) - noteHalfHeight * 0.5, 0.0) / qMax(noteHalfHeight / 1.5, 1.0);
                // (of equal runs, the run holding both edges of the dashes wins, so its offset is the middle of the dashes)
                const PDFReal score = (run.covered + 0.05 * run.total) / (1.0 + distance * distance);
                if (score > bestScore)
                {
                    bestScore = score;
                    bestRun = run;
                }
            }
        }

        if (!bestRun)
        {
            return std::nullopt;
        }

        // Direction of the matchline is fitted to its segments (the note can be slightly turned):
        // offset = a + b * t by the least squares, the end points of the segments are weighted
        // by the lengths of the segments
        PDFReal sumW = 0.0;
        PDFReal sumT = 0.0;
        PDFReal sumO = 0.0;
        PDFReal sumTT = 0.0;
        PDFReal sumTO = 0.0;
        for (const Item& item : items)
        {
            if (std::abs(item.offset - bestRun->offset) > OFFSET_TOLERANCE || item.end < bestRun->start || item.start > bestRun->end)
            {
                continue;
            }

            const PDFReal weight = item.end - item.start;
            for (const auto& point : { std::make_pair(item.start, item.startOffset), std::make_pair(item.end, item.endOffset) })
            {
                sumW += weight;
                sumT += weight * point.first;
                sumO += weight * point.second;
                sumTT += weight * point.first * point.first;
                sumTO += weight * point.first * point.second;
            }
        }

        PDFReal a = bestRun->offset;
        PDFReal b = 0.0;
        const PDFReal denominator = sumW * sumTT - sumT * sumT;
        if (sumW > 0.0 && denominator > 1e-9 * sumW * sumW)
        {
            b = (sumW * sumTO - sumT * sumO) / denominator;
            a = (sumO - b * sumT) / sumW;
            if (std::abs(b) > PARALLEL_SINE)
            {
                a = bestRun->offset;
                b = 0.0;
            }
        }

        const QPointF start = center + direction * bestRun->start + normal * (a + b * bestRun->start);
        const QPointF end = center + direction * bestRun->end + normal * (a + b * bestRun->end);
        return QLineF(start, end);
    }

    /// Returns true, if the lines are parallel and lie on one straight line (within 3 pt)
    static bool isCollinear(const QLineF& first, const QLineF& second)
    {
        const QPointF direction = getUnitDirection(first);
        const QPointF otherDirection = getUnitDirection(second);
        const QPointF normal(-direction.y(), direction.x());
        return std::abs(cross(direction, otherDirection)) <= PARALLEL_SINE &&
               std::abs(dot(second.p1() - first.p1(), normal)) <= 3.0 &&
               std::abs(dot(second.p2() - first.p1(), normal)) <= 3.0;
    }

    /// Returns the start and the end (along the line from its first point) of the largest
    /// gap between the segments lying on the line in the interval [from, to]; the middle of the
    /// interval, if there is no gap. Gaps of the notes are larger than the gaps of the dashes,
    /// so the interval should be the interval between the notes.
    static std::pair<PDFReal, PDFReal> findLargestGap(const PDFSheetStitchGeometry& geometry, const QLineF& line, PDFReal from, PDFReal to)
    {
        const QPointF origin = line.p1();
        const QPointF direction = getUnitDirection(line);
        const QPointF normal(-direction.y(), direction.x());

        std::vector<std::pair<PDFReal, PDFReal>> intervals;
        for (const PDFSheetStitchGeometry::Segment& segment : geometry.getSegments())
        {
            const QPointF p1 = segment.p1();
            const QPointF p2 = segment.p2();
            const QPointF vector = p2 - p1;
            const PDFReal segmentLength = length(vector);
            if (segmentLength < 0.3 || std::abs(cross(vector, direction)) > PARALLEL_SINE * segmentLength ||
                std::abs(dot((p1 + p2) * 0.5 - origin, normal)) > OFFSET_TOLERANCE)
            {
                continue;
            }

            const PDFReal t1 = dot(p1 - origin, direction);
            const PDFReal t2 = dot(p2 - origin, direction);
            if (qMax(t1, t2) > from && qMin(t1, t2) < to)
            {
                intervals.emplace_back(qMin(t1, t2), qMax(t1, t2));
            }
        }

        std::sort(intervals.begin(), intervals.end());

        // Gaps adjacent to the ends of the interval (around the notes) are not counted
        PDFReal bestGap = 0.0;
        std::pair<PDFReal, PDFReal> bestPosition((from + to) * 0.5, (from + to) * 0.5);
        PDFReal coveredEnd = std::numeric_limits<PDFReal>::quiet_NaN();
        for (const auto& interval : intervals)
        {
            if (!std::isnan(coveredEnd) && interval.first > coveredEnd)
            {
                const PDFReal gap = interval.first - coveredEnd;
                if (gap > bestGap)
                {
                    bestGap = gap;
                    bestPosition = std::make_pair(coveredEnd, interval.first);
                }
            }
            coveredEnd = std::isnan(coveredEnd) ? interval.second : qMax(coveredEnd, interval.second);
        }

        return bestPosition;
    }

    /// Returns the alignment points in the page coordinates, see PDFSheetStitch::getAlignmentPoints
    static std::vector<QPointF> getAlignmentPoints(const PDFSheetStitchGeometry& geometry, const QLineF& line, const QPolygonF& region, PDFReal band)
    {
        std::vector<QPointF> points;
        const QPointF origin = line.p1();
        const QPointF direction = getUnitDirection(line);
        const PDFReal lineLength = line.length();
        if (lineLength <= 0.0)
        {
            return points;
        }

        const QPointF normal(-direction.y(), direction.x());

        // Points anywhere along the edge of the region (the matchline drawn by CAD
        // can be shorter than the edge of the drawing), otherwise along the line
        PDFReal rangeStart = -0.05 * lineLength;
        PDFReal rangeEnd = 1.05 * lineLength;
        PDFReal edgeStart = std::numeric_limits<PDFReal>::infinity();
        PDFReal edgeEnd = -std::numeric_limits<PDFReal>::infinity();
        int edgeVertices = 0;
        for (const QPointF& vertex : region)
        {
            if (std::abs(dot(vertex - origin, normal)) <= 1.0)
            {
                const PDFReal t = dot(vertex - origin, direction);
                edgeStart = qMin(edgeStart, t);
                edgeEnd = qMax(edgeEnd, t);
                ++edgeVertices;
            }
        }
        if (edgeVertices >= 2 && edgeEnd > edgeStart)
        {
            rangeStart = qMin(rangeStart, edgeStart);
            rangeEnd = qMax(rangeEnd, edgeEnd);
        }

        constexpr PDFReal TOUCH = 0.3;
        auto addPoint = [&](QPointF point, PDFReal distance)
        {
            const PDFReal t = dot(point - origin, direction);
            if (t >= rangeStart && t <= rangeEnd)
            {
                points.emplace_back(t, distance);
            }
        };

        for (const PDFSheetStitchGeometry::Segment& segment : geometry.getSegments())
        {
            const QPointF p1 = segment.p1();
            const QPointF p2 = segment.p2();
            const QPointF vector = p2 - p1;
            const PDFReal segmentLength = length(vector);
            const PDFReal sine = segmentLength > 0.0 ? std::abs(cross(vector, direction)) / segmentLength : 0.0;
            if (segmentLength < 0.5 || sine < PARALLEL_SINE)
            {
                // Lines parallel to the matchline (the matchline itself) are left out
                continue;
            }

            const PDFReal d1 = dot(p1 - origin, normal);
            const PDFReal d2 = dot(p2 - origin, normal);

            // End points near the matchline
            if (std::abs(d1) <= band)
            {
                addPoint(p1, d1);
            }
            if (std::abs(d2) <= band)
            {
                addPoint(p2, d2);
            }

            // Crossing of the matchline
            if (d1 * d2 < 0.0 && std::abs(d1) > TOUCH && std::abs(d2) > TOUCH && sine >= CROSSING_SINE)
            {
                addPoint(p1 + vector * (d1 / (d1 - d2)), 0.0);
            }
        }

        // Points of the lines drawn more times and of the joints of the polylines are taken once
        std::sort(points.begin(), points.end(), [](const QPointF& l, const QPointF& r) { return l.x() < r.x() || (l.x() == r.x() && l.y() < r.y()); });
        points.erase(std::unique(points.begin(), points.end(), [](const QPointF& l, const QPointF& r) { return std::abs(l.x() - r.x()) < 0.02 && std::abs(l.y() - r.y()) < 0.02; }), points.end());
        return points;
    }

    /// Creates the transform with the rotation, scale and translation
    static QTransform createTransform(PDFReal angle, PDFReal scale, QPointF translation)
    {
        const PDFReal c = std::cos(angle) * scale;
        const PDFReal s = std::sin(angle) * scale;
        return QTransform(c, s, -s, c, translation.x(), translation.y());
    }

    /// Result of the alignment of a sheet to a placed sheet
    struct Alignment
    {
        QTransform matrix;
        int crossingCount = 0;
        bool isAlignedByCrossings = false;
    };

    /// Aligns the sheet B to the placed sheet A, so the matchlines meet and the
    /// drawing of B lies on the other side of the matchline than the drawing of A
    static Alignment align(const QTransform& matrixA,
                           const QLineF& lineA,
                           const QPolygonF& regionA,
                           const QLineF& lineB,
                           const QPolygonF& regionB,
                           PDFReal scaleB,
                           const PDFSheetStitchGeometry* geometryA,
                           const PDFSheetStitchGeometry* geometryB)
    {
        const QPointF a1 = matrixA.map(lineA.p1());
        const QPointF a2 = matrixA.map(lineA.p2());
        const QPointF directionA = normalized(a2 - a1);
        const QPointF directionB = getUnitDirection(lineB);
        const QPointF centerA = (a1 + a2) * 0.5;
        const QPointF centerB = lineB.center();
        const QPointF regionCenterA = matrixA.map(getCentroid(regionA));
        const PDFReal sideA = cross(directionA, regionCenterA - a1);

        const PDFReal baseAngle = std::atan2(directionA.y(), directionA.x()) - std::atan2(directionB.y(), directionB.x());

        Alignment alignment;
        PDFReal bestSide = -std::numeric_limits<PDFReal>::infinity();
        for (int flip = 0; flip < 2; ++flip)
        {
            const PDFReal angle = baseAngle + flip * M_PI;
            QTransform matrix = createTransform(angle, scaleB, QPointF());
            matrix = createTransform(angle, scaleB, centerA - matrix.map(centerB));

            // The drawing of B should be on the other side of the matchline
            const QPointF regionCenterB = matrix.map(getCentroid(regionB));
            const PDFReal side = -sideA * cross(directionA, regionCenterB - a1);
            if (side > bestSide)
            {
                bestSide = side;
                alignment.matrix = matrix;
            }
        }

        // Position along the matchline by the lines of the drawing crossing it and ending near it
        if (geometryA && geometryB)
        {
            const PDFReal band = 120.0;
            const QPointF normalA(-directionA.y(), directionA.x());
            auto toLineCoordinates = [&](QPointF stitchedPoint) { return QPointF(dot(stitchedPoint - a1, directionA), dot(stitchedPoint - a1, normalA)); };

            // Points are mapped to the stitched page and expressed in the coordinates of the matchline of A
            std::vector<QPointF> pointsA;
            const QPointF lineDirectionA = getUnitDirection(lineA);
            const QPointF lineNormalA(-lineDirectionA.y(), lineDirectionA.x());
            for (const QPointF& point : getAlignmentPoints(*geometryA, lineA, regionA, band))
            {
                pointsA.push_back(toLineCoordinates(matrixA.map(lineA.p1() + lineDirectionA * point.x() + lineNormalA * point.y())));
            }

            std::vector<QPointF> pointsB;
            const QPointF lineDirectionB = getUnitDirection(lineB);
            const QPointF lineNormalB(-lineDirectionB.y(), lineDirectionB.x());
            for (const QPointF& point : getAlignmentPoints(*geometryB, lineB, regionB, band / qMax(scaleB, 0.01)))
            {
                pointsB.push_back(toLineCoordinates(alignment.matrix.map(lineB.p1() + lineDirectionB * point.x() + lineNormalB * point.y())));
            }

            const PDFReal maximalShift = 0.2 * qMax(QLineF(a1, a2).length(), lineB.length() * scaleB) + MARGIN;
            if (std::optional<PDFSheetStitch::Shift> shift = PDFSheetStitch::findShift(pointsA, pointsB, maximalShift))
            {
                const QPointF translation = directionA * shift->along + normalA * shift->across;
                alignment.matrix = alignment.matrix * QTransform::fromTranslate(translation.x(), translation.y());
                alignment.crossingCount = shift->count;
                alignment.isAlignedByCrossings = true;

                // Small turn of the sheet: the points, which meet, are fitted by a rotation
                // (the direction of the matchline is known only from the matchline itself)
                for (QPointF& point : pointsB)
                {
                    point += QPointF(shift->along, shift->across);
                }

                for (int iteration = 0; iteration < 3; ++iteration)
                {
                    std::optional<RigidFit> fit = fitRotation(pointsA, pointsB);
                    if (!fit)
                    {
                        break;
                    }

                    // Rigid transform in the coordinates of the matchline is the same transform
                    // (rotation around the mapped center, mapped translation) in the stitched page
                    const QPointF center = a1 + directionA * fit->center.x() + normalA * fit->center.y();
                    const QPointF offset = directionA * fit->translation.x() + normalA * fit->translation.y();
                    const QTransform turn = QTransform::fromTranslate(-center.x(), -center.y()) * createTransform(fit->angle, 1.0, QPointF()) * QTransform::fromTranslate(center.x() + offset.x(), center.y() + offset.y());
                    alignment.matrix = alignment.matrix * turn;

                    const QTransform lineTurn = QTransform::fromTranslate(-fit->center.x(), -fit->center.y()) * createTransform(fit->angle, 1.0, QPointF()) * QTransform::fromTranslate(fit->center.x() + fit->translation.x(), fit->center.y() + fit->translation.y());
                    for (QPointF& point : pointsB)
                    {
                        point = lineTurn.map(point);
                    }
                }
            }
        }

        return alignment;
    }

    /// Rigid fit of the points B to the nearest points A (closer than 0.75 pt)
    struct RigidFit
    {
        PDFReal angle = 0.0;    ///< Rotation around the center
        QPointF center;         ///< Center of the rotation
        QPointF translation;    ///< Translation after the rotation
    };

    /// Fits the rotation of the points B around their centroid and their translation, so they
    /// meet the nearest points A (closer than 0.75 pt). Returns nothing, if there are not enough
    /// such points or if the angle is larger than a half of a degree.
    static std::optional<RigidFit> fitRotation(const std::vector<QPointF>& pointsA, const std::vector<QPointF>& pointsB)
    {
        constexpr PDFReal TOLERANCE = 0.75;

        std::vector<QPointF> sortedA = pointsA;
        std::sort(sortedA.begin(), sortedA.end(), [](const QPointF& l, const QPointF& r) { return l.x() < r.x(); });

        std::vector<std::pair<QPointF, QPointF>> pairs;
        for (const QPointF& b : pointsB)
        {
            auto it = std::lower_bound(sortedA.cbegin(), sortedA.cend(), b.x() - TOLERANCE, [](const QPointF& point, PDFReal value) { return point.x() < value; });
            const QPointF* nearest = nullptr;
            PDFReal nearestDistance = TOLERANCE;
            for (; it != sortedA.cend() && it->x() <= b.x() + TOLERANCE; ++it)
            {
                const PDFReal distance = length(*it - b);
                if (distance <= nearestDistance)
                {
                    nearestDistance = distance;
                    nearest = &*it;
                }
            }
            if (nearest)
            {
                pairs.emplace_back(*nearest, b);
            }
        }

        if (pairs.size() < 10)
        {
            return std::nullopt;
        }

        QPointF centroidA;
        QPointF centroidB;
        for (const auto& pair : pairs)
        {
            centroidA += pair.first;
            centroidB += pair.second;
        }
        centroidA /= PDFReal(pairs.size());
        centroidB /= PDFReal(pairs.size());

        PDFReal sumCross = 0.0;
        PDFReal sumDot = 0.0;
        for (const auto& pair : pairs)
        {
            const QPointF a = pair.first - centroidA;
            const QPointF b = pair.second - centroidB;
            sumCross += cross(b, a);
            sumDot += dot(b, a);
        }

        const PDFReal angle = std::atan2(sumCross, sumDot);
        if (std::abs(angle) > qDegreesToRadians(0.5))
        {
            return std::nullopt;
        }

        RigidFit fit;
        fit.angle = angle;
        fit.center = centroidB;
        fit.translation = centroidA - centroidB;
        return fit;
    }

    static PDFObject createArray(const std::vector<PDFObject>& items)
    {
        PDFArrayBuilder array;
        array.setFixedSize(items.size());
        for (const PDFObject& item : items)
        {
            array.appendItem(item);
        }
        return PDFObject::createArray(std::move(array));
    }

    static PDFObject createRectangle(const QRectF& rectangle)
    {
        PDFObjectFactory factory;
        factory << rectangle;
        return factory.takeObject();
    }

    /// Returns the measure with the conversion of the x and y axis divided by the scale
    static PDFObject scaleMeasure(const PDFObjectStorage* storage, const PDFObject& measureObject, PDFReal scale)
    {
        const PDFDictionary* measure = storage->getDictionaryFromObject(measureObject);
        if (!measure || qFuzzyCompare(scale, 1.0))
        {
            return measureObject;
        }

        PDFDictionaryBuilder builder(*measure);
        for (const char* key : { "X", "Y" })
        {
            const PDFObject& formatsObject = storage->getObject(measure->get(key));
            if (!formatsObject.isArray() || formatsObject.getArray()->getCount() == 0)
            {
                continue;
            }

            const PDFArray* formats = formatsObject.getArray();
            std::vector<PDFObject> newFormats(formats->begin(), formats->end());
            if (const PDFDictionary* format = storage->getDictionaryFromObject(newFormats.front()))
            {
                PDFDocumentDataLoaderDecorator loader(storage);
                const PDFReal conversion = loader.readNumberFromDictionary(format, "C", 1.0);
                PDFDictionaryBuilder formatBuilder(*format);
                formatBuilder.setEntry(PDFInplaceOrMemoryString("C"), PDFObject::createReal(conversion / scale));
                newFormats.front() = PDFObject::createDictionary(std::move(formatBuilder));
            }
            builder.setEntry(PDFInplaceOrMemoryString(key), createArray(newFormats));
        }

        return PDFObject::createDictionary(std::move(builder));
    }

    /// Returns the parts of the polygon lying inside of the region
    static std::vector<std::vector<QPointF>> clipPolygon(const std::vector<QPointF>& points, const QPolygonF& region)
    {
        std::vector<std::vector<QPointF>> result;

        QPainterPath path;
        path.addPolygon(QPolygonF(points.begin(), points.end()));
        path.closeSubpath();
        QPainterPath clip;
        clip.addPolygon(region);
        clip.closeSubpath();

        const QList<QPolygonF> polygons = path.intersected(clip).toSubpathPolygons();
        for (const QPolygonF& polygon : polygons)
        {
            std::vector<QPointF> part;
            for (const QPointF& point : polygon)
            {
                if (part.empty() || QLineF(part.back(), point).length() > 1e-6)
                {
                    part.push_back(point);
                }
            }
            while (part.size() > 1 && QLineF(part.back(), part.front()).length() <= 1e-6)
            {
                part.pop_back();
            }

            const QRectF bounds = QPolygonF(part.begin(), part.end()).boundingRect();
            if (part.size() >= 3 && bounds.width() > 1e-3 && bounds.height() > 1e-3)
            {
                result.push_back(std::move(part));
            }
        }

        return result;
    }

    /// Returns the cutouts of an area cut to its part: the parts of the cutouts
    /// lying in the part, transformed by the matrix. The cutouts of the whole
    /// area subtracted from each of its parts would be subtracted more times.
    /// \param cutouts Cutouts of the area
    /// \param part Points of the part of the area
    /// \param matrix Transformation of the result
    static std::vector<std::vector<QPointF>> clipCutouts(const std::vector<std::vector<QPointF>>& cutouts, const std::vector<QPointF>& part, const QTransform& matrix)
    {
        std::vector<std::vector<QPointF>> result;
        const QPolygonF region(QList<QPointF>(part.begin(), part.end()));
        for (const std::vector<QPointF>& cutout : cutouts)
        {
            for (std::vector<QPointF>& clipped : clipPolygon(cutout, region))
            {
                for (QPointF& point : clipped)
                {
                    point = matrix.map(point);
                }
                result.push_back(std::move(clipped));
            }
        }
        return result;
    }

    /// Quantities, which a markup has once as a whole, are switched off for a further
    /// part of the markup: the homerun and the extra drops of a run and the numbers
    /// typed into the summed custom columns (extra length, hours of the markup).
    /// Values, by which the measured quantity is multiplied (depth, conductors),
    /// and texts stay in each part.
    /// \param builder Builder with the part
    /// \param annotation Part of the markup
    /// \param columns Custom columns of the markups
    static void clearQuantitiesOfWholeMarkup(PDFDocumentBuilder* builder, PDFObjectReference annotation, const PDFMarkupColumns& columns)
    {
        PDFTakeoffRuns::clearQuantitiesOfWholeRun(builder, annotation);

        const PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(builder->getStorage(), annotation);
        for (const PDFMarkupColumn& column : columns)
        {
            const bool isSummedNumber = column.type == PDFMarkupColumnType::Number && column.total == PDFMarkupColumnTotal::Sum;
            if (isSummedNumber && (values.count(column.id) || !column.defaultValue.trimmed().isEmpty()))
            {
                PDFMarkupColumnSet::setValue(builder, annotation, column.id, QStringLiteral("0"));
            }
        }
    }

    /// Returns index of the sheet, whose region contains the point, or -1
    static int findSheet(const std::vector<PDFSheetStitchSource>& sheets, const QPointF& point)
    {
        for (size_t i = 0; i < sheets.size(); ++i)
        {
            if (sheets[i].region.containsPoint(point, Qt::OddEvenFill))
            {
                return int(i);
            }
        }
        return -1;
    }

    /// Returns the decoded content streams of the page joined into one stream
    static QByteArray getPageContent(const PDFDocument* document, const PDFPage* page)
    {
        QByteArray content;
        auto addStream = [&](const PDFObject& object)
        {
            const PDFObject& dereferenced = document->getObject(object);
            if (dereferenced.isStream())
            {
                content.append(document->getDecodedStream(dereferenced.getStream()));
                content.append('\n');
            }
        };

        const PDFObject& contents = document->getObject(page->getContents());
        if (contents.isArray())
        {
            for (const PDFObject& item : *contents.getArray())
            {
                addStream(item);
            }
        }
        else
        {
            addStream(contents);
        }

        return content;
    }

    static QString formatNumber(PDFReal value)
    {
        QString text = QString::number(value, 'f', 4);
        while (text.contains(QChar('.')) && (text.endsWith(QChar('0')) || text.endsWith(QChar('.'))))
        {
            text.chop(1);
        }
        if (text == QLatin1String("-0"))
        {
            text = QStringLiteral("0");
        }
        return text;
    }
};

PDFSheetStitchGeometry PDFSheetStitchGeometry::create(const PDFPrecompiledPage* compiledPage)
{
    PDFSheetStitchGeometry geometry;
    if (compiledPage)
    {
        compiledPage->enumerateVectorPaths([&geometry](const QPainterPath& path, const QTransform& matrix) { geometry.addPath(path, matrix); });
    }
    return geometry;
}

void PDFSheetStitchGeometry::addPath(const QPainterPath& path, const QTransform& matrix)
{
    constexpr int CURVE_SEGMENTS = 8;

    QPointF currentPoint;
    const int elementCount = path.elementCount();
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element& element = path.elementAt(i);
        switch (element.type)
        {
            case QPainterPath::MoveToElement:
                currentPoint = matrix.map(QPointF(element.x, element.y));
                break;

            case QPainterPath::LineToElement:
            {
                const QPointF point = matrix.map(QPointF(element.x, element.y));
                addSegment(currentPoint, point);
                currentPoint = point;
                break;
            }

            case QPainterPath::CurveToElement:
            {
                if (i + 2 >= elementCount)
                {
                    i = elementCount;
                    break;
                }

                const QPointF p0 = currentPoint;
                const QPointF p1 = matrix.map(QPointF(element.x, element.y));
                const QPointF p2 = matrix.map(QPointF(path.elementAt(i + 1).x, path.elementAt(i + 1).y));
                const QPointF p3 = matrix.map(QPointF(path.elementAt(i + 2).x, path.elementAt(i + 2).y));
                i += 2;

                QPointF previousPoint = p0;
                for (int j = 1; j <= CURVE_SEGMENTS; ++j)
                {
                    const PDFReal t = PDFReal(j) / CURVE_SEGMENTS;
                    const PDFReal u = 1.0 - t;
                    const QPointF point = (j == CURVE_SEGMENTS) ? p3 : u * u * u * p0 + 3.0 * u * u * t * p1 + 3.0 * u * t * t * p2 + t * t * t * p3;
                    addSegment(previousPoint, point);
                    previousPoint = point;
                }
                currentPoint = p3;
                break;
            }

            default:
                break;
        }
    }
}

void PDFSheetStitchGeometry::addSegment(QPointF p1, QPointF p2)
{
    if (!qIsFinite(p1.x()) || !qIsFinite(p1.y()) || !qIsFinite(p2.x()) || !qIsFinite(p2.y()) || p1 == p2)
    {
        return;
    }

    m_segments.push_back(Segment{ float(p1.x()), float(p1.y()), float(p2.x()), float(p2.y()) });
}

bool PDFSheetStitchLayout::isValid() const
{
    return getPlacedCount() >= 2;
}

size_t PDFSheetStitchLayout::getPlacedCount() const
{
    return std::count_if(sheets.cbegin(), sheets.cend(), [](const PDFSheetStitchSheet& sheet) { return sheet.isPlaced; });
}

QRegularExpression PDFSheetStitch::getNoteExpression()
{
    const QString numberPattern = PDFSheetLinks::getSheetNumberExpression().pattern();
    return QRegularExpression(QStringLiteral("\\bMATCH\\s*-?\\s*LINE\\b[^\\r\\n]{0,60}?%1").arg(numberPattern), QRegularExpression::CaseInsensitiveOption);
}

QString PDFSheetStitch::getSheetKey(const QString& number)
{
    QString key = number.toUpper();
    key.remove(QRegularExpression(QStringLiteral("[\\s\\-_]")));
    key.replace(QRegularExpression(QStringLiteral("(?<![0-9])0+(?=[0-9])")), QString());
    return key;
}

std::vector<PDFSheetStitchNote> PDFSheetStitch::findNotes(const PDFTextLayoutStorage& storage)
{
    std::vector<PDFSheetStitchNote> notes;
    const QRegularExpression numberExpression = PDFSheetLinks::getSheetNumberExpression();

    for (const PDFRedactSearch::Match& match : PDFRedactSearch::find(storage, getNoteExpression()))
    {
        if (match.quadrilaterals.size() < 4)
        {
            continue;
        }

        // The referenced sheet is the last sheet number of the match
        QString number;
        QRegularExpressionMatchIterator iterator = numberExpression.globalMatch(match.matched.simplified().toUpper());
        while (iterator.hasNext())
        {
            number = iterator.next().captured();
        }
        if (number.isEmpty())
        {
            continue;
        }

        // Quadrilateral of the first part of the match (bottom left, bottom right, top left, top right
        // of the text) gives the direction, the parts on the same line give the extent of the note
        const QPointF p0 = match.quadrilaterals[0];
        const QPointF p1 = match.quadrilaterals[1];
        const QPointF p2 = match.quadrilaterals[2];
        const QPointF p3 = match.quadrilaterals[3];
        const QPointF direction = PDFSheetStitchHelper::normalized(p1 - p0);
        const QPointF normal(-direction.y(), direction.x());
        const PDFReal height = PDFSheetStitchHelper::length(p2 - p0);
        const QPointF firstCenter = (p0 + p1 + p2 + p3) * 0.25;

        PDFReal start = std::numeric_limits<PDFReal>::infinity();
        PDFReal end = -std::numeric_limits<PDFReal>::infinity();
        for (qsizetype i = 0; i + 3 < match.quadrilaterals.size(); i += 4)
        {
            const QPointF partDirection = PDFSheetStitchHelper::normalized(match.quadrilaterals[i + 1] - match.quadrilaterals[i]);
            const QPointF partCenter = (match.quadrilaterals[i] + match.quadrilaterals[i + 1] + match.quadrilaterals[i + 2] + match.quadrilaterals[i + 3]) * 0.25;
            if (std::abs(PDFSheetStitchHelper::cross(partDirection, direction)) > 0.1 || std::abs(PDFSheetStitchHelper::dot(partCenter - firstCenter, normal)) > 0.5 * height)
            {
                continue;
            }

            for (int j = 0; j < 4; ++j)
            {
                const PDFReal t = PDFSheetStitchHelper::dot(match.quadrilaterals[i + j] - firstCenter, direction);
                start = qMin(start, t);
                end = qMax(end, t);
            }
        }

        PDFSheetStitchNote note;
        note.pageIndex = match.pageIndex;
        note.text = match.matched.simplified();
        note.referencedSheet = number;
        note.center = firstCenter + direction * ((start + end) * 0.5);
        note.direction = direction;
        note.length = end - start;
        note.height = height;
        if (note.length > 0.0 && note.height > 0.0)
        {
            notes.push_back(std::move(note));
        }
    }

    return notes;
}

std::optional<QLineF> PDFSheetStitch::findLine(const PDFSheetStitchGeometry& geometry, const PDFSheetStitchNote& note)
{
    const PDFReal height = qMax(note.height, 1.0);
    const PDFReal band = qMax(4.0 * height, 40.0);
    const PDFReal gap = qMax(4.0 * height, 40.0);
    const PDFReal halfLength = note.length * 0.5 + height;
    const PDFReal minimalCoveredLength = qMax(6.0 * height, 100.0);
    return PDFSheetStitchHelper::findRun(geometry, note.center, note.direction, band, gap, -halfLength, halfLength, 1.5 * height, minimalCoveredLength);
}

std::optional<QLineF> PDFSheetStitch::findLineAt(const PDFSheetStitchGeometry& geometry, QPointF point, PDFReal tolerance)
{
    // Straight segments near the point are the candidates, each gives a direction
    struct Candidate
    {
        PDFReal distance = 0.0;
        QPointF point;
        QPointF direction;
    };

    std::vector<Candidate> candidates;
    for (const PDFSheetStitchGeometry::Segment& segment : geometry.getSegments())
    {
        const QPointF p1 = segment.p1();
        const QPointF vector = segment.p2() - p1;
        const PDFReal squaredLength = PDFSheetStitchHelper::dot(vector, vector);
        if (squaredLength < 0.25)
        {
            continue;
        }

        const PDFReal t = qBound(0.0, PDFSheetStitchHelper::dot(point - p1, vector) / squaredLength, 1.0);
        const QPointF nearest = p1 + vector * t;
        const PDFReal distance = PDFSheetStitchHelper::length(point - nearest);
        if (distance <= tolerance)
        {
            candidates.push_back(Candidate{ distance, nearest, PDFSheetStitchHelper::normalized(vector) });
        }
    }

    if (candidates.empty())
    {
        return std::nullopt;
    }

    // The matchline is a long line (often dashed): the line of the nearest candidates, which is
    // the longest one after the dashes are joined, wins, farther lines must be much longer
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& l, const Candidate& r) { return l.distance < r.distance; });
    constexpr size_t MAX_CANDIDATES = 24;
    std::optional<QLineF> bestLine;
    PDFReal bestScore = 0.0;
    std::vector<QLineF> testedLines;
    for (size_t i = 0; i < candidates.size() && i < MAX_CANDIDATES; ++i)
    {
        const Candidate& candidate = candidates[i];
        if (std::any_of(testedLines.cbegin(), testedLines.cend(), [&candidate](const QLineF& line)
        {
            // Candidate lies on a line, which has been found already
            const QPointF direction = PDFSheetStitchHelper::getUnitDirection(line);
            const QPointF normal(-direction.y(), direction.x());
            return std::abs(PDFSheetStitchHelper::dot(candidate.point - line.p1(), normal)) < 0.5 &&
                   std::abs(PDFSheetStitchHelper::dot(candidate.direction, direction)) > 0.9998;
        }))
        {
            continue;
        }

        std::optional<QLineF> line = PDFSheetStitchHelper::findRun(geometry, candidate.point, candidate.direction, 0.0, 250.0, 0.0, 0.0, 0.0, 1.0);
        if (!line)
        {
            continue;
        }

        testedLines.push_back(*line);
        const PDFReal relativeDistance = candidate.distance / qMax(tolerance, 1e-6);
        const PDFReal score = line->length() / (1.0 + 4.0 * relativeDistance * relativeDistance);
        if (!bestLine || score > bestScore)
        {
            bestLine = line;
            bestScore = score;
        }
    }

    return bestLine;
}

std::vector<PDFSheetStitchMatchline> PDFSheetStitch::findMatchlines(const std::vector<PDFSheetStitchNote>& notes,
                                                                    const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries)
{
    std::vector<PDFSheetStitchMatchline> matchlines;
    std::vector<std::vector<std::pair<QPointF, PDFReal>>> noteCenters;  // Centers and half lengths (with a margin) of the notes of each matchline

    for (const PDFSheetStitchNote& note : notes)
    {
        auto it = geometries.find(note.pageIndex);
        if (it == geometries.cend())
        {
            continue;
        }

        std::optional<QLineF> line = findLine(it->second, note);
        if (!line)
        {
            continue;
        }

        // Same matchline found by another note (the note repeated along the line)
        bool isMerged = false;
        const QPointF direction = PDFSheetStitchHelper::getUnitDirection(*line);
        for (size_t i = 0; i < matchlines.size(); ++i)
        {
            PDFSheetStitchMatchline& matchline = matchlines[i];
            if (matchline.pageIndex != note.pageIndex || getSheetKey(matchline.referencedSheet) != getSheetKey(note.referencedSheet) ||
                !PDFSheetStitchHelper::isCollinear(matchline.line, *line))
            {
                continue;
            }

            // Union of the extents along the line
            const QLineF& other = matchline.line;
            const PDFReal t1 = PDFSheetStitchHelper::dot(other.p1() - line->p1(), direction);
            const PDFReal t2 = PDFSheetStitchHelper::dot(other.p2() - line->p1(), direction);
            const PDFReal start = qMin(0.0, qMin(t1, t2));
            const PDFReal end = qMax(line->length(), qMax(t1, t2));
            matchline.line = QLineF(line->p1() + direction * start, line->p1() + direction * end);
            noteCenters[i].emplace_back(note.center, note.length * 0.5 + note.height);
            isMerged = true;
            break;
        }

        if (!isMerged)
        {
            PDFSheetStitchMatchline matchline;
            matchline.pageIndex = note.pageIndex;
            matchline.line = *line;
            matchline.referencedSheet = note.referencedSheet;
            matchlines.push_back(std::move(matchline));
            noteCenters.push_back({ std::make_pair(note.center, note.length * 0.5 + note.height) });
        }
    }

    // Matchlines to two sheets on one straight line (the sheet borders two sheets along one
    // edge) are found as one line by both notes. Such a line is split between the notes at
    // the largest gap of the line, otherwise in the middle between the notes.
    for (size_t i = 0; i < matchlines.size(); ++i)
    {
        for (size_t j = i + 1; j < matchlines.size(); ++j)
        {
            PDFSheetStitchMatchline& first = matchlines[i];
            PDFSheetStitchMatchline& second = matchlines[j];
            if (first.pageIndex != second.pageIndex || !PDFSheetStitchHelper::isCollinear(first.line, second.line))
            {
                continue;
            }

            const QPointF origin = first.line.p1();
            const QPointF direction = PDFSheetStitchHelper::getUnitDirection(first.line);
            auto project = [&](QPointF point) { return PDFSheetStitchHelper::dot(point - origin, direction); };

            const PDFReal firstStart = qMin(project(first.line.p1()), project(first.line.p2()));
            const PDFReal firstEnd = qMax(project(first.line.p1()), project(first.line.p2()));
            const PDFReal secondStart = qMin(project(second.line.p1()), project(second.line.p2()));
            const PDFReal secondEnd = qMax(project(second.line.p1()), project(second.line.p2()));
            if (qMin(firstEnd, secondEnd) - qMax(firstStart, secondStart) < 10.0)
            {
                continue;
            }

            // Notes of the first line lie on one side of the notes of the second line
            PDFReal firstNotesMin = std::numeric_limits<PDFReal>::infinity();
            PDFReal firstNotesMax = -std::numeric_limits<PDFReal>::infinity();
            PDFReal secondNotesMin = std::numeric_limits<PDFReal>::infinity();
            PDFReal secondNotesMax = -std::numeric_limits<PDFReal>::infinity();
            for (const auto& center : noteCenters[i])
            {
                firstNotesMin = qMin(firstNotesMin, project(center.first) - center.second);
                firstNotesMax = qMax(firstNotesMax, project(center.first) + center.second);
            }
            for (const auto& center : noteCenters[j])
            {
                secondNotesMin = qMin(secondNotesMin, project(center.first) - center.second);
                secondNotesMax = qMax(secondNotesMax, project(center.first) + center.second);
            }

            const bool firstIsLower = firstNotesMax < secondNotesMin;
            const bool secondIsLower = secondNotesMax < firstNotesMin;
            if (!firstIsLower && !secondIsLower)
            {
                continue;
            }

            const PDFReal from = firstIsLower ? firstNotesMax : secondNotesMax;
            const PDFReal to = firstIsLower ? secondNotesMin : firstNotesMin;
            const std::pair<PDFReal, PDFReal> gap = PDFSheetStitchHelper::findLargestGap(geometries.at(first.pageIndex), first.line, from, to);

            const QLineF lower(origin + direction * qMin(firstStart, secondStart), origin + direction * gap.first);
            const QLineF upper(origin + direction * gap.second, origin + direction * qMax(firstEnd, secondEnd));
            first.line = firstIsLower ? lower : upper;
            second.line = firstIsLower ? upper : lower;
        }
    }

    return matchlines;
}

QRectF PDFSheetStitch::getDrawingArea(const PDFDocument* document, PDFInteger pageIndex)
{
    const PDFCatalog* catalog = document->getCatalog();
    if (pageIndex < 0 || pageIndex >= PDFInteger(catalog->getPageCount()))
    {
        return QRectF();
    }

    const PDFPage* page = catalog->getPage(pageIndex);
    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    const PDFReal pageArea = cropBox.width() * cropBox.height();

    QRectF drawingArea;
    PDFReal drawingAreaSize = 0.0;
    if (const PDFDictionary* pageDictionary = document->getDictionaryFromObject(PDFObject::createReference(page->getPageReference())))
    {
        for (const PDFViewport& viewport : PDFViewport::parseViewports(&document->getStorage(), page))
        {
            const QRectF area = viewport.getBoundingBox().normalized().intersected(cropBox);
            const PDFReal size = area.width() * area.height();
            if (!viewport.getMeasure().isValid() || viewport.isUserRegion() || size >= 0.95 * pageArea || size <= 0.01 * pageArea)
            {
                continue;
            }

            if (size > drawingAreaSize)
            {
                drawingAreaSize = size;
                drawingArea = area;
            }
        }
    }

    return drawingArea.isValid() ? drawingArea : cropBox;
}

PDFReal PDFSheetStitch::getUnitsPerPoint(const PDFDocument* document, PDFInteger pageIndex, QPointF point)
{
    const PDFCatalog* catalog = document->getCatalog();
    if (pageIndex < 0 || pageIndex >= PDFInteger(catalog->getPageCount()))
    {
        return 0.0;
    }

    const PDFPage* page = catalog->getPage(pageIndex);
    const PDFDictionary* pageDictionary = document->getDictionaryFromObject(PDFObject::createReference(page->getPageReference()));
    if (!pageDictionary)
    {
        return 0.0;
    }

    const std::vector<PDFViewport> viewports = PDFViewport::parseViewports(&document->getStorage(), page);
    const PDFViewport* viewport = PDFViewport::findViewportForPoint(viewports, point);
    if (!viewport || !viewport->getMeasure().isValid() || viewport->getMeasure().getUnitsPerUserSpaceUnit() <= 0.0)
    {
        viewport = PDFViewport::findViewportForPoint(viewports, getDrawingArea(document, pageIndex).center());
    }

    if (viewport && viewport->getMeasure().isRectilinear())
    {
        return qMax(viewport->getMeasure().getUnitsPerUserSpaceUnit(), 0.0);
    }

    return 0.0;
}

std::vector<QPointF> PDFSheetStitch::getAlignmentPoints(const PDFSheetStitchGeometry& geometry, const QLineF& line, const QPolygonF& region, PDFReal band)
{
    return PDFSheetStitchHelper::getAlignmentPoints(geometry, line, region, band);
}

std::optional<PDFSheetStitch::Shift> PDFSheetStitch::findShift(const std::vector<QPointF>& pointsA, const std::vector<QPointF>& pointsB, PDFReal maximalShift)
{
    if (pointsA.empty() || pointsB.empty() || maximalShift <= 0.0)
    {
        return std::nullopt;
    }

    // Points of A sorted by the distance from the matchline, a pair votes for a shift
    // along the matchline, if its points have the same distance from the matchline
    constexpr PDFReal ACROSS_TOLERANCE = 0.3;
    constexpr PDFReal BIN = 0.25;
    constexpr size_t MAXIMAL_PAIRS = 30'000'000;

    std::vector<QPointF> sortedA = pointsA;
    std::sort(sortedA.begin(), sortedA.end(), [](const QPointF& l, const QPointF& r) { return l.y() < r.y(); });
    auto lowerBound = [&](PDFReal across)
    {
        return std::lower_bound(sortedA.cbegin(), sortedA.cend(), across, [](const QPointF& point, PDFReal value) { return point.y() < value; });
    };

    auto forEachPair = [&](size_t step, const auto& function)
    {
        for (size_t i = 0; i < pointsB.size(); i += step)
        {
            const QPointF& b = pointsB[i];
            for (auto it = lowerBound(b.y() - ACROSS_TOLERANCE); it != sortedA.cend() && it->y() <= b.y() + ACROSS_TOLERANCE; ++it)
            {
                const PDFReal along = it->x() - b.x();
                if (std::abs(along) <= maximalShift)
                {
                    function(along, it->y() - b.y());
                }
            }
        }
    };

    // Count of the pairs first, the points of B are sampled, if there are too many of them
    size_t pairCount = 0;
    forEachPair(1, [&](PDFReal, PDFReal) { ++pairCount; });
    if (pairCount == 0)
    {
        return std::nullopt;
    }
    const size_t step = qMax<size_t>(1, pairCount / MAXIMAL_PAIRS + 1);

    const int binCount = int(std::ceil(maximalShift / BIN)) * 2 + 1;
    std::vector<int> histogram(binCount, 0);
    size_t votes = 0;
    forEachPair(step, [&](PDFReal along, PDFReal)
    {
        const int bin = int(std::lround((along + maximalShift) / BIN));
        if (bin >= 0 && bin < binCount)
        {
            ++histogram[bin];
            ++votes;
        }
    });

    // Window of 0.75 pt
    std::vector<int> smoothed(binCount, 0);
    int best = 0;
    for (int i = 0; i < binCount; ++i)
    {
        smoothed[i] = histogram[i] + (i > 0 ? histogram[i - 1] : 0) + (i + 1 < binCount ? histogram[i + 1] : 0);
        best = qMax(best, smoothed[i]);
    }

    const PDFReal background = 3.0 * PDFReal(votes) / PDFReal(binCount);
    if (best < 4 || best < 3.0 * background + 3.0)
    {
        return std::nullopt;
    }

    // Of nearly equal peaks (regular structures as parking stalls), the smallest shift wins
    int peak = -1;
    PDFReal peakShift = 0.0;
    for (int i = 0; i < binCount; ++i)
    {
        const bool isLocalMaximum = (i == 0 || smoothed[i] >= smoothed[i - 1]) && (i + 1 == binCount || smoothed[i] >= smoothed[i + 1]);
        if (isLocalMaximum && smoothed[i] >= 0.8 * best)
        {
            const PDFReal shift = i * BIN - maximalShift;
            if (peak == -1 || std::abs(shift) < std::abs(peakShift) - 2.0 || (std::abs(shift - peakShift) <= 2.0 && smoothed[i] > smoothed[peak]))
            {
                peak = i;
                peakShift = shift;
            }
        }
    }

    // Refinement: average of the differences of the pairs near the peak
    PDFReal alongSum = 0.0;
    PDFReal acrossSum = 0.0;
    int count = 0;
    forEachPair(step, [&](PDFReal along, PDFReal across)
    {
        if (std::abs(along - peakShift) <= 0.5)
        {
            alongSum += along;
            acrossSum += across;
            ++count;
        }
    });

    if (count == 0)
    {
        return std::nullopt;
    }

    Shift shift;
    shift.along = alongSum / count;
    shift.across = acrossSum / count;
    shift.count = count;
    return shift;
}

QTransform PDFSheetStitch::getPageRotationMatrix(const PDFPage* page)
{
    QTransform matrix;
    switch (page->getPageRotation())
    {
        case PageRotation::None:
            break;
        case PageRotation::Rotate90:
            matrix = QTransform(0, -1, 1, 0, 0, 0);
            break;
        case PageRotation::Rotate180:
            matrix = QTransform(-1, 0, 0, -1, 0, 0);
            break;
        case PageRotation::Rotate270:
            matrix = QTransform(0, 1, -1, 0, 0, 0);
            break;
    }
    return matrix;
}

QPolygonF PDFSheetStitch::cutByLine(const QPolygonF& polygon, const QLineF& line)
{
    const QPointF direction = PDFSheetStitchHelper::getUnitDirection(line);
    if (direction.isNull() || polygon.size() < 3)
    {
        return polygon;
    }

    const QPointF normal(-direction.y(), direction.x());
    QPolygonF left = PDFSheetStitchHelper::clipByHalfPlane(polygon, line.p1(), normal);
    QPolygonF right = PDFSheetStitchHelper::clipByHalfPlane(polygon, line.p1(), -normal);
    return PDFSheetStitchHelper::getArea(left) >= PDFSheetStitchHelper::getArea(right) ? left : right;
}

std::vector<PDFSheetStitch::LineJoin> PDFSheetStitch::getLineJoins(const std::vector<PDFInteger>& pages,
                                                                   const QStringList& names,
                                                                   const std::vector<PDFSheetStitchMatchline>& matchlines)
{
    // Pages refer to each other: the matchline of page A refers to the sheet of page B
    // and the matchline of page B refers to the sheet of page A
    auto findReferencedLine = [&](PDFInteger pageIndex, const QString& referencedName) -> std::optional<QLineF>
    {
        const QString key = getSheetKey(referencedName);
        std::optional<QLineF> result;
        for (const PDFSheetStitchMatchline& matchline : matchlines)
        {
            if (matchline.pageIndex == pageIndex && !key.isEmpty() && getSheetKey(matchline.referencedSheet) == key)
            {
                if (!result || matchline.line.length() > result->length())
                {
                    result = matchline.line;
                }
            }
        }
        return result;
    };

    std::vector<LineJoin> joins;
    for (size_t i = 0; i < pages.size(); ++i)
    {
        for (size_t j = i + 1; j < pages.size(); ++j)
        {
            const QString nameI = i < size_t(names.size()) ? names[i] : QString();
            const QString nameJ = j < size_t(names.size()) ? names[j] : QString();
            std::optional<QLineF> lineI = findReferencedLine(pages[i], nameJ);
            std::optional<QLineF> lineJ = findReferencedLine(pages[j], nameI);
            if (lineI && lineJ)
            {
                joins.push_back(LineJoin{ pages[i], *lineI, pages[j], *lineJ });
            }
        }
    }

    return joins;
}

PDFSheetStitchLayout PDFSheetStitch::createLayout(const PDFDocument* document,
                                                  const std::vector<PDFInteger>& pages,
                                                  const QStringList& names,
                                                  const std::vector<PDFSheetStitchMatchline>& matchlines,
                                                  const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries)
{
    return createLayoutImpl(document, pages, names, getLineJoins(pages, names, matchlines), geometries);
}

std::vector<PDFSheetStitch::LineJoin> PDFSheetStitch::mergeLineJoins(const std::vector<LineJoin>& joins, const std::vector<LineJoin>& pickedJoins)
{
    std::vector<LineJoin> result;
    for (const LineJoin& join : joins)
    {
        auto isSamePair = [&join](const LineJoin& picked)
        {
            return (picked.pageA == join.pageA && picked.pageB == join.pageB) || (picked.pageA == join.pageB && picked.pageB == join.pageA);
        };
        if (std::none_of(pickedJoins.cbegin(), pickedJoins.cend(), isSamePair))
        {
            result.push_back(join);
        }
    }
    result.insert(result.end(), pickedJoins.cbegin(), pickedJoins.cend());
    return result;
}

PDFSheetStitchLayout PDFSheetStitch::createLayoutFromLines(const PDFDocument* document,
                                                           const std::vector<PDFInteger>& pages,
                                                           const QStringList& names,
                                                           const std::vector<LineJoin>& joins,
                                                           const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries)
{
    return createLayoutImpl(document, pages, names, joins, geometries);
}

PDFSheetStitchLayout PDFSheetStitch::createLayoutImpl(const PDFDocument* document,
                                                      const std::vector<PDFInteger>& pages,
                                                      const QStringList& names,
                                                      const std::vector<LineJoin>& lineJoins,
                                                      const std::map<PDFInteger, PDFSheetStitchGeometry>& geometries)
{
    PDFSheetStitchLayout layout;
    if (!document || pages.empty())
    {
        return layout;
    }

    const PDFCatalog* catalog = document->getCatalog();
    const PDFInteger pageCount = PDFInteger(catalog->getPageCount());

    // 1) Sheets with their drawing areas
    for (size_t i = 0; i < pages.size(); ++i)
    {
        PDFSheetStitchSheet sheet;
        sheet.pageIndex = pages[i];
        sheet.name = i < size_t(names.size()) ? names[i] : QString();
        if (pages[i] >= 0 && pages[i] < pageCount)
        {
            sheet.drawingArea = getDrawingArea(document, pages[i]);
            sheet.region = QPolygonF(sheet.drawingArea);
            if (sheet.region.size() == 5)
            {
                sheet.region.removeLast();
            }
        }
        layout.sheets.push_back(std::move(sheet));
    }

    auto getSheetIndex = [&](PDFInteger pageIndex) -> std::optional<size_t>
    {
        for (size_t i = 0; i < layout.sheets.size(); ++i)
        {
            if (layout.sheets[i].pageIndex == pageIndex && !layout.sheets[i].region.isEmpty())
            {
                return i;
            }
        }
        return std::nullopt;
    };

    // 2) Joins, each sheet shows only its own side of its matchlines
    for (const LineJoin& lineJoin : lineJoins)
    {
        std::optional<size_t> a = getSheetIndex(lineJoin.pageA);
        std::optional<size_t> b = getSheetIndex(lineJoin.pageB);
        if (!a || !b || *a == *b || lineJoin.lineA.length() <= 0.0 || lineJoin.lineB.length() <= 0.0)
        {
            continue;
        }

        PDFSheetStitchJoin join;
        join.sheetA = *a;
        join.sheetB = *b;
        join.lineA = lineJoin.lineA;
        join.lineB = lineJoin.lineB;
        layout.joins.push_back(join);
    }

    // Viewport of the drawing can be smaller than the drawing (CAD plots the viewport of a part
    // of the drawing or of an inset), so the drawing area also holds the matchlines of the sheet
    std::vector<PDFReal> units(layout.sheets.size(), 0.0);
    for (size_t i = 0; i < layout.sheets.size(); ++i)
    {
        PDFSheetStitchSheet& sheet = layout.sheets[i];
        if (sheet.region.isEmpty())
        {
            continue;
        }

        // Scale of the sheet is the scale of the viewport of the drawing
        units[i] = getUnitsPerPoint(document, sheet.pageIndex, sheet.drawingArea.center());

        const PDFPage* page = catalog->getPage(sheet.pageIndex);
        const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
        QRectF area = sheet.drawingArea;
        for (const PDFSheetStitchJoin& join : layout.joins)
        {
            if (join.sheetA == i || join.sheetB == i)
            {
                const QLineF& line = join.sheetA == i ? join.lineA : join.lineB;
                area = area.united(QRectF(line.p1(), line.p2()).normalized());
            }
        }

        sheet.drawingArea = area.intersected(cropBox);
        sheet.region = QPolygonF(sheet.drawingArea);
        if (sheet.region.size() == 5)
        {
            sheet.region.removeLast();
        }
    }

    // Each sheet shows only its own side of its matchlines
    for (const PDFSheetStitchJoin& join : layout.joins)
    {
        layout.sheets[join.sheetA].region = cutByLine(layout.sheets[join.sheetA].region, join.lineA);
        layout.sheets[join.sheetB].region = cutByLine(layout.sheets[join.sheetB].region, join.lineB);
    }

    auto getGeometry = [&](size_t sheetIndex) -> const PDFSheetStitchGeometry*
    {
        auto it = geometries.find(layout.sheets[sheetIndex].pageIndex);
        return it != geometries.cend() ? &it->second : nullptr;
    };


    // 3) Placement, breadth first from the first sheet
    PDFSheetStitchSheet& baseSheet = layout.sheets.front();
    if (baseSheet.region.isEmpty())
    {
        return layout;
    }

    baseSheet.matrix = getPageRotationMatrix(catalog->getPage(baseSheet.pageIndex));
    baseSheet.scale = 1.0;
    baseSheet.isPlaced = true;

    auto computeScale = [&](size_t placed, size_t other)
    {
        const PDFReal unitsBase = units.front();
        if (unitsBase > 0.0 && units[other] > 0.0)
        {
            // Scales differing by the rounding of the conversion factors are the same scale
            const PDFReal scale = units[other] / unitsBase;
            return std::abs(scale - 1.0) < 0.005 ? 1.0 : scale;
        }
        return layout.sheets[placed].scale;
    };

    std::deque<size_t> queue = { 0 };
    while (!queue.empty())
    {
        const size_t current = queue.front();
        queue.pop_front();

        for (PDFSheetStitchJoin& join : layout.joins)
        {
            if (join.isUsed || (join.sheetA != current && join.sheetB != current))
            {
                continue;
            }

            if (join.sheetB == current)
            {
                std::swap(join.sheetA, join.sheetB);
                std::swap(join.lineA, join.lineB);
            }

            PDFSheetStitchSheet& other = layout.sheets[join.sheetB];
            if (other.isPlaced)
            {
                continue;
            }

            const PDFSheetStitchSheet& placed = layout.sheets[current];
            const PDFReal scale = computeScale(current, join.sheetB);
            PDFSheetStitchHelper::Alignment alignment = PDFSheetStitchHelper::align(placed.matrix, join.lineA, placed.region,
                                                                                    join.lineB, other.region, scale,
                                                                                    getGeometry(current), getGeometry(join.sheetB));
            other.matrix = alignment.matrix;
            other.scale = scale;
            other.isPlaced = true;
            join.isUsed = true;
            join.crossingCount = alignment.crossingCount;
            join.isAlignedByCrossings = alignment.isAlignedByCrossings;
            queue.push_back(join.sheetB);
        }
    }

    // 4) Joins closing a loop are checked: where the sheet would be placed by them
    for (PDFSheetStitchJoin& join : layout.joins)
    {
        const PDFSheetStitchSheet& a = layout.sheets[join.sheetA];
        const PDFSheetStitchSheet& b = layout.sheets[join.sheetB];
        if (join.isUsed || !a.isPlaced || !b.isPlaced)
        {
            continue;
        }

        PDFSheetStitchHelper::Alignment alignment = PDFSheetStitchHelper::align(a.matrix, join.lineA, a.region, join.lineB, b.region, b.scale,
                                                                                getGeometry(join.sheetA), getGeometry(join.sheetB));
        join.crossingCount = alignment.crossingCount;
        join.isAlignedByCrossings = alignment.isAlignedByCrossings;

        PDFReal misfit = 0.0;
        for (const QPointF& point : b.region)
        {
            misfit = qMax(misfit, PDFSheetStitchHelper::length(alignment.matrix.map(point) - b.matrix.map(point)));
        }
        join.misfit = misfit;
    }

    // 5) Stitched page starts at the origin
    QRectF bounds;
    for (const PDFSheetStitchSheet& sheet : layout.sheets)
    {
        if (sheet.isPlaced)
        {
            bounds = bounds.united(sheet.matrix.map(sheet.region).boundingRect());
        }
    }

    const QTransform translation = QTransform::fromTranslate(PDFSheetStitchHelper::MARGIN - bounds.left(), PDFSheetStitchHelper::MARGIN - bounds.top());
    for (PDFSheetStitchSheet& sheet : layout.sheets)
    {
        if (sheet.isPlaced)
        {
            sheet.matrix = sheet.matrix * translation;
        }
    }
    layout.bounds = QRectF(0.0, 0.0, bounds.width() + 2.0 * PDFSheetStitchHelper::MARGIN, bounds.height() + 2.0 * PDFSheetStitchHelper::MARGIN);

    return layout;
}

PDFDocument PDFSheetStitch::createDocument(const PDFDocument* document,
                                           const PDFSheetStitchLayout& layout,
                                           const QString& sourceFileName,
                                           const QString& title)
{
    if (!document || !layout.isValid())
    {
        throw PDFException(PDFTranslationContext::tr("No sheets are joined by matchlines."));
    }

    const PDFCatalog* catalog = document->getCatalog();
    const PDFObjectStorage& storage = document->getStorage();
    const QStringList sheetNames = PDFMarkupsList::getSheetNames(document);

    std::vector<size_t> placedSheets;
    for (size_t i = 0; i < layout.sheets.size(); ++i)
    {
        if (layout.sheets[i].isPlaced)
        {
            placedSheets.push_back(i);
        }
    }

    // 1) Objects copied from the source document at once, so the shared objects
    //    (fonts, images) are copied only once: resources and groups of the pages,
    //    viewports of the pages, optional content properties
    std::vector<PDFObject> objectsToCopy;
    std::vector<std::vector<PDFViewport>> viewports;
    std::vector<std::vector<PDFObject>> viewportObjects;
    for (const size_t sheetIndex : placedSheets)
    {
        const PDFSheetStitchSheet& sheet = layout.sheets[sheetIndex];
        const PDFPage* page = catalog->getPage(sheet.pageIndex);
        const PDFDictionary* pageDictionary = storage.getDictionaryFromObject(PDFObject::createReference(page->getPageReference()));

        PDFDictionaryBuilder entries;
        entries.setEntry(PDFInplaceOrMemoryString("Resources"), page->getResources());
        if (pageDictionary && pageDictionary->hasKey("Group"))
        {
            entries.setEntry(PDFInplaceOrMemoryString("Group"), pageDictionary->get("Group"));
        }

        // Viewports of the stitched page: the viewport of the drawing (its scale) covers the whole
        // region of the sheet (it can be smaller than the drawing), scale regions drawn by the user
        // are kept. Other viewports (the whole sheet, insets) are left out.
        std::vector<PDFViewport> pageViewports;
        std::vector<PDFObject> pageViewportObjects;
        if (pageDictionary)
        {
            const PDFObject& viewportArrayObject = storage.getObject(pageDictionary->get("VP"));
            const QRectF regionBounds = sheet.region.boundingRect();
            if (viewportArrayObject.isArray())
            {
                const PDFArray* viewportArray = viewportArrayObject.getArray();
                const std::vector<PDFViewport> allViewports = PDFViewport::parseViewports(&storage, viewportArrayObject);
                const QRectF viewportArea = getDrawingArea(document, sheet.pageIndex);
                const PDFReal viewportAreaSize = viewportArea.width() * viewportArea.height();

                // Viewport of the drawing first
                std::vector<PDFViewport> drawingViewports;
                for (const PDFViewport& viewport : allViewports)
                {
                    const QRectF box = viewport.getBoundingBox().normalized();
                    if (viewport.getMeasure().isValid() && !viewport.isUserRegion() && box.width() * box.height() <= 1.05 * viewportAreaSize)
                    {
                        drawingViewports.push_back(viewport);
                    }
                }
                if (const PDFViewport* drawingViewport = PDFViewport::findViewportForPoint(drawingViewports, viewportArea.center()))
                {
                    if (drawingViewport->getIndex() < viewportArray->getCount())
                    {
                        pageViewports.push_back(*drawingViewport);
                        pageViewportObjects.push_back(viewportArray->getItem(drawingViewport->getIndex()));
                    }
                }

                for (const PDFViewport& viewport : allViewports)
                {
                    if (viewport.isUserRegion() && viewport.getMeasure().isValid() && viewport.getBoundingBox().normalized().intersects(regionBounds) && viewport.getIndex() < viewportArray->getCount())
                    {
                        pageViewports.push_back(viewport);
                        pageViewportObjects.push_back(viewportArray->getItem(viewport.getIndex()));
                    }
                }
            }
        }

        PDFArrayBuilder viewportArrayBuilder;
        for (const PDFObject& object : pageViewportObjects)
        {
            viewportArrayBuilder.appendItem(object);
        }
        entries.setEntry(PDFInplaceOrMemoryString("VP"), PDFObject::createArray(std::move(viewportArrayBuilder)));

        viewports.push_back(std::move(pageViewports));
        viewportObjects.push_back(std::move(pageViewportObjects));
        objectsToCopy.push_back(PDFObject::createDictionary(std::move(entries)));
    }

    const PDFDictionary* trailer = document->getTrailerDictionary();
    const PDFDictionary* sourceCatalog = trailer ? document->getDictionaryFromObject(trailer->get("Root")) : nullptr;
    const bool hasOptionalContent = sourceCatalog && sourceCatalog->hasKey("OCProperties");
    if (hasOptionalContent)
    {
        objectsToCopy.push_back(sourceCatalog->get("OCProperties"));
    }

    PDFDocumentBuilder builder;
    const std::vector<PDFObject> copiedObjects = builder.copyFrom(objectsToCopy, storage, false);
    const PDFObjectStorage* newStorage = builder.getStorage();

    // 2) Form XObjects of the sheets
    const QRectF pageRect = layout.bounds;
    const PDFObjectReference pageReference = builder.appendPage(pageRect);

    PDFDictionaryBuilder xobjects;
    QByteArray content;
    std::vector<PDFObject> newViewports;
    std::vector<PDFObject> newUserViewports;

    PDFObjectFactory sheetsFactory;
    sheetsFactory.beginArray();

    for (size_t i = 0; i < placedSheets.size(); ++i)
    {
        const PDFSheetStitchSheet& sheet = layout.sheets[placedSheets[i]];
        const PDFPage* page = catalog->getPage(sheet.pageIndex);
        const PDFDictionary* copiedEntries = copiedObjects[i].getDictionary();

        PDFDictionaryBuilder formDictionary;
        formDictionary.setEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
        formDictionary.setEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Form"));
        formDictionary.setEntry(PDFInplaceOrMemoryString("BBox"), PDFSheetStitchHelper::createRectangle(page->getMediaBox()));
        if (copiedEntries)
        {
            formDictionary.setEntry(PDFInplaceOrMemoryString("Resources"), copiedEntries->get("Resources"));
            if (copiedEntries->hasKey("Group"))
            {
                formDictionary.setEntry(PDFInplaceOrMemoryString("Group"), copiedEntries->get("Group"));
            }
        }

        QByteArray formContent = PDFFlateDecodeFilter::compress(PDFSheetStitchHelper::getPageContent(document, page));
        formDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(formContent.size()));
        formDictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
        const PDFObjectReference formReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(formDictionary), std::move(formContent))));

        const QByteArray formName = QStringLiteral("Sheet%1").arg(i + 1).toLatin1();
        xobjects.setEntry(PDFInplaceOrMemoryString(formName), PDFObject::createReference(formReference));

        // Region of the sheet in the stitched page clips the form
        const QPolygonF region = sheet.matrix.map(sheet.region);
        QStringList commands;
        commands << QStringLiteral("q");
        for (qsizetype j = 0; j < region.size(); ++j)
        {
            commands << QStringLiteral("%1 %2 %3").arg(PDFSheetStitchHelper::formatNumber(region[j].x()), PDFSheetStitchHelper::formatNumber(region[j].y()), j == 0 ? QStringLiteral("m") : QStringLiteral("l"));
        }
        commands << QStringLiteral("h W n");
        const QTransform& m = sheet.matrix;
        commands << QStringLiteral("%1 %2 %3 %4 %5 %6 cm").arg(PDFSheetStitchHelper::formatNumber(m.m11()), PDFSheetStitchHelper::formatNumber(m.m12()),
                                                                PDFSheetStitchHelper::formatNumber(m.m21()), PDFSheetStitchHelper::formatNumber(m.m22()),
                                                                PDFSheetStitchHelper::formatNumber(m.dx()), PDFSheetStitchHelper::formatNumber(m.dy()));
        commands << QStringLiteral("/%1 Do").arg(QString::fromLatin1(formName));
        commands << QStringLiteral("Q");
        content.append(commands.join(QChar('\n')).toLatin1());
        content.append('\n');

        // Viewports transformed into the stitched page
        const PDFObject& copiedViewportsObject = copiedEntries ? newStorage->getObject(copiedEntries->get("VP")) : PDFObject();
        const PDFArray* copiedViewports = copiedViewportsObject.isArray() ? copiedViewportsObject.getArray() : nullptr;
        for (size_t j = 0; copiedViewports && j < viewports[i].size() && j < copiedViewports->getCount(); ++j)
        {
            const PDFDictionary* viewportDictionary = newStorage->getDictionaryFromObject(copiedViewports->getItem(j));
            if (!viewportDictionary)
            {
                continue;
            }

            // Viewport of the drawing covers the region of the sheet, scale regions are clipped by it
            const bool isUserRegion = viewports[i][j].isUserRegion();
            const QRectF regionBounds = sheet.region.boundingRect();
            const QRectF box = isUserRegion ? viewports[i][j].getBoundingBox().normalized().intersected(regionBounds) : regionBounds;
            PDFDictionaryBuilder viewportBuilder(*viewportDictionary);
            viewportBuilder.setEntry(PDFInplaceOrMemoryString("BBox"), PDFSheetStitchHelper::createRectangle(sheet.matrix.mapRect(box)));
            viewportBuilder.setEntry(PDFInplaceOrMemoryString("Measure"), PDFSheetStitchHelper::scaleMeasure(newStorage, viewportDictionary->get("Measure"), sheet.scale));
            (isUserRegion ? newUserViewports : newViewports).push_back(PDFObject::createDictionary(std::move(viewportBuilder)));
        }

        // Description of the sheet for the write back. The pages of the source document can
        // be moved later, so the sheet is identified by its name and its page object too.
        sheetsFactory.beginDictionary();
        sheetsFactory.beginDictionaryItem("Page");
        sheetsFactory << sheet.pageIndex;
        sheetsFactory.endDictionaryItem();
        sheetsFactory.beginDictionaryItem("PageObject");
        sheetsFactory << catalog->getPage(size_t(sheet.pageIndex))->getPageReference().objectNumber;
        sheetsFactory.endDictionaryItem();
        const QString sheetName = sheetNames.value(qsizetype(sheet.pageIndex));
        if (!sheetName.isEmpty() && sheetName != PDFSheetStitchHelper::getDefaultSheetName(sheet.pageIndex))
        {
            sheetsFactory.beginDictionaryItem("SheetName");
            sheetsFactory << sheetName;
            sheetsFactory.endDictionaryItem();
        }
        sheetsFactory.beginDictionaryItem("Name");
        sheetsFactory << sheet.name;
        sheetsFactory.endDictionaryItem();
        sheetsFactory.beginDictionaryItem("Matrix");
        sheetsFactory.beginArray();
        for (PDFReal value : { m.m11(), m.m12(), m.m21(), m.m22(), m.dx(), m.dy() })
        {
            sheetsFactory << value;
        }
        sheetsFactory.endArray();
        sheetsFactory.endDictionaryItem();
        sheetsFactory.beginDictionaryItem("Scale");
        sheetsFactory << sheet.scale;
        sheetsFactory.endDictionaryItem();
        sheetsFactory.beginDictionaryItem("Region");
        sheetsFactory.beginArray();
        for (const QPointF& point : region)
        {
            sheetsFactory << point.x();
            sheetsFactory << point.y();
        }
        sheetsFactory.endArray();
        sheetsFactory.endDictionaryItem();
        sheetsFactory.endDictionary();
    }
    sheetsFactory.endArray();

    QByteArray compressedContent = PDFFlateDecodeFilter::compress(content);
    PDFDictionaryBuilder contentDictionary;
    contentDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(compressedContent.size()));
    contentDictionary.setEntry(PDFInplaceOrMemoryString("Filter"), PDFObject::createName("FlateDecode"));
    const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(contentDictionary), std::move(compressedContent))));

    PDFDictionaryBuilder resources;
    resources.setEntry(PDFInplaceOrMemoryString("XObject"), PDFObject::createDictionary(std::move(xobjects)));

    PDFObjectFactory stitchFactory;
    stitchFactory.beginDictionary();
    stitchFactory.beginDictionaryItem("Source");
    stitchFactory << sourceFileName;
    stitchFactory.endDictionaryItem();
    stitchFactory.beginDictionaryItem("SourceID");
    stitchFactory << PDFSheetStitchHelper::getDocumentId(document);
    stitchFactory.endDictionaryItem();
    stitchFactory.beginDictionaryItem("SourcePages");
    stitchFactory << PDFInteger(catalog->getPageCount());
    stitchFactory.endDictionaryItem();
    stitchFactory.beginDictionaryItem("ID");
    stitchFactory << QUuid::createUuid().toString(QUuid::WithoutBraces);
    stitchFactory.endDictionaryItem();
    stitchFactory.beginDictionaryItem("Sheets");
    stitchFactory << sheetsFactory.takeObject();
    stitchFactory.endDictionaryItem();
    stitchFactory.endDictionary();

    PDFDictionaryBuilder pageEntries;
    pageEntries.setEntry(PDFInplaceOrMemoryString("Contents"), PDFObject::createReference(contentReference));
    pageEntries.setEntry(PDFInplaceOrMemoryString("Resources"), PDFObject::createDictionary(std::move(resources)));
    // Scale regions of the user win over the viewports of the drawings
    newViewports.insert(newViewports.end(), newUserViewports.begin(), newUserViewports.end());
    if (!newViewports.empty())
    {
        pageEntries.setEntry(PDFInplaceOrMemoryString("VP"), PDFSheetStitchHelper::createArray(newViewports));
    }
    pageEntries.setEntry(PDFInplaceOrMemoryString(STITCH_KEY), stitchFactory.takeObject());
    builder.mergeTo(pageReference, PDFObject::createDictionary(std::move(pageEntries)));

    // 3) Layers of the sheets
    if (hasOptionalContent)
    {
        const PDFObject& properties = copiedObjects.back();
        const PDFObjectReference propertiesReference = properties.isReference() ? properties.getReference() : builder.addObject(properties);
        builder.setCatalogOptionalContentProperties(propertiesReference);
    }

    builder.setDocumentTitle(title);
    return builder.build();
}

PDFSheetStitchGeometry PDFSheetStitch::createGeometry(const PDFDocument* document,
                                                      PDFInteger pageIndex,
                                                      const PDFFontCache* fontCache,
                                                      const PDFICCProfileCache* iccProfileCache,
                                                      const PDFCMS* cms,
                                                      const PDFOptionalContentActivity* optionalContentActivity,
                                                      const PDFMeshQualitySettings& meshQualitySettings)
{
    PDFRenderer renderer(document, fontCache, iccProfileCache, cms, optionalContentActivity, PDFRenderer::getDefaultFeatures(), meshQualitySettings);
    PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, size_t(pageIndex));
    return PDFSheetStitchGeometry::create(&compiledPage);
}

PDFSheetStitchInfo PDFSheetStitch::getStitchInfo(const PDFDocument* stitchedDocument)
{
    PDFSheetStitchInfo info;
    if (!stitchedDocument || stitchedDocument->getCatalog()->getPageCount() == 0)
    {
        return info;
    }

    const PDFPage* page = stitchedDocument->getCatalog()->getPage(0);
    const PDFDictionary* pageDictionary = stitchedDocument->getDictionaryFromObject(PDFObject::createReference(page->getPageReference()));
    const PDFDictionary* stitch = pageDictionary ? stitchedDocument->getDictionaryFromObject(pageDictionary->get(STITCH_KEY)) : nullptr;
    if (!stitch)
    {
        return info;
    }

    PDFDocumentDataLoaderDecorator loader(stitchedDocument);
    info.sourceFileName = loader.readTextStringFromDictionary(stitch, "Source", QString());
    info.id = loader.readTextStringFromDictionary(stitch, "ID", QString());
    info.sourceId = loader.readTextStringFromDictionary(stitch, "SourceID", QString());
    info.sourcePageCount = loader.readIntegerFromDictionary(stitch, "SourcePages", 0);
    if (info.id.isEmpty())
    {
        // Stitched pages of the first version have no identifier
        info.id = info.sourceFileName;
    }

    const PDFObject& sheetsObject = stitchedDocument->getObject(stitch->get("Sheets"));
    if (!sheetsObject.isArray())
    {
        return info;
    }

    for (const PDFObject& sheetObject : *sheetsObject.getArray())
    {
        const PDFDictionary* sheetDictionary = stitchedDocument->getDictionaryFromObject(sheetObject);
        if (!sheetDictionary)
        {
            continue;
        }

        PDFSheetStitchSource sheet;
        sheet.pageIndex = loader.readIntegerFromDictionary(sheetDictionary, "Page", -1);
        sheet.pageObject = loader.readIntegerFromDictionary(sheetDictionary, "PageObject", 0);
        sheet.name = loader.readTextStringFromDictionary(sheetDictionary, "Name", QString());
        sheet.sheetName = loader.readTextStringFromDictionary(sheetDictionary, "SheetName", QString());
        sheet.scale = loader.readNumberFromDictionary(sheetDictionary, "Scale", 1.0);

        const std::vector<PDFReal> matrix = loader.readNumberArrayFromDictionary(sheetDictionary, "Matrix");
        if (matrix.size() == 6)
        {
            sheet.matrix = QTransform(matrix[0], matrix[1], matrix[2], matrix[3], matrix[4], matrix[5]);
        }

        const std::vector<PDFReal> region = loader.readNumberArrayFromDictionary(sheetDictionary, "Region");
        for (size_t i = 0; i + 1 < region.size(); i += 2)
        {
            sheet.region << QPointF(region[i], region[i + 1]);
        }

        if (sheet.pageIndex >= 0 && sheet.region.size() >= 3 && matrix.size() == 6 && sheet.matrix.isInvertible() && sheet.scale > 0.0)
        {
            info.sheets.push_back(std::move(sheet));
        }
    }

    return info;
}

std::vector<std::vector<QPointF>> PDFSheetStitch::clipPolyline(const std::vector<QPointF>& points, const QPolygonF& region, bool closed)
{
    std::vector<std::vector<QPointF>> result;
    if (points.size() < 2 || region.size() < 3)
    {
        return result;
    }

    constexpr PDFReal EPSILON = 1e-6;
    std::vector<QPointF> current;
    auto flush = [&]()
    {
        if (current.size() >= 2)
        {
            result.push_back(std::move(current));
        }
        current.clear();
    };

    const size_t pointCount = points.size();
    const size_t segmentCount = closed ? pointCount : pointCount - 1;
    for (size_t i = 0; i < segmentCount; ++i)
    {
        const QPointF a = points[i];
        const QPointF b = points[(i + 1) % pointCount];
        const QLineF segment(a, b);
        const PDFReal lengthSquared = QPointF::dotProduct(b - a, b - a);
        if (lengthSquared < EPSILON * EPSILON)
        {
            continue;
        }

        // Parameters of the crossings of the segment with the edges of the region
        std::vector<PDFReal> parameters = { 0.0, 1.0 };
        for (qsizetype j = 0; j < region.size(); ++j)
        {
            const QLineF edge(region[j], region[(j + 1) % region.size()]);
            QPointF intersection;
            if (segment.intersects(edge, &intersection) == QLineF::BoundedIntersection)
            {
                parameters.push_back(std::clamp(QPointF::dotProduct(intersection - a, b - a) / lengthSquared, 0.0, 1.0));
            }
        }
        std::sort(parameters.begin(), parameters.end());

        for (size_t k = 0; k + 1 < parameters.size(); ++k)
        {
            const PDFReal t0 = parameters[k];
            const PDFReal t1 = parameters[k + 1];
            if (t1 - t0 < 1e-9)
            {
                continue;
            }

            const QPointF middle = segment.pointAt(0.5 * (t0 + t1));
            if (region.containsPoint(middle, Qt::OddEvenFill))
            {
                const QPointF start = segment.pointAt(t0);
                if (!current.empty() && QLineF(current.back(), start).length() > EPSILON)
                {
                    flush();
                }
                if (current.empty())
                {
                    current.push_back(start);
                }
                current.push_back(segment.pointAt(t1));
            }
            else
            {
                flush();
            }
        }
    }
    flush();

    // A closed polyline crossing the region: the last part continues by the first one
    if (closed && result.size() >= 2 && QLineF(result.back().back(), result.front().front()).length() <= EPSILON)
    {
        std::vector<QPointF> joined = std::move(result.back());
        joined.insert(joined.end(), std::next(result.front().begin()), result.front().end());
        result.pop_back();
        result.front() = std::move(joined);
    }

    return result;
}

PDFSheetStitchWriteBack PDFSheetStitch::writeBack(const PDFDocument* stitchedDocument, const PDFDocument* sourceDocument)
{
    PDFSheetStitchInfo info = getStitchInfo(stitchedDocument);
    if (!info.isValid())
    {
        throw PDFException(PDFTranslationContext::tr("The document is not a page of stitched sheets."));
    }

    if (!sourceDocument)
    {
        throw PDFException(PDFTranslationContext::tr("The document with the sheets is not available."));
    }

    const PDFCatalog* sourceCatalog = sourceDocument->getCatalog();
    PDFSheetStitchHelper::updateSheetPages(info, sourceDocument);

    PDFSheetStitchWriteBack result;
    PDFDocumentModifier modifier(sourceDocument);
    PDFDocumentBuilder* builder = modifier.getBuilder();

    // 1) Markups of an earlier write back of the same stitched page are removed. They are
    //    looked for on all pages, a copy of a sheet or an earlier write back to a wrong
    //    page would be counted twice.
    PDFDocumentDataLoaderDecorator sourceLoader(sourceDocument);
    for (size_t pageIndex = 0; pageIndex < sourceCatalog->getPageCount(); ++pageIndex)
    {
        const PDFPage* page = sourceCatalog->getPage(pageIndex);
        for (const PDFObjectReference& annotation : page->getAnnotations())
        {
            const PDFDictionary* dictionary = sourceDocument->getDictionaryFromObject(sourceDocument->getObjectByReference(annotation));
            if (dictionary && dictionary->hasKey(STITCH_ORIGIN_KEY) && sourceLoader.readTextStringFromDictionary(dictionary, STITCH_ORIGIN_KEY, QString()) == info.id)
            {
                builder->removeAnnotation(page->getPageReference(), annotation);
                ++result.removedCount;
            }
        }
    }

    // 2) Markups of the stitched page are copied to the sheets
    std::set<PDFInteger> changedPages;
    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(stitchedDocument);
    const PDFMarkupsListItems items = PDFMarkupsList::collect(stitchedDocument);
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.pageIndex != 0)
        {
            continue;
        }

        PDFAnnotationPtr annotation = PDFAnnotation::parse(&stitchedDocument->getStorage(), item.annotation);
        if (!annotation)
        {
            ++result.skippedCount;
            continue;
        }

        struct Piece
        {
            size_t sheet = 0;
            std::vector<QPointF> points;    ///< Points of the part in the stitched page (empty = whole markup)
        };
        std::vector<Piece> pieces;

        const AnnotationType type = annotation->getType();
        const bool isPolygon = type == AnnotationType::Polygon && item.kind != PDFMarkupKind::Cloud;
        const bool isSplittable = (type == AnnotationType::Line || type == AnnotationType::Polyline || isPolygon) &&
                                  !PDFAnnotationManipulator::isAngularMeasurement(annotation.get());
        const PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.get());
        const bool isLengthPolyline = type == AnnotationType::Polyline && polygonalAnnotation && polygonalAnnotation->getIntent() == PDFPolygonalGeometryAnnotation::Intent::Dimension;
        const PDFAnnotationManipulator::EditablePoints editablePoints = isSplittable ? PDFAnnotationManipulator::getEditablePoints(annotation.get()) : PDFAnnotationManipulator::EditablePoints();

        if (editablePoints.isValid() && !editablePoints.isStrokePoints())
        {
            const std::vector<QPointF>& points = editablePoints.points;
            int commonSheet = PDFSheetStitchHelper::findSheet(info.sheets, points.front());
            for (const QPointF& point : points)
            {
                if (commonSheet != -1 && !info.sheets[commonSheet].region.containsPoint(point, Qt::OddEvenFill))
                {
                    commonSheet = -1;
                }
            }

            if (commonSheet != -1)
            {
                pieces.push_back(Piece{ size_t(commonSheet), std::vector<QPointF>() });
            }
            else
            {
                for (size_t i = 0; i < info.sheets.size(); ++i)
                {
                    std::vector<std::vector<QPointF>> parts = isPolygon ? PDFSheetStitchHelper::clipPolygon(points, info.sheets[i].region)
                                                                        : clipPolyline(points, info.sheets[i].region, false);
                    for (std::vector<QPointF>& part : parts)
                    {
                        if (type == AnnotationType::Line && part.size() > 2)
                        {
                            part = { part.front(), part.back() };
                        }
                        pieces.push_back(Piece{ i, std::move(part) });
                    }
                }
            }
        }
        else
        {
            const int sheet = PDFSheetStitchHelper::findSheet(info.sheets, item.rectangle.center());
            if (sheet != -1)
            {
                pieces.push_back(Piece{ size_t(sheet), std::vector<QPointF>() });
            }
        }

        if (pieces.empty())
        {
            ++result.skippedCount;
            continue;
        }

        const PDFAnnotationManipulator::SerializedAnnotations serialized = PDFAnnotationManipulator::deserializeAnnotations(PDFAnnotationManipulator::serializeAnnotations(stitchedDocument, { item.annotation }));
        if (!serialized.isValid())
        {
            ++result.skippedCount;
            continue;
        }

        for (const Piece& piece : pieces)
        {
            const PDFSheetStitchSource& sheet = info.sheets[piece.sheet];
            const PDFObjectReference targetPage = sourceCatalog->getPage(sheet.pageIndex)->getPageReference();
            const std::vector<PDFObjectReference> inserted = PDFAnnotationManipulator::insertAnnotations(builder, targetPage, serialized, QPointF());
            if (inserted.empty())
            {
                continue;
            }

            const PDFObjectReference copy = inserted.front();

            // Measure of the stitched page is the measure of the sheet divided by the scale of the sheet
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem(STITCH_ORIGIN_KEY);
            factory << info.id;
            factory.endDictionaryItem();
            factory.endDictionary();
            builder->mergeTo(copy, factory.takeObject());

            if (!qFuzzyCompare(sheet.scale, 1.0))
            {
                const PDFObjectStorage* storage = builder->getStorage();
                const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObjectByReference(copy));
                if (dictionary && dictionary->hasKey("Measure"))
                {
                    PDFDictionaryBuilder dictionaryBuilder(*dictionary);
                    dictionaryBuilder.setEntry(PDFInplaceOrMemoryString("Measure"), PDFSheetStitchHelper::scaleMeasure(storage, dictionary->get("Measure"), 1.0 / sheet.scale));
                    builder->setObject(copy, PDFObject::createDictionary(std::move(dictionaryBuilder)));
                }
            }

            const QTransform toSheet = sheet.matrix.inverted();
            PDFAnnotationManipulator::transformAnnotation(builder, copy, toSheet);
            if (!piece.points.empty())
            {
                // Each part of an area has only its parts of the cutouts (islands). With all
                // the cutouts of the area in each part an island would be subtracted from
                // the area once for each sheet. The cutouts are set before the points:
                // the area with less cutouts is never negative, so the measured value
                // in the text is followed in both steps.
                if (isPolygon && polygonalAnnotation && !polygonalAnnotation->getCutouts().empty())
                {
                    PDFAnnotationManipulator::setCutouts(builder, copy, PDFSheetStitchHelper::clipCutouts(polygonalAnnotation->getCutouts(), piece.points, toSheet));
                }

                // The homerun of a run and other quantities of the whole markup belong to its first part
                if (&piece != &pieces.front())
                {
                    PDFSheetStitchHelper::clearQuantitiesOfWholeMarkup(builder, copy, columns);
                }

                // A part of three points of a measured polyline is still a length, not an angle
                if (isLengthPolyline && piece.points.size() == 3)
                {
                    PDFObjectFactory lengthFactory;
                    lengthFactory.beginDictionary();
                    lengthFactory.beginDictionaryItem(PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY);
                    lengthFactory << WrapName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH);
                    lengthFactory.endDictionaryItem();
                    lengthFactory.endDictionary();
                    builder->mergeTo(copy, lengthFactory.takeObject());
                }

                std::vector<QPointF> sheetPoints;
                sheetPoints.reserve(piece.points.size());
                for (const QPointF& point : piece.points)
                {
                    sheetPoints.push_back(toSheet.map(point));
                }
                PDFAnnotationManipulator::setEditablePoints(builder, copy, sheetPoints);
            }

            changedPages.insert(sheet.pageIndex);
            ++result.createdCount;
        }

        ++result.markupCount;
        if (pieces.size() > 1)
        {
            ++result.splitCount;
        }
    }

    result.pageIndices.assign(changedPages.begin(), changedPages.end());
    if (result.createdCount > 0 || result.removedCount > 0)
    {
        modifier.markAnnotationsChanged();
        if (modifier.finalize())
        {
            result.document = modifier.getDocument();
        }
    }

    return result;
}

}   // namespace pdf
