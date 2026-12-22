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

#ifndef FIXTURESYMBOLFINDER_H
#define FIXTURESYMBOLFINDER_H

#include "pdfrenderer.h"

#include <QImage>
#include <QPointF>
#include <QRect>

#include <memory>
#include <vector>

namespace pdf
{
class PDFOperationControl;
class PDFPage;
class PDFPrecompiledPage;
}

namespace pdfplugin
{

struct FixtureSymbolFinderSampleData;

/// Finds the symbols similar to the sample symbol in a raster image of the sheet.
/// It uses the normalized cross correlation of the sample rotated by any angle
/// (fixtures on site plans point in all directions) and also mirrored, first on
/// a reduced image to find the candidates quickly, then on an image of a higher
/// resolution to confirm them and to refine the position, the angle and the size.
class FixtureSymbolFinder
{
public:
    FixtureSymbolFinder() = delete;

    struct Settings
    {
        /// Minimal similarity (normalized cross correlation, from -1 to 1). The
        /// candidates are confirmed in a sharp image of the symbols without the
        /// surrounding drawing, the same symbols have the similarity above 0.95.
        double threshold = 0.9;

        /// Search also the rotated symbols (by any angle)
        bool rotations = true;

        /// Search also the mirrored symbols (mirrored and rotated by any angle).
        /// Samples, whose mirror image is the same symbol rotated, are searched once.
        bool mirrors = true;

        /// Relative tolerance of the size of the symbols (0.1 means that symbols
        /// from 90 % to 110 % of the size of the sample are found). Symbols of
        /// the same shape, but of a different size, are usually other fixture
        /// types (a single and a double head of the same shape), so the tolerance
        /// is small.
        double scaleTolerance = 0.1;

        /// Size of the longer side of the sample in the reduced image, in pixels
        int coarseSampleSize = 12;

        /// Size of the longer side of the sample in the image, in which the
        /// candidates are confirmed, in pixels (\ref findOnPage only)
        int fineSampleSize = 48;

        /// Lines and curves larger than the sample are not drawn (\ref findOnPage only)
        bool removeLargePaths = true;

        /// Marks of the drawing caught by the rectangle of the sample (a cross of
        /// a calculation point, a survey marker, a digit drawn by lines), which are on
        /// the sheet also without the symbol, are not a part of the sample
        /// (\ref findOnPage only)
        bool removeForeignShapes = true;

        /// The sample drawn as a block of a CAD drawing is searched also by its
        /// vector graphics (\ref FixtureBlockFinder, \ref findOnPage only)
        bool searchBlocks = true;
    };

    struct Match
    {
        /// Center of the found symbol in the image coordinates
        /// (in the page coordinates for \ref findOnPage)
        QPointF center;

        /// Similarity of the symbol and the sample
        double score = 0.0;

        /// Angle of the found symbol relative to the sample, in degrees
        double angle = 0.0;

        /// Size of the found symbol relative to the sample
        double scale = 1.0;

        /// The found symbol is the mirror image of the sample (mirrored
        /// horizontally, then rotated by the angle)
        bool mirrored = false;

        /// Similarity of the edges of the symbol and of the sample
        /// (\ref findOnPage only, otherwise the same as the score)
        double edgeScore = 0.0;
    };

    /// Returns true, if the match is similar enough to the sample for the threshold
    /// (both the similarity and the similarity of the edges are checked, as when
    /// the symbols are confirmed by the search)
    /// \param match Match
    /// \param threshold Threshold
    static bool isSimilar(const Match& match, double threshold);

    /// Finds the symbols. The sample itself is one of the found symbols.
    /// \param image Image of the sheet (any format, it is converted to grayscale)
    /// \param sampleRect Rectangle around the sample symbol in the image
    /// \param settings Settings
    static std::vector<Match> find(const QImage& image, QRect sampleRect, const Settings& settings);

