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

#include "fixtureblockfinder.h"
#include "pdfoperationcontrol.h"

#include <QLineF>
#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>

namespace pdfplugin
{

/// Helper functions of the search of the blocks
class FixtureBlockFinderHelper
{
public:
    FixtureBlockFinderHelper() = delete;

    using Path = FixtureBlockFinder::Path;
    using Drawing = FixtureBlockFinder::Drawing;
    using Block = FixtureBlockFinder::Block;
    using Match = FixtureBlockFinder::Match;

    /// Rotation (with a mirroring) and translation in the plane
    struct Motion
    {
        double cos = 1.0;
        double sin = 0.0;
        double dx = 0.0;
        double dy = 0.0;
        bool mirrored = false;

        QPointF map(const QPointF& point) const
        {
            const double x = mirrored ? -point.x() : point.x();
            return QPointF(cos * x - sin * point.y() + dx, sin * x + cos * point.y() + dy);
        }
    };

    /// Paths of the drawing grouped by the places of their centers
    class PathCenters
    {
    public:
        /// \param drawing Paths of the page
        /// \param cellSize Size of the groups
        explicit PathCenters(const Drawing& drawing, double cellSize);

        /// Returns the paths with the center near the point (within the cell size)
        std::vector<int> getPaths(const QPointF& point) const;

    private:
        qint64 getCell(double value) const { return qint64(std::floor(value / m_cellSize)); }
        static quint64 getKey(qint64 x, qint64 y) { return (quint64(quint32(qint32(x))) << 32) | quint32(qint32(y)); }

        double m_cellSize = 1.0;
        std::unordered_map<quint64, std::vector<int>> m_cells;
    };

    /// Paths of the drawing corresponding to the paths of the block
    struct Assignment
    {
        std::vector<int> indices;

        /// Paths found far from the others in the order of the drawing
        std::vector<int> farIndices;

        double length = 0.0;
    };

    static QRectF getRect(const std::vector<QPointF>& points);
    static Path createPath(const pdf::PDFPrecompiledPage::VectorPath& path);

    /// Returns the motion moving the points to the other points (least squares)
    static std::optional<Motion> createMotion(const std::vector<std::pair<QPointF, QPointF>>& points, bool mirrored);

    /// Returns true, if the moved path of the block is the path of the drawing
    static bool isSamePath(const Path& blockPath, const Path& path, const Motion& motion, double tolerance);

    /// Finds the moved paths of the block in the drawing between the indices. A path
    /// not found there is searched at its place in the whole drawing, if the paths
    /// are given: a CAD program can draw some lines of the copies later (the poles
    /// of all fixtures after their heads), but the copy looks the same.
    static Assignment assign(const Block& block, const Drawing& drawing, const PathCenters* pathCenters, const Motion& motion, double tolerance, int begin, int end);

    static Block createBlock(const Drawing& drawing, const std::vector<int>& indices, double tolerance);

    /// Returns true, if the block has enough lines for a symbol and lies in the middle
    /// of the rectangle of the sample
    static bool isInCenterOfSample(const Block& block, const QRectF& sampleRect);

    /// Returns true, if the block is a whole symbol, not a part of another shape
    /// \param block Block
    /// \param indices Indices of the paths of the block in the drawing
    /// \param groups Indices of all paths in the rectangle
    /// \param drawing Drawing
    static bool isWholeSymbol(const Block& block, const std::vector<int>& indices, const std::vector<std::vector<int>>& groups, const Drawing& drawing);

    /// Place, where the block or a part of it was found
    struct Candidate
    {
        Match match;

        /// Indices of the paths of the drawing for each path of the block (-1 = not found)
        std::vector<int> indices;

        /// The same indices sorted, without the missing ones and without the paths
        /// drawn far from the others (the place in the order of the drawing)
        std::vector<int> sortedIndices;

        /// All indices sorted, without the missing ones
        std::vector<int> allIndices;

        /// Missing lines, at whose places other lines are drawn (relative to the length
        /// of the block): a rotated small arc has other segments
        double replaced = 0.0;

        double getQuality() const { return match.score - match.extra - (match.mirrored ? 1.0e-6 : 0.0); }

        /// The lines of the block were found, some of them can be replaced
        bool isComplete() const { return match.score >= MINIMAL_COMPLETE_SCORE && match.score + replaced >= COMPLETE_SCORE; }

        /// There are no lines between them, except of the replaced ones
        bool isExact() const { return isComplete() && match.score + match.extra <= 1.0 + MAXIMAL_EXTRA; }
    };

    /// Lines drawn just before and after the lines of the found block and between
    /// them, which touch it
    struct AttachedLines
    {
        /// Length of all lines in the colors of the block
        double length = 0.0;

        /// Length of the lines, which look like a line of the block (the second
        /// head of a double head)
        double similarLength = 0.0;

        /// There is a filled shape, which changes the look of the symbol
        bool hasFill = false;

        /// Another copy of the block is attached (more heads of a pole, but also two
        /// symbols next to each other)
        bool hasCopy = false;

        /// Positions of the lines in the order of the drawing relative to the block
        std::vector<int> positions;
    };

    /// Returns true, if the paths have the same shape, except of the position
    static bool isSimilarPath(const Path& left, const Path& right, double tolerance);

    /// Returns true, if both paths are stroked or filled by the same color
    static bool isSameColor(const Path& left, const Path& right);

    static std::vector<Candidate> findCandidates(const Block& block, const Drawing& drawing, const FixtureBlockFinder::Settings& settings, const pdf::PDFOperationControl* control);
    static std::optional<Candidate> createCandidate(const Block& block, const Drawing& drawing, const PathCenters& pathCenters, Motion motion, int begin, int end);

    /// Returns the lines attached to the found block. Lines of the other copies
    /// of the block (without a common line) are not among them, and also lines drawn
    /// over the lines of the block, when it is drawn in another way.
    static AttachedLines getAttachedLines(const Block& block, const Drawing& drawing, const Candidate& candidate, const std::vector<Candidate>& candidates, bool isDrawnInOtherWay);

