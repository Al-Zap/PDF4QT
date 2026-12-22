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

    /// Paths of the drawing corresponding to the paths of the block
    struct Assignment
    {
        std::vector<int> indices;
        double length = 0.0;
    };

    static QRectF getRect(const std::vector<QPointF>& points);
    static Path createPath(const pdf::PDFPrecompiledPage::VectorPath& path);

    /// Returns the motion moving the points to the other points (least squares)
    static std::optional<Motion> createMotion(const std::vector<std::pair<QPointF, QPointF>>& points, bool mirrored);

    /// Returns true, if the moved path of the block is the path of the drawing
    static bool isSamePath(const Path& blockPath, const Path& path, const Motion& motion, double tolerance);

    /// Finds the moved paths of the block in the drawing between the indices
    static Assignment assign(const Block& block, const Drawing& drawing, const Motion& motion, double tolerance, int begin, int end);

    static Block createBlock(const Drawing& drawing, const std::vector<int>& indices, double tolerance);

    /// Place, where the block or a part of it was found
    struct Candidate
    {
        Match match;

        /// Indices of the paths of the drawing for each path of the block (-1 = not found)
        std::vector<int> indices;

        /// The same indices sorted, without the missing ones
        std::vector<int> sortedIndices;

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
    static std::optional<Candidate> createCandidate(const Block& block, const Drawing& drawing, Motion motion, int begin, int end);

    /// Returns the lines attached to the found block. Lines of the other copies
    /// of the block (without a common line) are not among them.
    static AttachedLines getAttachedLines(const Block& block, const Drawing& drawing, const Candidate& candidate, const std::vector<Candidate>& candidates);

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

    /// Lines of the block, which can be cut by the rectangle of the sample
    static constexpr double MAXIMAL_CUT = 0.1;

    /// Part of the lines in the rectangle of the sample, which belong to the symbol
    static constexpr double MINIMAL_PART_OF_SAMPLE = 0.3;

    /// Number of the copies of the block, from which the sample doesn't hold a line
    /// drawn by chance just before or after the symbol
    static constexpr size_t MINIMAL_COPIES = 2;

    /// Number of the places with the same missing or added lines, from which the places are
    /// another symbol, not a copy with a line changed by the drawing around it
    static constexpr size_t MINIMAL_REPEATED = 3;

    /// Paths of other shapes drawn between the paths of a block
    static constexpr int MAXIMAL_GAP = 3;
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

FixtureBlockFinderHelper::Assignment FixtureBlockFinderHelper::assign(const Block& block, const Drawing& drawing, const Motion& motion, double tolerance, int begin, int end)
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

std::optional<FixtureBlockFinderHelper::Candidate> FixtureBlockFinderHelper::createCandidate(const Block& block, const Drawing& drawing, Motion motion, int begin, int end)
{
    // The rounded ends of a short line give only a rough angle, so the motion
    // is refined by all paths found
    Assignment assignment;
    for (const double tolerance : { 2.0, 1.5, 1.0 })
    {
        assignment = assign(block, drawing, motion, tolerance * block.tolerance, begin, end);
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
    std::copy_if(candidate.indices.cbegin(), candidate.indices.cend(), std::back_inserter(candidate.sortedIndices), [](int index) { return index >= 0; });
    std::sort(candidate.sortedIndices.begin(), candidate.sortedIndices.end());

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

                    std::optional<Candidate> candidate = createCandidate(block, drawing, *motion, begin, end);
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
            std::set_intersection(other.sortedIndices.cbegin(), other.sortedIndices.cend(), candidate.sortedIndices.cbegin(), candidate.sortedIndices.cend(), std::back_inserter(commonIndices));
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

FixtureBlockFinderHelper::AttachedLines FixtureBlockFinderHelper::getAttachedLines(const Block& block, const Drawing& drawing, const Candidate& candidate, const std::vector<Candidate>& candidates)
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
        if (std::binary_search(sortedIndices.cbegin(), sortedIndices.cend(), i))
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
            return other.isExact() && std::binary_search(other.sortedIndices.cbegin(), other.sortedIndices.cend(), index) &&
                   std::none_of(other.sortedIndices.cbegin(), other.sortedIndices.cend(), [&](int otherIndex) { return std::binary_search(sortedIndices.cbegin(), sortedIndices.cend(), otherIndex); });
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

    Block block;
    double sampleLength = 0.0;
    std::vector<int> indices;
    for (const std::vector<int>& group : groups)
    {
        Block groupBlock = FixtureBlockFinderHelper::createBlock(drawing, group, tolerance);
        sampleLength += groupBlock.length;
        if (groupBlock.length > block.length)
        {
            block = std::move(groupBlock);
            indices = group;
        }
    }

    const size_t points = std::accumulate(block.paths.cbegin(), block.paths.cend(), size_t(0), [](size_t count, const Path& path) { return count + path.points.size(); });
    if (block.paths.size() < FixtureBlockFinderHelper::MINIMAL_PATHS || points < FixtureBlockFinderHelper::MINIMAL_POINTS ||
        block.length < FixtureBlockFinderHelper::MINIMAL_PART_OF_SAMPLE * sampleLength ||
        std::max(block.rect.width(), block.rect.height()) < FixtureBlockFinderHelper::MINIMAL_SIZE * size || !block.rect.contains(sampleRect.center()))
    {
        return Block();
    }

    // Lines of a larger shape (a pattern, an outline), which the rectangle cuts
    double cutLength = 0.0;
    const QRectF blockRect = block.rect.adjusted(-0.01, -0.01, 0.01, 0.01);
    const int first = std::max(indices.front() - FixtureBlockFinderHelper::MAXIMAL_GAP, 0);
    const int last = std::min(indices.back() + FixtureBlockFinderHelper::MAXIMAL_GAP, int(drawing.size()) - 1);
    for (int i = first; i <= last; ++i)
    {
        if (!std::binary_search(indices.cbegin(), indices.cend(), i) && drawing[i].rect.adjusted(-0.01, -0.01, 0.01, 0.01).intersects(blockRect))
        {
            cutLength += drawing[i].length;
        }
    }
    if (cutLength > FixtureBlockFinderHelper::MAXIMAL_CUT * block.length)
    {
        return Block();
    }

    FixtureBlockFinderHelper::Candidate sample;
    sample.indices = indices;
    sample.sortedIndices = indices;
    sample.match.score = 1.0;
    const FixtureBlockFinderHelper::AttachedLines attachedLines = FixtureBlockFinderHelper::getAttachedLines(block, drawing, sample, {});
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
            continue;
        }

        if (!candidate.isExact())
        {
            result.otherSymbols.push_back(candidate.match);
            continue;
        }

        // Is it a part of a larger symbol? If the lines next to it are different from
        // the lines of the symbol, they can be also other lines of the drawing.
        const FixtureBlockFinderHelper::AttachedLines attachedLines = FixtureBlockFinderHelper::getAttachedLines(block, drawing, candidate, candidates);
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
    }
    return result;
}

}   // namespace pdfplugin