    /// Finds the symbols similar to the sample symbol on the page. Photos, scans
    /// and text are not drawn (if the sample stays visible without them), so they
    /// do not disturb the search, and neither are the lines and curves larger than
    /// the sample. The candidates are confirmed in images of the page drawn around
    /// them at a resolution, at which the sample has \ref Settings::fineSampleSize
    /// pixels, so also very small symbols (poles of a site plan of a few points)
    /// are distinguished. Returned centers are in the page coordinates.
    /// \param compiledPage Compiled page in its real colors
    /// \param page Page
    /// \param sampleRect Rectangle around the sample symbol in the page coordinates
    /// \param features Renderer features used to draw the page
    /// \param settings Settings
    static std::vector<Match> findOnPage(const pdf::PDFPrecompiledPage& compiledPage,
                                         const pdf::PDFPage* page,
                                         const QRectF& sampleRect,
                                         pdf::PDFRenderer::Features features,
                                         const Settings& settings);

    /// Sample symbol prepared on its sheet for the search on the sheets of the set
    /// (\ref prepareSample). It is immutable, so it can be used by more threads.
    class Sample
    {
    public:
        bool isValid() const { return m_data != nullptr; }

    private:
        friend class FixtureSymbolFinder;
        std::shared_ptr<const FixtureSymbolFinderSampleData> m_data;
    };

    /// Prepares the sample symbol for the search on more sheets: decides, what is
    /// not drawn for the search (photos, text, large paths, paths of other colors),
    /// creates the reduced sample of the coarse search and the sample of the
    /// confirmation. Returns an invalid sample, if there is no symbol in the rectangle.
    /// \param compiledPage Compiled page of the sample in its real colors
    /// \param page Page of the sample
    /// \param sampleRect Rectangle around the sample symbol in the page coordinates
    /// \param features Renderer features used to draw the page
    /// \param settings Settings
    /// \param control Cancellation of the preparation (can be nullptr)
    static Sample prepareSample(const pdf::PDFPrecompiledPage& compiledPage,
                                const pdf::PDFPage* page,
                                const QRectF& sampleRect,
                                pdf::PDFRenderer::Features features,
                                const Settings& settings,
                                const pdf::PDFOperationControl* control = nullptr);

    /// Finds the symbols similar to the prepared sample on a page (the page of the
    /// sample or any other sheet of the set). The page is drawn at the scale of the
    /// page of the sample, symbols of the same size in points are found. Returned
    /// centers are in the page coordinates. A cancelled search returns nothing.
    /// \param sample Prepared sample
    /// \param compiledPage Compiled page in its real colors
    /// \param page Page
    /// \param features Renderer features used to draw the page
    /// \param settings Settings (the same as for \ref prepareSample)
    /// \param control Cancellation of the search (can be nullptr)
    static std::vector<Match> findOnPage(const Sample& sample,
                                         const pdf::PDFPrecompiledPage& compiledPage,
                                         const pdf::PDFPage* page,
                                         pdf::PDFRenderer::Features features,
                                         const Settings& settings,
                                         const pdf::PDFOperationControl* control);

    /// Returns the bounding rectangle of the ink (non-white pixels) of the image
    /// inside the rectangle. Empty rectangle is returned, if there is no ink.
    /// \param image Grayscale image
    /// \param rect Rectangle
    static QRect getInkBoundingRect(const QImage& image, const QRect& rect);

    /// Creates a grayscale image, in which only the ink of the color of the sample
    /// is dark. The color of the sample is the color of its darkest pixels. Lines
    /// of other colors (light levels, isolines, colored backgrounds) become white,
    /// so they do not disturb the search. The image of a sample without any color
    /// (black symbol) keeps black and gray ink, colored ink becomes white.
    /// \param image Color image of the sheet
    /// \param sampleRect Rectangle around the sample symbol in the image
    static QImage createInkImage(const QImage& image, const QRect& sampleRect);

private:
    /// Finds the symbols similar to the prepared sample in the image of the page
    /// (see \ref findOnPage), without the search by the vector graphics
    static std::vector<Match> findInImage(const Sample& sample,
                                          const pdf::PDFPrecompiledPage& compiledPage,
                                          const pdf::PDFPage* page,
                                          pdf::PDFRenderer::Features features,
                                          const Settings& settings,
                                          const pdf::PDFOperationControl* control);
};

}   // namespace pdfplugin

#endif // FIXTURESYMBOLFINDER_H