    /// Returns true, if all points of the path (in the coordinates of the block) lie
    /// on the lines of the block
    static bool isOnLinesOfBlock(const Block& block, const Path& path, const QTransform& transform);

    /// Paths of the block, by which it is searched
    static constexpr size_t MAXIMAL_ANCHORS = 8;

    /// Paths of the drawing similar to the anchors. When they are more frequent,
    /// less anchors are used, and a block of such lines only is not searched.
    static constexpr size_t MAXIMAL_ANCHOR_PATHS = 20000;

    /// Simpler symbols are not searched, their lines are everywhere in the drawing
    static constexpr size_t MINIMAL_PATHS = 4;
    static constexpr size_t MINIMAL_POINTS = 12;

    /// Part of the lines of the block, which must be found
    static constexpr double MINIMAL_SCORE = 0.35;

    /// Part of the lines of the block found in its copy, with the lines, which
    /// replace the missing ones, and without them
    static constexpr double COMPLETE_SCORE = 0.95;
    static constexpr double MINIMAL_COMPLETE_SCORE = 0.8;

    /// A copy, some of whose lines are drawn in another way (as outlines of thick lines):
    /// part of the lines found in it, and part of the missing lines, at whose places something is drawn
    static constexpr double MINIMAL_SCORE_OF_OTHER_WAY = 0.6;
    static constexpr double DRAWN_PART_OF_OTHER_WAY = 0.95;

    /// Distance of a line from the line, which it replaces, relative to the size of the block
    static constexpr double MAXIMAL_REPLACED_DISTANCE = 0.1;

    /// Other lines between the lines of the block in its copy
    static constexpr double MAXIMAL_EXTRA = 0.1;

    /// Lines attached to a copy of the block, from which it can be a part of a larger
    /// symbol, and lines similar to the lines of the block, from which it surely is
    static constexpr double MAXIMAL_ATTACHED = 0.1;
    static constexpr double MAXIMAL_SIMILAR_ATTACHED = 0.25;

    /// Number of the blocks drawn before and after a copy, between which the attached lines are searched
    static constexpr int MAXIMAL_ATTACHED_BLOCKS = 4;

    /// Area of a filled shape, which changes the look of the symbol (relative to the area of the block)
    static constexpr double MINIMAL_FILL = 0.1;

    /// Size of the block relative to the rectangle of the sample
    static constexpr double MINIMAL_SIZE = 0.3;

    /// Distance of the block from the center of the rectangle of the sample relative to its size
    static constexpr double MAXIMAL_OFFSET_FROM_CENTER = 0.1;

    /// Lines of the block, which can be cut by the rectangle of the sample
    static constexpr double MAXIMAL_CUT = 0.1;

    /// Part of the lines in the rectangle of the sample or at least at the place of
    /// the symbol, which belong to it
    static constexpr double MINIMAL_PART_OF_SAMPLE = 0.3;

    /// Number of the copies of the block, from which the sample doesn't hold a line
    /// drawn by chance just before or after the symbol
    static constexpr size_t MINIMAL_COPIES = 2;

    /// Number of the places with the same missing or added lines, from which the places are
    /// another symbol, not a copy with a line changed by the drawing around it
    static constexpr size_t MINIMAL_REPEATED = 3;

    /// Paths of other shapes drawn between the paths of a block
    static constexpr int MAXIMAL_GAP = 3;

    /// Inaccuracy of the place, at which the drawn lines are searched (relative to
    /// the size of the block, in degrees)
    static constexpr double MAXIMAL_SHIFT = 0.15;
    static constexpr double MAXIMAL_TURN = 6.0;

    /// Number of the points of the block, at which the drawn lines are searched
    static constexpr int DRAWN_POINTS = 64;

    /// Number of the cells, in which a line of the drawing is registered
    static constexpr int MAXIMAL_CELLS_OF_LINE = 20000;

