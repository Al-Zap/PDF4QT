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

#ifndef FIXTUREBLOCKFINDER_H
#define FIXTUREBLOCKFINDER_H

#include "pdfpainter.h"

#include <QLineF>
#include <QPointF>
#include <QRectF>
#include <QTransform>

#include <cmath>
#include <unordered_map>
#include <vector>

namespace pdf
{
class PDFOperationControl;
}

namespace pdfplugin
{

/// Finds the copies of a symbol of a CAD drawing by its vector graphics. A CAD
/// program writes each inserted block in the same way: the same lines in the same
/// order, one after another, only moved, rotated or mirrored. So the copies are
/// recognized exactly, also when they lie on other lines, under other lines or
/// next to them, where the picture of the symbol is disturbed.
class FixtureBlockFinder
{
public:
    FixtureBlockFinder() = delete;

    /// Path of the drawing
    struct Path
    {
        pdf::PDFPrecompiledPage::VectorShapeStyle style;
        std::vector<QPointF> points;
        QRectF rect;

        /// Center of the lines of the path
        QPointF center;

        /// Length of the lines of the path
        double length = 0.0;
    };

    /// Paths of the sheet in the order, in which they are drawn
    using Drawing = std::vector<Path>;

    /// Symbol, whose copies are searched
    struct Block
    {
        bool isValid() const { return !paths.empty(); }

        /// Paths of the symbol in the order, in which they are drawn
        std::vector<Path> paths;

        /// Rectangle around the paths
        QRectF rect;

        /// Length of the lines of the paths
        double length = 0.0;

        /// Tolerance of the positions (the coordinates in the files are rounded)
        double tolerance = 0.0;

        /// Length of the lines drawn just before and after the lines of the symbol,
        /// which touch it, but they are not in the rectangle of the sample
        double attachedLength = 0.0;

        /// There is a filled shape between these lines
        bool hasAttachedFill = false;
    };

    struct Settings
    {
        /// Search also the rotated symbols
        bool rotations = true;

        /// Search also the mirrored symbols
        bool mirrors = true;
    };

    struct Match
    {
        /// Center of the symbol in the page coordinates
        QPointF center;

        /// Transformation from the sample to the found symbol (page coordinates)
        QTransform transform;

        /// The found symbol is a mirror image of the sample
        bool mirrored = false;

        /// Part of the lines of the symbol, which was found (0 - 1)
        double score = 0.0;

        /// Lines drawn between the lines of the symbol, which the sample doesn't
        /// have, relative to the lines of the sample
        double extra = 0.0;
    };

    struct Result
    {
        /// Copies of the symbol (also the symbol itself)
        std::vector<Match> matches;

        /// Places of other symbols, which have the same lines as a part of the symbol,
        /// or whose part is the symbol (a wall fixture and the same fixture on a pole,
        /// a single and a double head). They are similar, but they are not copies.
        std::vector<Match> otherSymbols;
    };

    /// Returns the paths of the page
    static Drawing createDrawing(const pdf::PDFPrecompiledPage& compiledPage);

    /// Returns the symbol in the rectangle. The rectangle can hold also other lines
    /// of the drawing, the symbol is the largest group of the lines drawn one after
    /// another. The block is invalid, if the symbol can't be recognized or if it is
    /// too simple (a circle, a cross).
    /// \param drawing Paths of the page
    /// \param sampleRect Rectangle around the symbol
    static Block createBlock(const Drawing& drawing, const QRectF& sampleRect);

    /// Finds the copies of the symbol. A cancelled search returns nothing.
    /// \param block Symbol
    /// \param drawing Paths of the page (the page of the symbol or another sheet)
    /// \param settings Settings
    /// \param control Cancellation of the search (can be nullptr)
    static Result find(const Block& block, const Drawing& drawing, const Settings& settings, const pdf::PDFOperationControl* control);

    /// Lines of the paths of the page grouped by their places
    class Lines
    {
    public:
        /// \param drawing Paths of the page
        /// \param cellSize Size of the groups (about the size of the symbol)
        explicit Lines(const Drawing& drawing, double cellSize);

        /// Returns true, if a line of the direction goes through the place
        /// \param point Place
        /// \param direction Direction (unit vector)
        /// \param tolerance Tolerance of the position
        bool contains(const QPointF& point, const QPointF& direction, double tolerance) const;

    private:
        qint64 getCell(double value) const { return qint64(std::floor(value / m_cellSize)); }
        static quint64 getKey(qint64 x, qint64 y) { return (quint64(quint32(qint32(x))) << 32) | quint32(qint32(y)); }

        double m_cellSize = 1.0;
        std::vector<QLineF> m_lines;
        std::unordered_map<quint64, std::vector<quint32>> m_cells;
    };

    /// Returns the part of the lines of the symbol, which are drawn at the place (0 - 1).
    /// The order, in which they are drawn, and the paths, to which they belong, are not
    /// important, so it is 1 also for a symbol drawn in another way than the block.
    /// \param block Symbol
    /// \param lines Lines of the page
    /// \param transform Transformation from the block to the place
    /// \param isExactPlace The transformation is accurate, places around it are not tried
    static double getDrawnPart(const Block& block, const Lines& lines, const QTransform& transform, bool isExactPlace = false);
};

}   // namespace pdfplugin

#endif // FIXTUREBLOCKFINDER_H