    /// Cosine of the angle between a line of the block and the drawn line
    static constexpr double MINIMAL_DIRECTION_COSINE = 0.94;
};

QRectF FixtureBlockFinderHelper::getRect(const std::vector<QPointF>& points)
{
    double left = points.front().x();
    double right = left;
    double bottom = points.front().y();
    double top = bottom;
    for (const QPointF& point : points)
    {
        left = std::min(left, point.x());
        right = std::max(right, point.x());
        bottom = std::min(bottom, point.y());
        top = std::max(top, point.y());
    }
    return QRectF(QPointF(left, bottom), QPointF(right, top));
}

FixtureBlockFinder::Path FixtureBlockFinderHelper::createPath(const pdf::PDFPrecompiledPage::VectorPath& path)
{
    Path result;
    result.style = path.style;
    result.points = path.points;
    result.rect = getRect(path.points);
    for (size_t i = 1; i < path.points.size(); ++i)
    {
        const double length = QLineF(path.points[i - 1], path.points[i]).length();
        result.center += (path.points[i - 1] + path.points[i]) * (0.5 * length);
        result.length += length;
    }
    result.center = result.length > 0.0 ? result.center / result.length : path.points.front();
    return result;
}

std::optional<FixtureBlockFinderHelper::Motion> FixtureBlockFinderHelper::createMotion(const std::vector<std::pair<QPointF, QPointF>>& points, bool mirrored)
{
    QPointF sourceCenter;
    QPointF targetCenter;
    for (const auto& [source, target] : points)
    {
        sourceCenter += source;
        targetCenter += target;
    }
    sourceCenter /= double(points.size());
    targetCenter /= double(points.size());

    double dot = 0.0;
    double cross = 0.0;
    for (const auto& [source, target] : points)
    {
        QPointF a = source - sourceCenter;
        const QPointF b = target - targetCenter;
        if (mirrored)
        {
            a.setX(-a.x());
        }
        dot += a.x() * b.x() + a.y() * b.y();
        cross += a.x() * b.y() - a.y() * b.x();
    }

    const double length = std::hypot(dot, cross);
    if (length <= 0.0)
    {
        return std::nullopt;
    }

    Motion motion;
    motion.mirrored = mirrored;
    motion.cos = dot / length;
    motion.sin = cross / length;
    const QPointF center = motion.map(sourceCenter);
    motion.dx = targetCenter.x() - center.x();
    motion.dy = targetCenter.y() - center.y();
    return motion;
}

bool FixtureBlockFinderHelper::isSamePath(const Path& blockPath, const Path& path, const Motion& motion, double tolerance)
{
    auto isNear = [tolerance](const QPointF& a, const QPointF& b) { return std::abs(a.x() - b.x()) <= tolerance && std::abs(a.y() - b.y()) <= tolerance; };

    if (!isNear(motion.map(blockPath.center), path.center) || path.style != blockPath.style)
    {
        return false;
    }

    // Lines are compared by their ends, other shapes by their bounds, because
    // a circle can have a different number of segments
    if (blockPath.points.size() == 2)
    {
        const QPointF a = motion.map(blockPath.points.front());
        const QPointF b = motion.map(blockPath.points.back());
        return path.points.size() == 2 && ((isNear(a, path.points.front()) && isNear(b, path.points.back())) || (isNear(a, path.points.back()) && isNear(b, path.points.front())));
    }

    if (std::abs(path.length - blockPath.length) > std::max(2.0 * tolerance, 0.15 * blockPath.length))
    {
        return false;
    }

    std::vector<QPointF> points;
    points.reserve(blockPath.points.size());
    for (const QPointF& point : blockPath.points)
    {
        points.push_back(motion.map(point));
    }
    const QRectF rect = getRect(points);
    return isNear(rect.topLeft(), path.rect.topLeft()) && isNear(rect.bottomRight(), path.rect.bottomRight());
}

FixtureBlockFinderHelper::PathCenters::PathCenters(const Drawing& drawing, double cellSize) :
    m_cellSize(std::max(cellSize, 0.01))
{
    for (int i = 0; i < int(drawing.size()); ++i)
    {
        m_cells[getKey(getCell(drawing[i].center.x()), getCell(drawing[i].center.y()))].push_back(i);
    }
}

std::vector<int> FixtureBlockFinderHelper::PathCenters::getPaths(const QPointF& point) const
{
    std::vector<int> result;
    const qint64 cellX = getCell(point.x());
    const qint64 cellY = getCell(point.y());
    for (qint64 y = cellY - 1; y <= cellY + 1; ++y)
    {
        for (qint64 x = cellX - 1; x <= cellX + 1; ++x)
        {
            auto it = m_cells.find(getKey(x, y));
            if (it != m_cells.cend())
            {
                result.insert(result.end(), it->second.cbegin(), it->second.cend());
            }
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

FixtureBlockFinderHelper::Assignment FixtureBlockFinderHelper::assign(const Block& block, const Drawing& drawing, const PathCenters* pathCenters, const Motion& motion, double tolerance, int begin, int end)
{
    Assignment result;
    result.indices.assign(block.paths.size(), -1);
    begin = std::max(begin, 0);
    end = std::min(end, int(drawing.size()));

    // The paths are in the same order, so the next path is mostly the following one
    std::vector<bool> isUsed(std::max(end - begin, 0), false);
    int next = begin;
    for (size_t i = 0; i < block.paths.size(); ++i)
    {
        const int count = end - begin;
        for (int j = 0; j < count; ++j)
        {
            const int index = begin + (next - begin + j) % count;
            if (!isUsed[index - begin] && isSamePath(block.paths[i], drawing[index], motion, tolerance))
            {
                isUsed[index - begin] = true;
                result.indices[i] = index;
                result.length += block.paths[i].length;
                next = index + 1;
                break;
            }
        }
    }

    // Paths drawn farther from the other paths of the copy (the nearest one first)
    for (size_t i = 0; pathCenters && i < block.paths.size(); ++i)
    {
        if (result.indices[i] >= 0)
        {
            continue;
        }

        std::vector<int> paths = pathCenters->getPaths(motion.map(block.paths[i].center));
        std::stable_sort(paths.begin(), paths.end(), [begin](int l, int r) { return std::abs(l - begin) < std::abs(r - begin); });
        for (const int index : paths)
        {
            const bool isInWindow = index >= begin && index < end;
            if (!isInWindow && std::find(result.indices.cbegin(), result.indices.cend(), index) == result.indices.cend() && isSamePath(block.paths[i], drawing[index], motion, tolerance))
            {
                result.indices[i] = index;
                result.farIndices.push_back(index);
                result.length += block.paths[i].length;
                break;
            }
        }
    }
    return result;
}

FixtureBlockFinder::Block FixtureBlockFinderHelper::createBlock(const Drawing& drawing, const std::vector<int>& indices, double tolerance)
{
    Block block;
    block.tolerance = tolerance;
    std::vector<QPointF> points;
    for (int index : indices)
    {
        const Path& path = drawing[index];
        block.paths.push_back(path);
        block.length += path.length;
        points.push_back(path.rect.topLeft());
        points.push_back(path.rect.bottomRight());
    }
    block.rect = getRect(points);
    return block;
}

bool FixtureBlockFinderHelper::isInCenterOfSample(const Block& block, const QRectF& sampleRect)
{
    const double size = std::max(sampleRect.width(), sampleRect.height());
    const size_t points = std::accumulate(block.paths.cbegin(), block.paths.cend(), size_t(0), [](size_t count, const Path& path) { return count + path.points.size(); });

    // The rectangle is drawn by hand, so the symbol doesn't have to lie in its center
    const double centerTolerance = MAXIMAL_OFFSET_FROM_CENTER * size;
    return block.paths.size() >= MINIMAL_PATHS && points >= MINIMAL_POINTS && std::max(block.rect.width(), block.rect.height()) >= MINIMAL_SIZE * size &&
           block.rect.adjusted(-centerTolerance, -centerTolerance, centerTolerance, centerTolerance).contains(sampleRect.center());
}

bool FixtureBlockFinderHelper::isWholeSymbol(const Block& block, const std::vector<int>& indices, const std::vector<std::vector<int>>& groups, const Drawing& drawing)
{
    // Is the symbol drawn by other lines at the same place?
    double lengthAtPlace = 0.0;
    double sampleLength = 0.0;
    for (const std::vector<int>& group : groups)
    {
        for (const int index : group)
        {
            sampleLength += drawing[index].length;
            if (block.rect.contains(drawing[index].center))
            {
                lengthAtPlace += drawing[index].length;
            }
        }
    }
    if (block.length < MINIMAL_PART_OF_SAMPLE * lengthAtPlace)
    {
        return false;
    }

    // Lines of a larger shape (a pattern, an outline), which the rectangle cuts. If there
    // are mostly other lines in the rectangle, it can be a row of a pattern, so its
    // continuation is searched also farther from it.
    double cutLength = 0.0;
    const double margin = block.length >= MINIMAL_PART_OF_SAMPLE * sampleLength ? 0.01 : 0.25 * std::max(block.rect.width(), block.rect.height());
    const QRectF blockRect = block.rect.adjusted(-margin, -margin, margin, margin);
    const int first = std::max(indices.front() - MAXIMAL_GAP, 0);
    const int last = std::min(indices.back() + MAXIMAL_GAP, int(drawing.size()) - 1);
    for (int i = first; i <= last; ++i)
    {
        if (!std::binary_search(indices.cbegin(), indices.cend(), i) && drawing[i].rect.adjusted(-0.01, -0.01, 0.01, 0.01).intersects(blockRect))
        {
            cutLength += drawing[i].length;
        }
    }
    return cutLength <= MAXIMAL_CUT * block.length;
}

FixtureBlockFinder::Drawing FixtureBlockFinder::createDrawing(const pdf::PDFPrecompiledPage& compiledPage)
{
    Drawing drawing;
    for (const pdf::PDFPrecompiledPage::VectorPath& path : compiledPage.getVectorPaths())
    {
        if (path.points.size() > 1)
        {
            drawing.push_back(FixtureBlockFinderHelper::createPath(path));
        }
    }
    return drawing;
}

bool FixtureBlockFinderHelper::isSimilarPath(const Path& left, const Path& right, double tolerance)
{
    return left.points.size() == right.points.size() && std::abs(left.length - right.length) <= 2.0 * tolerance && left.style == right.style;
}

bool FixtureBlockFinderHelper::isSameColor(const Path& left, const Path& right)
{
    const bool isStroked = left.style.penStyle != 0 && right.style.penStyle != 0 && left.style.penColor == right.style.penColor;
    const bool isFilled = left.style.brushStyle != 0 && right.style.brushStyle != 0 && left.style.brushColor == right.style.brushColor;
    return isStroked || isFilled;
}

std::optional<FixtureBlockFinderHelper::Candidate> FixtureBlockFinderHelper::createCandidate(const Block& block, const Drawing& drawing, const PathCenters& pathCenters, Motion motion, int begin, int end)
{
    // The rounded ends of a short line give only a rough angle, so the motion
    // is refined by all paths found. Paths drawn far from the others in the order
    // of the drawing are searched only by the refined motion.
    Assignment assignment;
    for (const double tolerance : { 2.0, 1.5, 1.0 })
    {
        assignment = assign(block, drawing, tolerance == 1.0 ? &pathCenters : nullptr, motion, tolerance * block.tolerance, begin, end);
        if (assignment.length < MINIMAL_SCORE * block.length)
        {
            return std::nullopt;
        }

        std::vector<std::pair<QPointF, QPointF>> centers;
        for (size_t i = 0; i < assignment.indices.size(); ++i)
        {
            if (assignment.indices[i] >= 0)
            {
                centers.emplace_back(block.paths[i].center, drawing[assignment.indices[i]].center);
            }
        }
        const std::optional<Motion> refinedMotion = createMotion(centers, motion.mirrored);
        if (centers.size() >= 3 && refinedMotion)
        {
            motion = *refinedMotion;
        }
    }

    Candidate candidate;
    candidate.indices = std::move(assignment.indices);
    std::copy_if(candidate.indices.cbegin(), candidate.indices.cend(), std::back_inserter(candidate.sortedIndices), [&assignment](int index)
    {
        return index >= 0 && std::find(assignment.farIndices.cbegin(), assignment.farIndices.cend(), index) == assignment.farIndices.cend();
    });
    std::sort(candidate.sortedIndices.begin(), candidate.sortedIndices.end());
    std::copy_if(candidate.indices.cbegin(), candidate.indices.cend(), std::back_inserter(candidate.allIndices), [](int index) { return index >= 0; });
    std::sort(candidate.allIndices.begin(), candidate.allIndices.end());

    Match& match = candidate.match;
    match.center = motion.map(block.rect.center());
    match.mirrored = motion.mirrored;
    match.score = assignment.length / block.length;
    match.transform = QTransform(motion.mirrored ? -motion.cos : motion.cos, motion.mirrored ? -motion.sin : motion.sin, -motion.sin, motion.cos, motion.dx, motion.dy);

    // Lines between the lines of the symbol, which the sample doesn't have
    const double size = std::max(block.rect.width(), block.rect.height());
    const double margin = 0.25 * size;
    const QRectF neighbourhood = match.transform.mapRect(block.rect).adjusted(-margin, -margin, margin, margin);
    double extraLength = 0.0;
    std::vector<int> extraIndices;
    for (int i = candidate.sortedIndices.front(); i <= candidate.sortedIndices.back(); ++i)
    {
        if (!std::binary_search(candidate.sortedIndices.cbegin(), candidate.sortedIndices.cend(), i) && neighbourhood.contains(drawing[i].center))
        {
            extraLength += drawing[i].length;
            extraIndices.push_back(i);
        }
    }
    match.extra = extraLength / block.length;

    double replacedLength = 0.0;
    for (size_t i = 0; i < candidate.indices.size(); ++i)
    {
        const Path& path = block.paths[i];
        const QPointF center = motion.map(path.center);
        if (candidate.indices[i] < 0 && std::any_of(extraIndices.cbegin(), extraIndices.cend(), [&](int index) { return drawing[index].style == path.style && QLineF(drawing[index].center, center).length() <= MAXIMAL_REPLACED_DISTANCE * size + block.tolerance; }))
        {
            replacedLength += path.length;
        }
    }
    candidate.replaced = replacedLength / block.length;
    return candidate;
}

std::vector<FixtureBlockFinderHelper::Candidate> FixtureBlockFinderHelper::findCandidates(const Block& block, const Drawing& drawing, const FixtureBlockFinder::Settings& settings, const pdf::PDFOperationControl* control)
{
    std::vector<Candidate> result;
    const double size = std::max(block.rect.width(), block.rect.height());

    // The block is searched by its long paths, which are not frequent in the drawing
    std::vector<std::pair<size_t, size_t>> anchors;
    for (size_t i = 0; i < block.paths.size(); ++i)
    {
        const Path& path = block.paths[i];
        if (std::max(path.rect.width(), path.rect.height()) >= 0.2 * size)
        {
            anchors.emplace_back(size_t(std::count_if(drawing.cbegin(), drawing.cend(), [&](const Path& other) { return isSimilarPath(path, other, block.tolerance); })), i);
        }
    }
    std::sort(anchors.begin(), anchors.end());

    // The rarest paths find the copies, the other ones find also the similar symbols
    if (anchors.size() > MAXIMAL_ANCHORS)
    {
        std::vector<std::pair<size_t, size_t>> selectedAnchors(anchors.cbegin(), std::next(anchors.cbegin(), MAXIMAL_ANCHORS / 2));
        const size_t remaining = anchors.size() - selectedAnchors.size();
        for (size_t i = 0; i < MAXIMAL_ANCHORS / 2; ++i)
        {
            selectedAnchors.push_back(anchors[MAXIMAL_ANCHORS / 2 + i * remaining / (MAXIMAL_ANCHORS / 2)]);
        }
        anchors = std::move(selectedAnchors);
    }

    const int blockSize = int(block.paths.size());
    const int slack = MAXIMAL_GAP + blockSize / 4;
    const PathCenters pathCenters(drawing, 2.0 * block.tolerance);
    size_t anchorPaths = 0;
    std::vector<Candidate> candidates;
    for (size_t i = 0; i < anchors.size(); ++i)
    {
        const auto& [count, anchorIndex] = anchors[i];
        anchorPaths += count;
        if (anchorPaths > MAXIMAL_ANCHOR_PATHS || pdf::PDFOperationControl::isOperationCancelled(control))
        {
            break;
        }

        const Path& anchor = block.paths[anchorIndex];
        const QPointF anchorStart = anchor.points.front();
        const auto farthestPoint = std::max_element(anchor.points.cbegin(), anchor.points.cend(), [&](const QPointF& l, const QPointF& r) { return QLineF(anchorStart, l).length() < QLineF(anchorStart, r).length(); });
        const size_t farthestIndex = size_t(std::distance(anchor.points.cbegin(), farthestPoint));

        for (int index = 0; index < int(drawing.size()); ++index)
        {
            const Path& path = drawing[index];
            if (!isSimilarPath(anchor, path, block.tolerance))
            {
                continue;
            }

            const int begin = index - int(anchorIndex) - slack;
            const int end = index - int(anchorIndex) + blockSize + slack;
            for (const bool reversed : { false, true })
            {
                const size_t last = path.points.size() - 1;
                const QPointF start = path.points[reversed ? last : 0];
                const QPointF farthest = path.points[reversed ? last - farthestIndex : farthestIndex];
                for (const bool mirrored : { false, true })
                {
                    if (mirrored && !settings.mirrors)
                    {
                        continue;
                    }

                    const std::optional<Motion> motion = createMotion({ { anchorStart, start }, { *farthestPoint, farthest } }, mirrored);
                    if (!motion || !isSamePath(anchor, path, *motion, 2.0 * block.tolerance))
                    {
                        continue;
                    }

                    std::optional<Candidate> candidate = createCandidate(block, drawing, pathCenters, *motion, begin, end);
                    if (candidate && (settings.rotations || std::abs(candidate->match.transform.m12()) * size <= 2.0 * block.tolerance))
                    {
                        candidates.push_back(std::move(*candidate));
                    }
                }
            }
        }
    }

    // The same symbol is found by more anchors and by more motions (a symmetric symbol)
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& l, const Candidate& r) { return l.getQuality() > r.getQuality(); });
    for (Candidate& candidate : candidates)
    {
        const bool isKnown = std::any_of(result.cbegin(), result.cend(), [&](const Candidate& other)
        {
            if (QLineF(other.match.center, candidate.match.center).length() < 0.25 * size)
            {
                return true;
            }

            std::vector<int> commonIndices;
            std::set_intersection(other.allIndices.cbegin(), other.allIndices.cend(), candidate.allIndices.cbegin(), candidate.allIndices.cend(), std::back_inserter(commonIndices));
            const double commonLength = std::accumulate(commonIndices.cbegin(), commonIndices.cend(), 0.0, [&](double length, int index) { return length + drawing[index].length; });
            return commonLength > 0.5 * candidate.match.score * block.length;
        });
        if (!isKnown)
        {
            result.push_back(std::move(candidate));
        }
    }
    return result;
}

bool FixtureBlockFinderHelper::isOnLinesOfBlock(const Block& block, const Path& path, const QTransform& transform)
{
    const double maximalDistance = 2.0 * block.tolerance;
    return std::all_of(path.points.cbegin(), path.points.cend(), [&](const QPointF& pathPoint)
    {
        const QPointF point = transform.map(pathPoint);
        return std::any_of(block.paths.cbegin(), block.paths.cend(), [&](const Path& blockPath)
        {
            for (size_t i = 1; i < blockPath.points.size(); ++i)
            {
                const QPointF start = blockPath.points[i - 1];
                const QPointF vector = blockPath.points[i] - start;
                const double squaredLength = QPointF::dotProduct(vector, vector);
                const double position = squaredLength > 0.0 ? std::clamp(QPointF::dotProduct(point - start, vector) / squaredLength, 0.0, 1.0) : 0.0;
                if (QLineF(start + position * vector, point).length() <= maximalDistance)
                {
                    return true;
                }
            }
            return false;
        });
    });
}

FixtureBlockFinderHelper::AttachedLines FixtureBlockFinderHelper::getAttachedLines(const Block& block, const Drawing& drawing, const Candidate& candidate, const std::vector<Candidate>& candidates, bool isDrawnInOtherWay)
{
    AttachedLines result;

    bool isInvertible = false;
    const QTransform inverseTransform = candidate.match.transform.inverted(&isInvertible);
    if (!isInvertible)
    {
        return result;
    }

    const QRectF blockRect = block.rect.adjusted(-block.tolerance, -block.tolerance, block.tolerance, block.tolerance);
    const double size = std::max(block.rect.width(), block.rect.height());
    const QRectF neighbourhood = blockRect.adjusted(-size, -size, size, size);
    const int blockSize = int(block.paths.size());
    const std::vector<int>& sortedIndices = candidate.sortedIndices;

    // Paths around the block in the coordinates of the sample
    struct NearPath
    {
        int index = 0;
        QRectF rect;
        bool isSimilar = false;
        bool isAttached = false;
    };
    std::vector<NearPath> paths;
    const int first = std::max(sortedIndices.front() - MAXIMAL_ATTACHED_BLOCKS * blockSize, 0);
    const int last = std::min(sortedIndices.back() + MAXIMAL_ATTACHED_BLOCKS * blockSize, int(drawing.size()) - 1);
    for (int i = first; i <= last; ++i)
    {
        if (std::binary_search(candidate.allIndices.cbegin(), candidate.allIndices.cend(), i) || (isDrawnInOtherWay && isOnLinesOfBlock(block, drawing[i], inverseTransform)))
        {
            continue;
        }

        std::vector<QPointF> points;
        points.reserve(drawing[i].points.size());
        std::transform(drawing[i].points.cbegin(), drawing[i].points.cend(), std::back_inserter(points), [&](const QPointF& point) { return inverseTransform.map(point); });
        NearPath path;
        path.index = i;
        path.rect = getRect(points).adjusted(-block.tolerance, -block.tolerance, block.tolerance, block.tolerance);
        path.isSimilar = std::any_of(block.paths.cbegin(), block.paths.cend(), [&](const Path& blockPath) { return isSimilarPath(blockPath, drawing[i], block.tolerance); });
        path.isAttached = path.rect.intersects(blockRect);
        if (neighbourhood.contains(path.rect))
        {
            paths.push_back(std::move(path));
        }
    }

    // The second head of a double head touches the symbol only by its arm, so the
    // lines similar to the lines of the block are followed
    std::vector<QRectF> followedRects;
    for (const NearPath& path : paths)
    {
        if (path.isAttached && path.isSimilar)
        {
            followedRects.push_back(path.rect);
        }
    }
    for (size_t i = 0; i < followedRects.size(); ++i)
    {
        const QRectF rect = followedRects[i];
        for (NearPath& path : paths)
        {
            if (!path.isAttached && path.isSimilar && path.rect.intersects(rect))
            {
                path.isAttached = true;
                followedRects.push_back(path.rect);
            }
        }
    }

    auto isInOtherCopy = [&](int index)
    {
        return std::any_of(candidates.cbegin(), candidates.cend(), [&](const Candidate& other)
        {
            return other.isExact() && std::binary_search(other.allIndices.cbegin(), other.allIndices.cend(), index) &&
                   std::none_of(other.allIndices.cbegin(), other.allIndices.cend(), [&](int otherIndex) { return std::binary_search(candidate.allIndices.cbegin(), candidate.allIndices.cend(), otherIndex); });
        });
    };

    for (const NearPath& nearPath : paths)
    {
        if (!nearPath.isAttached)
        {
            continue;
        }
        if (isInOtherCopy(nearPath.index))
        {
            result.hasCopy = true;
            continue;
        }

        // Lines between the lines of the block are the extra lines of the match, they
        // can also replace its missing lines
        const Path& path = drawing[nearPath.index];
        const bool isInside = nearPath.index > sortedIndices.front() && nearPath.index < sortedIndices.back();
        if (!(isInside && candidate.replaced > 0.0) && path.style.brushStyle != 0 && nearPath.rect.width() * nearPath.rect.height() >= MINIMAL_FILL * blockRect.width() * blockRect.height())
        {
            result.hasFill = true;
        }

        const bool hasColor = std::any_of(block.paths.cbegin(), block.paths.cend(), [&](const Path& blockPath) { return isSameColor(blockPath, path); });
        if (!hasColor || isInside)
        {
            continue;
        }

        result.length += path.length;
        result.positions.push_back(nearPath.index - sortedIndices.front());
        if (nearPath.isSimilar)
        {
            result.similarLength += path.length;
        }
    }
    return result;
}

FixtureBlockFinder::Block FixtureBlockFinder::createBlock(const Drawing& drawing, const QRectF& sampleRect)
{
    const double size = std::max(sampleRect.width(), sampleRect.height());
    const double tolerance = std::clamp(0.035 * size, 0.1, 0.5);
    const QRectF rect = sampleRect.adjusted(-tolerance, -tolerance, tolerance, tolerance);

    // Lines in the rectangle, which are drawn one after another
    std::vector<std::vector<int>> groups;
    for (int i = 0; i < int(drawing.size()); ++i)
    {
        if (!rect.contains(drawing[i].rect.topLeft()) || !rect.contains(drawing[i].rect.bottomRight()))
        {
            continue;
        }
        if (groups.empty() || i - groups.back().back() > FixtureBlockFinderHelper::MAXIMAL_GAP)
        {
            groups.emplace_back();
        }
        groups.back().push_back(i);
    }

    // The rectangle can catch also other lines (a dashed wall, a ladder next to a fixture),
    // which can be longer than the lines of the symbol
    Block block;
    std::vector<int> indices;
    for (const std::vector<int>& group : groups)
    {
        Block groupBlock = FixtureBlockFinderHelper::createBlock(drawing, group, tolerance);
        if (groupBlock.length > block.length && FixtureBlockFinderHelper::isInCenterOfSample(groupBlock, sampleRect))
        {
            block = std::move(groupBlock);
            indices = group;
        }
    }
    if (!block.isValid() || !FixtureBlockFinderHelper::isWholeSymbol(block, indices, groups, drawing))
    {
        return Block();
    }

    FixtureBlockFinderHelper::Candidate sample;
    sample.indices = indices;
    sample.sortedIndices = indices;
    sample.allIndices = indices;
    sample.match.score = 1.0;
    const FixtureBlockFinderHelper::AttachedLines attachedLines = FixtureBlockFinderHelper::getAttachedLines(block, drawing, sample, {}, false);
    block.attachedLength = attachedLines.length;
    block.hasAttachedFill = attachedLines.hasFill;
    return block;
}

FixtureBlockFinder::Result FixtureBlockFinder::find(const Block& block, const Drawing& drawing, const Settings& settings, const pdf::PDFOperationControl* control)
{
    using Candidate = FixtureBlockFinderHelper::Candidate;

    Result result;
    if (!block.isValid())
    {
        return result;
    }

    const std::vector<Candidate> candidates = FixtureBlockFinderHelper::findCandidates(block, drawing, settings, control);
    std::map<std::vector<bool>, std::vector<Match>> incompleteMatches;
    std::map<std::vector<bool>, std::vector<const Candidate*>> incompleteCandidates;
    std::map<std::vector<int>, std::vector<Match>> extendedMatches;
    for (const Candidate& candidate : candidates)
    {
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            return Result();
        }

        if (!candidate.isComplete())
        {
            std::vector<bool> missingPaths;
            std::transform(candidate.indices.cbegin(), candidate.indices.cend(), std::back_inserter(missingPaths), [](int index) { return index < 0; });
            incompleteMatches[missingPaths].push_back(candidate.match);
            incompleteCandidates[missingPaths].push_back(&candidate);
            continue;
        }

        if (!candidate.isExact())
        {
            result.otherSymbols.push_back(candidate.match);
            continue;
        }

        // Is it a part of a larger symbol? If the lines next to it are different from
        // the lines of the symbol, they can be also other lines of the drawing.
        const FixtureBlockFinderHelper::AttachedLines attachedLines = FixtureBlockFinderHelper::getAttachedLines(block, drawing, candidate, candidates, false);
        if (attachedLines.similarLength > block.attachedLength + FixtureBlockFinderHelper::MAXIMAL_SIMILAR_ATTACHED * block.length)
        {
            result.otherSymbols.push_back(candidate.match);
        }
        else if (attachedLines.length > block.attachedLength + FixtureBlockFinderHelper::MAXIMAL_ATTACHED * block.length)
        {
            extendedMatches[attachedLines.positions].push_back(candidate.match);
        }
        else if (!attachedLines.hasCopy && (block.hasAttachedFill || !attachedLines.hasFill))
        {
            result.matches.push_back(candidate.match);
        }
    }

    // Lines missing or added always in the same way are another symbol
    if (result.matches.size() >= FixtureBlockFinderHelper::MINIMAL_COPIES)
    {
        auto addRepeatedMatches = [&result](const auto& matchesByLines)
        {
            for (const auto& [lines, matches] : matchesByLines)
            {
                if (matches.size() >= FixtureBlockFinderHelper::MINIMAL_REPEATED)
                {
                    result.otherSymbols.insert(result.otherSymbols.end(), matches.cbegin(), matches.cend());
                }
            }
        };
        addRepeatedMatches(incompleteMatches);
        addRepeatedMatches(extendedMatches);

        // Some lines of a copy can be drawn in another way (as outlines of thick lines), then
        // they are not found, but other lines are drawn at their places
        const int nearPaths = FixtureBlockFinderHelper::MAXIMAL_ATTACHED_BLOCKS * int(block.paths.size());
        for (const auto& [missingPaths, repeatedCandidates] : incompleteCandidates)
        {
            if (repeatedCandidates.size() >= FixtureBlockFinderHelper::MINIMAL_REPEATED)
            {
                continue;
            }

            for (const Candidate* candidate : repeatedCandidates)
            {
                if (candidate->match.score < FixtureBlockFinderHelper::MINIMAL_SCORE_OF_OTHER_WAY || candidate->match.extra > FixtureBlockFinderHelper::MAXIMAL_EXTRA)
                {
                    continue;
                }

                const FixtureBlockFinderHelper::AttachedLines attachedLines = FixtureBlockFinderHelper::getAttachedLines(block, drawing, *candidate, candidates, true);
                if (attachedLines.hasCopy || (attachedLines.hasFill && !block.hasAttachedFill) ||
                    attachedLines.length > block.attachedLength + FixtureBlockFinderHelper::MAXIMAL_ATTACHED * block.length)
                {
                    continue;
                }

                // Only the lines drawn together with the found ones, other lines can be there by chance
                const int first = std::max(candidate->sortedIndices.front() - nearPaths, 0);
                const int last = std::min(candidate->sortedIndices.back() + nearPaths, int(drawing.size()) - 1);
                const Lines lines(Drawing(std::next(drawing.cbegin(), first), std::next(drawing.cbegin(), last + 1)), std::max(block.rect.width(), block.rect.height()));

                Block missingBlock = block;
                missingBlock.paths.clear();
                missingBlock.length = 0.0;
                for (size_t i = 0; i < missingPaths.size(); ++i)
                {
                    if (missingPaths[i])
                    {
                        missingBlock.paths.push_back(block.paths[i]);
                        missingBlock.length += block.paths[i].length;
                    }
                }
                if (getDrawnPart(missingBlock, lines, candidate->match.transform, true) >= FixtureBlockFinderHelper::DRAWN_PART_OF_OTHER_WAY)
                {
                    result.matches.push_back(candidate->match);
                }
            }
        }
    }
    return result;
}

FixtureBlockFinder::Lines::Lines(const Drawing& drawing, double cellSize) :
    m_cellSize(std::max(cellSize, 0.1))
{
    for (const Path& path : drawing)
    {
        for (size_t i = 1; i < path.points.size(); ++i)
        {
            const QLineF line(path.points[i - 1], path.points[i]);
            const double length = line.length();
            if (!(length > 0.0) || !std::isfinite(length))
            {
                continue;
            }

            // A long line goes through a cell at each step (a damaged drawing can have
            // a line much longer than the sheet, it isn't registered in each cell)
            const quint32 index = quint32(m_lines.size());
            m_lines.push_back(line);
            const int steps = qCeil(std::clamp(2.0 * length / m_cellSize, 1.0, double(FixtureBlockFinderHelper::MAXIMAL_CELLS_OF_LINE)));
            quint64 lastKey = 0;
            for (int step = 0; step <= steps; ++step)
            {
                const QPointF point = line.pointAt(double(step) / steps);
                const quint64 key = getKey(getCell(point.x()), getCell(point.y()));
                if (step == 0 || key != lastKey)
                {
                    m_cells[key].push_back(index);
                }
                lastKey = key;
            }
        }
    }
}

bool FixtureBlockFinder::Lines::contains(const QPointF& point, const QPointF& direction, double tolerance) const
{
    // The step of the lines is a half of the cell, so a line can miss a cell, through
    // whose corner it goes
    const double reach = tolerance + 0.25 * m_cellSize;
    for (qint64 y = getCell(point.y() - reach); y <= getCell(point.y() + reach); ++y)
    {
        for (qint64 x = getCell(point.x() - reach); x <= getCell(point.x() + reach); ++x)
        {
            const auto it = m_cells.find(getKey(x, y));
            if (it == m_cells.cend())
            {
                continue;
            }

            for (const quint32 index : it->second)
            {
                const QLineF& line = m_lines[index];
                const double length = line.length();
                const QPointF unit((line.x2() - line.x1()) / length, (line.y2() - line.y1()) / length);
                const QPointF vector = point - line.p1();
                const double position = QPointF::dotProduct(vector, unit);
                if (position >= -tolerance && position <= length + tolerance && std::abs(vector.x() * unit.y() - vector.y() * unit.x()) <= tolerance &&
                    std::abs(QPointF::dotProduct(direction, unit)) >= FixtureBlockFinderHelper::MINIMAL_DIRECTION_COSINE)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

double FixtureBlockFinder::getDrawnPart(const Block& block, const Lines& lines, const QTransform& transform, bool isExactPlace)
{
    if (!block.isValid() || block.length <= 0.0)
    {
        return 0.0;
    }

    // Points distributed regularly on the lines of the block
    struct Point
    {
        QPointF position;
        QPointF direction;
    };
    std::vector<Point> points;
    const QPointF center = block.rect.center();
    const double step = block.length / FixtureBlockFinderHelper::DRAWN_POINTS;
    double next = 0.5 * step;
    for (const Path& path : block.paths)
    {
        for (size_t i = 1; i < path.points.size(); ++i)
        {
            const QLineF line(path.points[i - 1], path.points[i]);
            const double length = line.length();
            for (; next < length; next += step)
            {
                points.push_back({ line.pointAt(next / length) - center, (line.p2() - line.p1()) / length });
            }
            next -= length;
        }
    }
    if (points.empty())
    {
        return 0.0;
    }

    const double size = std::max(block.rect.width(), block.rect.height());
    const double tolerance = block.tolerance;
    const int shifts = isExactPlace ? 0 : qCeil(FixtureBlockFinderHelper::MAXIMAL_SHIFT * size / tolerance);
    const double turnStep = qRadiansToDegrees(tolerance / (0.5 * size));
    const int turns = isExactPlace ? 0 : qCeil(FixtureBlockFinderHelper::MAXIMAL_TURN / turnStep);
    const QPointF place = transform.map(center);
    const QTransform linearTransform(transform.m11(), transform.m12(), transform.m21(), transform.m22(), 0.0, 0.0);

    size_t best = 0;
    std::vector<Point> movedPoints(points.size());
    for (int turn = -turns; turn <= turns; ++turn)
    {
        const QTransform turnedTransform = linearTransform * QTransform().rotate(turn * turnStep);
        const double scale = std::sqrt(std::abs(turnedTransform.determinant()));
        for (size_t i = 0; i < points.size(); ++i)
        {
            movedPoints[i] = { place + turnedTransform.map(points[i].position), turnedTransform.map(points[i].direction) / scale };
        }

        for (int y = -shifts; y <= shifts; ++y)
        {
            for (int x = -shifts; x <= shifts; ++x)
            {
                const QPointF shift(x * tolerance, y * tolerance);
                size_t count = 0;
                for (size_t i = 0; i < movedPoints.size() && count + movedPoints.size() - i > best; ++i)
                {
                    count += lines.contains(movedPoints[i].position + shift, movedPoints[i].direction, tolerance) ? 1 : 0;
                }
                best = std::max(best, count);
            }
        }
        if (best == points.size())
        {
            break;
        }
    }
    return double(best) / points.size();
}

}   // namespace pdfplugin
