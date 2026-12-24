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

#include "fixturesymbolfinder.h"
#include "fixtureblockfinder.h"

#include "pdfexecutionpolicy.h"
#include "pdfoperationcontrol.h"
#include "pdfpage.h"
#include "pdfpainter.h"

#include <QLineF>
#include <QPainter>
#include <QThread>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <optional>
#include <unordered_map>

namespace pdfplugin
{

/// Implementation of the normalized cross correlation of the rotated sample
class FixtureSymbolFinderHelper
{
public:
    FixtureSymbolFinderHelper() = delete;

    /// Grayscale image with the integral images of the values and of the squares
    /// of the values, so the ink and the variance of any window are computed
    /// in constant time
    struct Image
    {
        int width = 0;
        int height = 0;
        std::vector<float> values;
        std::vector<double> sum;
        std::vector<double> sumOfSquares;

        double getSum(const std::vector<double>& table, int x, int y, int w, int h) const
        {
            const int stride = width + 1;
            return table[size_t(y + h) * stride + (x + w)] - table[size_t(y) * stride + (x + w)] - table[size_t(y + h) * stride + x] + table[size_t(y) * stride + x];
        }
    };

    /// Sample rotated by the angle (and scaled and mirrored). Pixels are stored as
    /// offsets from the center of the sample, only the pixels inside the transformed
    /// sample are used, so the neighbourhood of the symbol does not affect the correlation.
    struct RotatedTemplate
    {
        double angle = 0.0;
        double scale = 1.0;
        bool mirrored = false;
        int radius = 0;
        std::vector<qint16> offsetsX;
        std::vector<qint16> offsetsY;
        std::vector<float> values;
        double norm = 0.0;
        double mean = 0.0;

        bool isValid() const { return !values.empty() && norm > 1e-6; }
    };

    struct Candidate
    {
        /// Center in the image coordinates (pixel edges)
        QPointF center;
        double score = 0.0;
        double angle = 0.0;
        double scale = 1.0;
        bool mirrored = false;
        double edgeScore = 0.0;

        /// The symbol was confirmed only without its pixels covered by other drawing
        bool isOccluded = false;
    };

    /// Color of the ink of the sample, see \ref FixtureSymbolFinder::createInkImage
    struct InkColor
    {
        bool isValid = false;
        int red = 0;
        int green = 0;
        int blue = 0;
        int whiteDistance = 1;
    };

    /// Draws the area of the sheet (in the pixels of the image of the confirmation)
    /// as a grayscale ink image
    using AreaRenderer = std::function<QImage(const QRect&)>;

    /// Result of the coarse search
    struct CoarseResult
    {
        /// Candidates in the coordinates of the searched image
        std::vector<Candidate> candidates;

        /// Scale of the reduced image (relative to the searched image)
        double scale = 1.0;

        /// Step of the angles of the coarse search
        double angleStep = 360.0;

        /// Angle, by which the reduced sample is symmetric (only the angles
        /// below it were searched, a candidate can be rotated by its multiples)
        double symmetryAngle = 360.0;

        /// Mirror images were searched (the reduced sample is not symmetric)
        bool isMirrorSearched = false;

        /// Angles, by which the reduced sample rotated looks similar to the sample,
        /// although it is not symmetric (a small symbol with similar blobs on its
        /// opposite sides), the candidate can have a wrong orientation
        std::vector<double> ambiguousAngles;

        /// Angles of the mirror images, which look similar to the reduced sample,
        /// the candidate can be the mirror image rotated
        std::vector<double> ambiguousMirrorAngles;
    };

    /// Reduced sample of the coarse search with its templates. It is created once
    /// from the sheet of the sample and used on all searched sheets.
    struct CoarseSample
    {
        /// Scale of the reduced image (relative to the searched image)
        double scale = 1.0;

        /// Templates of the reduced sample (distinct angles, mirrored templates after them)
        std::vector<RotatedTemplate> templates;

        /// Minimal ink of a window of a candidate in the reduced image
        double minimalInk = 0.0;

        /// Threshold of the correlation in the reduced image
        double threshold = 0.0;

        /// Distance of the suppression of the candidates, which are not maximal
        double suppressDistance = 1.0;

        /// Parameters of the result (see \ref CoarseResult)
        double angleStep = 360.0;
        double symmetryAngle = 360.0;
        bool isMirrorSearched = false;
        std::vector<double> ambiguousAngles;
        std::vector<double> ambiguousMirrorAngles;

        bool isValid() const { return !templates.empty(); }
    };

    /// Creates the image, the integral images are computed only when requested
    static Image createImage(const QImage& image, bool integralImages);
    static RotatedTemplate createTemplate(const QImage& sample, double angle, double scale, bool mirrored);

    /// Creates the templates of the sample rotated by the angles, for each scale
    /// and mirroring, index is ((mirror * scales.size()) + scale) * angles.size() + angle
    static std::vector<RotatedTemplate> createTemplates(const QImage& sample, const std::vector<double>& angles, const std::vector<double>& scales, const std::vector<bool>& mirrors);

    /// Returns the angles of the full circle with the step not larger than the given step
    static std::vector<double> getAngles(double step);

    /// Returns the angle step, by which the farthest pixel of the sample moves
    /// by the given number of pixels
    static double getAngleStep(const QSize& sampleSize, double pixels);

    /// Returns the scales from 1 - tolerance to 1 + tolerance, the step is chosen
    /// so the farthest pixel of the sample moves by the given number of pixels
    static std::vector<double> getScales(const QSize& sampleSize, double tolerance, double pixels);

    /// Returns the normalized cross correlation of the template placed with its
    /// center at the given pixel. The correlation does not depend on the contrast,
    /// so a window, whose contrast differs too much from the contrast of the sample
    /// (gray drawing of other layers, smaller or larger symbols, dense hatching),
    /// has zero correlation.
    /// \param image Image
    /// \param tmpl Template
    /// \param x Horizontal position of the center
    /// \param y Vertical position of the center
    /// \param contrastTolerance Maximal ratio of the contrasts of the window and of the sample
    static double correlate(const Image& image, const RotatedTemplate& tmpl, int x, int y, double contrastTolerance);

    /// Returns the normalized cross correlation from the sums of the window under
    /// the template (\ref correlate), the sums are accumulated in the order of the
    /// pixels of the template
    static double getCorrelation(const RotatedTemplate& tmpl, float sum, float sumOfSquares, float numerator, double contrastTolerance);

    /// Correlates the template with the windows of a whole row of pixels at once
    /// (the loops over the row are vectorized by the compiler). The correlations
    /// are the same as computed by \ref correlate for each pixel.
    /// \param image Image
    /// \param tmpl Template
    /// \param y Row
    /// \param left First pixel of the row
    /// \param count Number of the pixels
    /// \param sums Buffer of the sums (3 * count values)
    /// \param contrastTolerance Maximal ratio of the contrasts of the window and of the sample
    /// \param scores Correlations of the pixels
    static void correlateRow(const Image& image, const RotatedTemplate& tmpl, int y, int left, int count, std::vector<float>& sums, double contrastTolerance, float* scores);

    /// Correlation of a symbol partially covered by other drawing
    struct OcclusionResult
    {
        double score = -1.0;
        double edgeScore = -1.0;
        double occludedFraction = 1.0;
        double visibleEdgeFraction = 0.0;
    };

    /// Returns the correlation of the ink and of the edges of the template placed
    /// with its center at the given pixel, the pixels covered by other drawing
    /// (a line or a text crossing the symbol, which was not removed) are not used.
    /// A covered pixel is darker than the template, and it is connected with the
    /// border of the template by covered pixels: a line or a text runs into the
    /// symbol from outside. Extra ink inside of the symbol (a cross in a circle,
    /// another symbol) is not ignored, nor is any missing ink. Edges of the
    /// covering drawing are ignored too.
    /// \param image Image
    /// \param edgeImage Edges of the image
    /// \param tmpl Template
    /// \param edgeTemplate Template of the edges (of the same transformation)
    /// \param x Horizontal position of the center
    /// \param y Vertical position of the center
    static OcclusionResult correlateOccluded(const Image& image, const Image& edgeImage, const RotatedTemplate& tmpl, const RotatedTemplate& edgeTemplate, int x, int y);

    /// Finds the local maxima of the correlation above the threshold
    /// \param image Image
    /// \param templates Templates (sample rotated by all angles)
    /// \param minimalInk Windows with less ink are skipped
    /// \param threshold Threshold
    static std::vector<Candidate> findCandidates(const Image& image, const std::vector<RotatedTemplate>& templates, double minimalInk, double threshold, const pdf::PDFOperationControl* control);

    /// Keeps only the best candidate from the candidates closer than the distance
    static std::vector<Candidate> suppressNonMaxima(std::vector<Candidate> candidates, double distance);

    /// Removes the weaker of the confirmed candidates, which cover the same symbol:
    /// the center of the weaker one lies in the central part of the stronger one
    /// (half of the size of the sample, which is rotated and scaled by the match),
    /// or nearer than the minimal distance
    static std::vector<Candidate> suppressOverlapping(std::vector<Candidate> candidates, const QSizeF& sampleSize, double minimalDistance);

    /// Blurs the grayscale image by a 3x3 box filter. Thin lines of the drawing
    /// are then less sensitive to the sub-pixel position and angle of the symbol.
    static QImage blur(const QImage& image);

    /// Returns the blurred magnitude of the gradient of the grayscale image. The
    /// correlation of the edges is more sensitive to the size of the symbol than
    /// the correlation of the ink (a filled rectangle correlates well with a little
    /// larger filled rectangle, but their edges do not overlap).
    static QImage getEdges(const QImage& image);

    /// Removes the confirmed symbols, whose ink overlaps the ink of another confirmed
    /// symbol: both are parts of a larger symbol (two single heads back to back are
    /// a double head, which is another fixture type)
    /// \param candidates Confirmed symbols
    /// \param similarCandidates Candidates, which are similar to the sample, but not confirmed. A symbol
    ///        sharing its ink with such a candidate is a part of a larger symbol, whose other part
    ///        is covered by other drawing (a light level over one head of a double head). One of
    ///        them must be partially covered.
    /// \param sample Sample (without the margin) in the resolution of the confirmation
    /// \param fineScale Scale of the image of the confirmation
    static std::vector<Candidate> removeSharedInk(std::vector<Candidate> candidates, std::vector<Candidate> similarCandidates, const QImage& sample, double fineScale);

    /// Adds a white margin around the sample. The symbol is expected to be isolated,
    /// so parts of larger shapes (ends of thick lines, filled rectangles), which
    /// look like the symbol only inside its bounding rectangle, are not found.
    static QImage addMargin(const QImage& sample, int margin);

    /// Returns the copy of the area of the grayscale image, the pixels outside
    /// of the image are white
    static QImage copyArea(const QImage& image, const QRect& area);

    /// Sample placed in the middle of a white image
    struct SampleImage
    {
        Image image;
        int x = 0;
        int y = 0;
    };

    /// Places the sample in the middle of a white image, so every template
    /// of the sample (of the given maximal radius) fits into the image
    static SampleImage createSampleImage(const QImage& sample, int radius);

    /// Returns the best correlation of the template with the sample placed
    /// in the middle of a white image (the template can be shifted by one pixel)
    static double correlateWithSample(const SampleImage& sampleImage, const RotatedTemplate& tmpl);

    /// Returns the number of the first templates, which are enough for the search,
    /// because the sample is symmetric: a sample, which looks the same when it is
    /// rotated by some angle (a dot or a circle by any angle, a square by 90 degrees,
    /// a rectangle by 180 degrees), is searched only by the angles below that angle.
    /// \param sample Sample
    /// \param templates Templates of the sample rotated by the angles of the full circle
    static size_t getDistinctTemplateCount(const QImage& sample, const std::vector<RotatedTemplate>& templates);

    /// Returns true, if the mirror image of the sample differs from the sample
    /// rotated by any angle (only such samples are searched also mirrored)
    /// \param sample Sample
    /// \param mirroredTemplates Mirrored templates of the sample rotated by the angles of the full circle
    static bool isMirrorDistinct(const QImage& sample, const std::vector<RotatedTemplate>& mirroredTemplates);

    /// Angles of the templates (local maxima), which are similar to the sample
    /// by the ambiguity threshold, angles closer to zero than the minimal angle
    /// are skipped
    static std::vector<double> getAmbiguousAngles(const QImage& sample, const std::vector<RotatedTemplate>& templates, double minimalAngle);

    /// Returns the amount of the ink (sum of 255 - value) in the rectangle
    static double getInk(const QImage& image, const QRect& rect);

    /// Minimal distance of a pixel from the white paper to be ink (0 - 255)
    static constexpr int MINIMAL_INK_DISTANCE = 64;

    /// Minimal difference of the color channels of a saturated color (0 - 255)
    static constexpr int MINIMAL_SATURATION = 96;

    /// Returns the color of the ink of the sample: the color of its darkest
    /// pixels, or the saturated color covering most of its ink
    static InkColor getInkColor(const QImage& colorImage, const QRect& sampleRect);

    /// Creates the grayscale image, in which only the ink of the color is dark
    static QImage applyInkColor(const QImage& image, const InkColor& inkColor);

    /// Returns the reduced (and blurred) image of the coarse search
    /// \param grayImage Grayscale image of the sheet
    /// \param scale Scale of the reduced image
    static QImage createCoarseImage(const QImage& grayImage, double scale);

    /// Creates the reduced sample and its templates
    /// \param coarseImage Reduced image of the sheet of the sample (\ref createCoarseImage)
    /// \param inkRect Rectangle of the ink of the sample in the searched (not reduced) image
    /// \param scale Scale of the reduced image
    /// \param settings Settings
    static CoarseSample createCoarseSample(const QImage& coarseImage, const QRect& inkRect, double scale, const FixtureSymbolFinder::Settings& settings);

    /// Returns the scale of the reduced image for the sample of the given size (pixels)
    /// \param sampleSize Size of the sample in the searched image
    /// \param coarseSampleSize Size of the reduced sample
    static double getCoarseScale(int sampleSize, int coarseSampleSize);

    /// Returns the estimated work of the coarse search of the image: the number of
    /// the multiplications of the first pass over the angles (the windows of blank
    /// paper are skipped, so the work depends on the density of the drawing)
    /// \param image Reduced image with its integral images
    /// \param sample Reduced sample
    static double getCoarseWork(const Image& image, const CoarseSample& sample);

    /// Finds the candidates in the reduced image
    /// \param coarseImage Reduced image of the sheet with its integral images (\ref createCoarseImage)
    /// \param sample Reduced sample
    /// \param control Cancellation of the search (can be nullptr)
    static CoarseResult searchCoarse(const Image& coarseImage, const CoarseSample& sample, const pdf::PDFOperationControl* control);

    /// Confirms the candidates in the image of the higher resolution and refines
    /// their position, angle, size and mirroring. Areas of the image around the
    /// candidates are drawn by the renderer one after another.
    /// \param candidates Candidates in the coordinates of the searched image
    /// \param sample Grayscale image of the sample in the resolution of the confirmation
    /// \param fineScale Scale of the image of the confirmation relative to the searched image
    /// \param coarse Result of the coarse search
    /// \param renderer Renderer of the areas
    /// \param settings Settings
    static std::vector<Candidate> confirm(const QImage& sample,
                                          double fineScale,
                                          const CoarseResult& coarse,
                                          const AreaRenderer& renderer,
                                          const FixtureSymbolFinder::Settings& settings,
                                          const pdf::PDFOperationControl* control);

    /// Minimal standard deviation of the window, windows with lower deviation
    /// (blank paper) are skipped
    static constexpr double MIN_DEVIATION = 2.0;

    /// Step of the angles tried first in the coarse search, and how much lower
    /// than the threshold their correlation can be to try the remaining angles
    static constexpr size_t ANGLE_PREVIEW_STEP = 3;

    /// A row of the coarse search is correlated at once (vectorized), if at least
    /// one pixel of this number of pixels has to be correlated, otherwise pixel by pixel
    static constexpr size_t DENSE_ROW_FRACTION = 4;

    /// Sizes of the reduced sample: the first one is used, unless the coarse search
    /// would be too long (a tiny sample on a dense sheet), then a smaller one
    static constexpr int SMALLER_COARSE_SAMPLE_SIZES[] = { 9, 7, 6 };

    /// Work of the coarse search (\ref getCoarseWork), above which a smaller reduced
    /// sample is used. Its work grows with the fifth power of the size of the reduced
    /// sample (pixels of the image, angles and pixels of the templates).
    static constexpr double COARSE_WORK_LIMIT = 2.0e9;
    static constexpr double ANGLE_PREVIEW_TOLERANCE = 0.2;

    /// Maximal ratio of the contrast (standard deviation) of the window and of the sample
    static constexpr double COARSE_CONTRAST_TOLERANCE = 2.0;
    static constexpr double FINE_CONTRAST_TOLERANCE = 1.5;

    /// Minimal correlation of the sample and of the rotated sample of a symmetric symbol
    static constexpr double SYMMETRY_THRESHOLD = 0.92;

    /// The reduced sample rotated (or mirrored) by an angle is mistakable for the
    /// sample, if their correlation is at least this value
    static constexpr double AMBIGUITY_THRESHOLD = 0.75;

    /// The threshold of the coarse search is lower than the threshold of the search,
    /// it is derived from the threshold not higher than this limit
    static constexpr double COARSE_THRESHOLD_LIMIT = 0.8;

    /// The correlation of the edges of a confirmed symbol can be lower than
    /// the threshold by this tolerance (edges are thin and more sensitive
    /// to the drawing of the symbol than the ink)
    static constexpr double EDGE_THRESHOLD_TOLERANCE = 0.05;

    /// The similarity of a candidate, which is not confirmed, but which can be a part
    /// of a larger symbol, is lower than the threshold at most by this tolerance (\ref removeSharedInk)
    static constexpr double SIMILAR_CANDIDATE_TOLERANCE = 0.2;

    /// A pixel of the image darker than the template by this difference is
    /// extra ink (it can be covered by other drawing)
    static constexpr float EXTRA_INK_DIFFERENCE = 96.0f;

    /// Maximal part of the template covered by other drawing
    static constexpr double MAX_OCCLUDED_FRACTION = 0.25;

    /// Minimal part of the edges of the template, which are not covered
    static constexpr double MIN_VISIBLE_EDGE_FRACTION = 0.75;

    /// Pixel of a template darker than this level is the ink of the symbol (\ref removeSharedInk)
    static constexpr float SHARED_INK_LEVEL = 128.0f;

    /// Part of the ink of a symbol shared with another found symbol, by which
    /// both are parts of a larger symbol (\ref removeSharedInk)
    static constexpr double MIN_SHARED_INK_FRACTION = 0.03;

    /// Part of the ink shared with another found symbol, above which it is the same symbol found twice
    static constexpr double MAX_SHARED_INK_FRACTION = 0.5;

    /// Size of the cells, by which the candidates are grouped into the areas drawn
    /// for the confirmation, in pixels of the image of the confirmation
    static constexpr int CONFIRMATION_CELL_SIZE = 1024;

    /// Many candidates are spread over the whole sheet (a small sample on a dense
    /// sheet), then they are grouped into larger cells, so the sheet is drawn less
    /// times (each drawing goes through all paths of the page)
    static constexpr size_t MANY_CANDIDATES = 2000;
    static constexpr int LARGE_CONFIRMATION_CELL_SIZE = 2048;
};

/// Sample prepared on its sheet: the way, in which the sheets are drawn for the
/// search (what is removed from them), the scale of the images, the reduced sample
/// with its templates and the sample of the confirmation
struct FixtureSymbolFinderSampleData
{
    /// Pixels of the image of the sheet of the sample (the scale is reduced for large sheets)
    static constexpr double MAXIMAL_PIXELS = 24.0e6;

    /// Pixels of the image of another sheet at the scale of the sheet of the sample
    /// (larger sheets are skipped)
    static constexpr double MAXIMAL_PIXELS_OF_OTHER_SHEETS = 4.0 * MAXIMAL_PIXELS;

    /// Smallest radius of a shape of the sample compared with the marks of the drawing (relative to the size of the sample)
    static constexpr double MINIMAL_MARK_SIZE = 0.05;

    /// Number of the shapes of the sample, above which its marks are not searched
    static constexpr size_t MAXIMAL_SAMPLE_SHAPES = 64;

    /// Number of the marks of the sheet tested, if they are alone
    static constexpr size_t MAXIMAL_TESTED_MARKS = 500;

    /// Number of the marks alone on the sheet, from which a mark is not a part of the symbol
    static constexpr size_t MINIMAL_ALONE_MARKS = 3;

    /// Part of the lines of the sample, which must stay without the marks
    static constexpr double MINIMAL_KEPT_LENGTH = 0.25;

    /// Number of the symbols (with the sample), which must be found without the marks
    static constexpr size_t MINIMAL_MATCHES_WITHOUT_MARKS = 3;

    /// Marks at the same place of more symbols are a part of the symbol, if the
    /// probability, that they are there by chance, is lower than this value
    static constexpr double MINIMAL_CHANCE_PROBABILITY = 0.02;

    /// Paths larger than this multiple of the sample are not drawn
    static constexpr double LARGE_PATH_FACTOR = 1.5;

    /// Minimal ink of the sample drawn without the large paths (relative to the
    /// ink of the sample drawn with them)
    static constexpr double MINIMAL_INK_OF_SMALL_PATHS = 0.25;

    /// Tolerance of the colors of the paths of the ink of the sample (0 - 255)
    static constexpr int INK_COLOR_TOLERANCE = 48;

    /// Minimal ink of the sample drawn only by the paths of the ink color
    /// (relative to the ink of the sample drawn by all paths)
    static constexpr double MINIMAL_INK_OF_INK_COLOR = 0.5;

    /// Part of the lines of the block drawn at the place, whose image is similar to the sample
    static constexpr double MINIMAL_DRAWN_PART = 0.85;

    /// Threshold of the similarity of the symbols of a scanned or rasterized sheet, their
    /// pixels are blurred and the lines of the drawing can't be removed from them
    static constexpr double SCANNED_SYMBOL_THRESHOLD = 0.8;

    /// Pixels of the image of the search per point of the page
    double scale = 1.0;

    bool removeImages = false;
    bool removeText = false;

    /// Paths larger than this size are removed (zero means that no path is removed)
    double largePathSize = 0.0;

    bool removeOtherColors = false;
    FixtureSymbolFinderHelper::InkColor inkColor;
    int inkColorTolerance = 0;

    /// Marks of the drawing, which are not a part of the symbol (\ref getForeignShapes)
    pdf::PDFPrecompiledPage::VectorShapes foreignShapes;

    /// Matches on the sheet of the sample, if they were already found, when the
    /// sample was prepared
    bool hasSamplePageMatches = false;
    std::vector<FixtureSymbolFinder::Match> samplePageMatches;

    /// Size of the ink of the sample in the image of the search
    QSize inkSize;

    /// Reduced samples of the coarse search, from the largest one (the default size
    /// of the reduced sample) to the smallest one, used on dense sheets
    std::vector<FixtureSymbolFinderHelper::CoarseSample> coarseSamples;

    /// Grayscale ink image of the sheet of the sample
    QImage sampleGrayImage;

    /// Scale of the images of the confirmation relative to the image of the search
    double fineScale = 1.0;

    /// Sample of the confirmation
    QImage fineSample;

    const pdf::PDFPage* samplePage = nullptr;
    pdf::PDFObjectReference samplePageReference;

    /// Transformation of the sheet of the sample into the image of the search
    QTransform samplePagePointToImagePoint;

    /// Center of the ink of the sample in the image of the search
    QPointF inkCenter;

    /// Sample as a block of a CAD drawing (invalid, if the sample is not a block)
    FixtureBlockFinder::Block block;

    /// Adds the copies of the block, whose image is not similar enough to the sample
    /// (they lie on other lines of the drawing), and removes the matches, which are
    /// another symbol with the same lines or where the lines of the symbol are not drawn
    /// \param matches Symbols found in the image
    /// \param blocks Symbols found by the vector graphics
    /// \param drawing Paths of the page
    /// \param page Page
    std::vector<FixtureSymbolFinder::Match> combineMatches(const std::vector<FixtureSymbolFinder::Match>& matches,
                                                           const FixtureBlockFinder::Result& blocks,
                                                           const FixtureBlockFinder::Drawing& drawing,
                                                           const pdf::PDFPage* page) const;

    /// Returns the transformation of the page into the image of the search
    QTransform getPagePointToImagePoint(const pdf::PDFPage* page, QSize* imageSize) const;

    /// Returns the page without the content, which is not drawn for the search
    pdf::PDFPrecompiledPage createPageToSearch(const pdf::PDFPrecompiledPage& compiledPage) const;

    /// Draws the area of the page in the image enlarged by the scale
    static QImage drawPage(const pdf::PDFPrecompiledPage& pageToDraw,
                           const pdf::PDFPage* page,
                           const QTransform& pagePointToImagePoint,
                           const QRect& area,
                           double areaScale,
                           pdf::PDFRenderer::Features features);

    /// Returns true, if the image of the sample can be searched. It can't be searched,
    /// if there is no ink or if the ink has no shape (dense lines around the symbol).
    bool hasImage() const { return !fineSample.isNull(); }

    /// Prepares the sample (see \ref FixtureSymbolFinder::prepareSample), the image
    /// of the sample can be missing (\ref hasImage)
    /// \param foreignShapes Marks of the drawing, which are not drawn
    static std::shared_ptr<FixtureSymbolFinderSampleData> create(const pdf::PDFPrecompiledPage& compiledPage,
                                                                 const pdf::PDFPage* page,
                                                                 const QRectF& sampleRect,
                                                                 pdf::PDFRenderer::Features features,
                                                                 const FixtureSymbolFinder::Settings& settings,
                                                                 pdf::PDFPrecompiledPage::VectorShapes foreignShapes);

    /// Shapes are the same marks (also rotated)
    static bool isSameShape(const pdf::PDFPrecompiledPage::VectorShape& left, const pdf::PDFPrecompiledPage::VectorShape& right);

    /// Removes the shapes, which are the same as some of the marks
    static void removeShapes(pdf::PDFPrecompiledPage& page, const pdf::PDFPrecompiledPage::VectorShapes& marks);

    /// Returns the shapes in the rectangle of the sample, which can be other marks
    /// of the drawing: they are on the sheet also alone, without the other shapes
    /// of the sample next to them
    /// \param shapes Shapes of the sheet
    /// \param sampleRect Rectangle of the sample in the page coordinates
    static pdf::PDFPrecompiledPage::VectorShapes getForeignShapes(const pdf::PDFPrecompiledPage::VectorShapes& shapes, const QRectF& sampleRect);

    /// Checks the marks by the symbols found without them. A mark at the same place of
    /// another symbol is a part of the symbol (a double circle is another fixture type than
    /// a circle), and so is a mark inside of the symbol, unless it is at other
    /// places of the other symbols. Returns the marks, which are really not a part of the symbol.
    /// \param marks Marks removed from the sample and from the sheet
    /// \param shapes Shapes of the sheet
    /// \param matches Symbols found on the sheet of the sample without the marks
    /// \param sampleRect Rectangle of the sample in the page coordinates
    pdf::PDFPrecompiledPage::VectorShapes getConfirmedForeignShapes(const pdf::PDFPrecompiledPage::VectorShapes& marks,
                                                                    const pdf::PDFPrecompiledPage::VectorShapes& shapes,
                                                                    const std::vector<FixtureSymbolFinder::Match>& matches,
                                                                    const QRectF& sampleRect,
                                                                    const pdf::PDFPage* page) const;
};

/// Points of the page grouped by the cells of a grid
class FixtureSymbolFinderPointGrid
{
public:
    explicit FixtureSymbolFinderPointGrid(double cellSize) : m_cellSize(cellSize) { }

    void add(const QPointF& point) { m_cells[getKey(getCell(point.x()), getCell(point.y()))].push_back(point); }

    /// Calls the function for each point not farther than the radius
    template<typename Function>
    void forEach(const QPointF& center, double radius, Function function) const
    {
        for (qint64 y = getCell(center.y() - radius); y <= getCell(center.y() + radius); ++y)
        {
            for (qint64 x = getCell(center.x() - radius); x <= getCell(center.x() + radius); ++x)
            {
                auto it = m_cells.find(getKey(x, y));
                if (it == m_cells.cend())
                {
                    continue;
                }

                for (const QPointF& point : it->second)
                {
                    if (QLineF(center, point).length() <= radius)
                    {
                        function(point);
                    }
                }
            }
        }
    }

private:
    qint64 getCell(double value) const { return qint64(std::floor(value / m_cellSize)); }
    static quint64 getKey(qint64 x, qint64 y) { return (quint64(quint32(qint32(x))) << 32) | quint32(qint32(y)); }

    double m_cellSize = 1.0;
    std::unordered_map<quint64, std::vector<QPointF>> m_cells;
};

FixtureSymbolFinderHelper::Image FixtureSymbolFinderHelper::createImage(const QImage& image, bool integralImages)
{
    Image result;
    result.width = image.width();
    result.height = image.height();
    result.values.resize(size_t(result.width) * result.height);

    if (!integralImages)
    {
        for (int y = 0; y < result.height; ++y)
        {
            const uchar* line = image.constScanLine(y);
            std::copy(line, line + result.width, result.values.begin() + size_t(y) * result.width);
        }
        return result;
    }

    result.sum.assign(size_t(result.width + 1) * (result.height + 1), 0.0);
    result.sumOfSquares.assign(size_t(result.width + 1) * (result.height + 1), 0.0);

    const size_t stride = size_t(result.width) + 1;
    for (int y = 0; y < result.height; ++y)
    {
        const uchar* line = image.constScanLine(y);
        double rowSum = 0.0;
        double rowSumOfSquares = 0.0;
        for (int x = 0; x < result.width; ++x)
        {
            const float value = line[x];
            result.values[size_t(y) * result.width + x] = value;
            rowSum += value;
            rowSumOfSquares += double(value) * value;
            result.sum[(y + 1) * stride + (x + 1)] = result.sum[y * stride + (x + 1)] + rowSum;
            result.sumOfSquares[(y + 1) * stride + (x + 1)] = result.sumOfSquares[y * stride + (x + 1)] + rowSumOfSquares;
        }
    }

    return result;
}

FixtureSymbolFinderHelper::RotatedTemplate FixtureSymbolFinderHelper::createTemplate(const QImage& sample, double angle, double scale, bool mirrored)
{
    RotatedTemplate result;
    result.angle = angle;
    result.scale = scale;
    result.mirrored = mirrored;

    const int width = sample.width();
    const int height = sample.height();
    if (width <= 0 || height <= 0 || scale <= 0.0)
    {
        return result;
    }

    const double centerX = (width - 1) * 0.5;
    const double centerY = (height - 1) * 0.5;
    const double radians = qDegreesToRadians(angle);
    const double cosAngle = std::cos(radians) / scale;
    const double sinAngle = std::sin(radians) / scale;
    result.radius = qCeil(std::hypot(width, height) * 0.5 * scale);

    auto getPixel = [&sample](int x, int y) { return double(sample.constScanLine(y)[x]); };

    double sum = 0.0;
    for (int dy = -result.radius; dy <= result.radius; ++dy)
    {
        for (int dx = -result.radius; dx <= result.radius; ++dx)
        {
            // Point of the sample, which is transformed onto this pixel. The mirror
            // image is mirrored horizontally first, then rotated.
            const double rx = cosAngle * dx + sinAngle * dy;
            const double sx = (mirrored ? -rx : rx) + centerX;
            const double sy = -sinAngle * dx + cosAngle * dy + centerY;
            if (sx < -0.5 || sy < -0.5 || sx > width - 0.5 || sy > height - 0.5)
            {
                continue;
            }

            const double x = qBound(0.0, sx, double(width - 1));
            const double y = qBound(0.0, sy, double(height - 1));
            const int x0 = qFloor(x);
            const int y0 = qFloor(y);
            const int x1 = qMin(x0 + 1, width - 1);
            const int y1 = qMin(y0 + 1, height - 1);
            const double fx = x - x0;
            const double fy = y - y0;
            const double value = (getPixel(x0, y0) * (1.0 - fx) + getPixel(x1, y0) * fx) * (1.0 - fy) +
                                 (getPixel(x0, y1) * (1.0 - fx) + getPixel(x1, y1) * fx) * fy;

            result.offsetsX.push_back(qint16(dx));
            result.offsetsY.push_back(qint16(dy));
            result.values.push_back(float(value));
            sum += value;
        }
    }

    const double mean = result.values.empty() ? 0.0 : sum / result.values.size();
    double sumOfSquares = 0.0;
    for (float& value : result.values)
    {
        value = float(value - mean);
        sumOfSquares += double(value) * value;
    }

    result.norm = std::sqrt(sumOfSquares);
    result.mean = mean;
    return result;
}

std::vector<FixtureSymbolFinderHelper::RotatedTemplate> FixtureSymbolFinderHelper::createTemplates(const QImage& sample,
                                                                                                   const std::vector<double>& angles,
                                                                                                   const std::vector<double>& scales,
                                                                                                   const std::vector<bool>& mirrors)
{
    std::vector<RotatedTemplate> templates(mirrors.size() * scales.size() * angles.size());
    std::vector<size_t> indices(templates.size());
    std::iota(indices.begin(), indices.end(), 0);
    pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, indices.cbegin(), indices.cend(), [&](size_t index)
    {
        const size_t angleIndex = index % angles.size();
        const size_t scaleIndex = (index / angles.size()) % scales.size();
        const bool mirrored = mirrors[index / (angles.size() * scales.size())];
        templates[index] = createTemplate(sample, angles[angleIndex], scales[scaleIndex], mirrored);
    });
    return templates;
}

std::vector<double> FixtureSymbolFinderHelper::getAngles(double step)
{
    const int count = qMax(1, qCeil(360.0 / step - 1e-6));
    std::vector<double> angles(count, 0.0);
    for (int i = 0; i < count; ++i)
    {
        angles[i] = 360.0 * i / count;
    }
    return angles;
}

double FixtureSymbolFinderHelper::getAngleStep(const QSize& sampleSize, double pixels)
{
    const double radius = std::max(std::hypot(sampleSize.width(), sampleSize.height()) * 0.5, 1.0);
    return qRadiansToDegrees(std::atan(pixels / radius));
}

std::vector<double> FixtureSymbolFinderHelper::getScales(const QSize& sampleSize, double tolerance, double pixels)
{
    std::vector<double> scales;
    const double radius = std::max(std::hypot(sampleSize.width(), sampleSize.height()) * 0.5, 1.0);
    const int stepCount = tolerance > 0.0 ? qBound(1, qCeil(tolerance * radius / pixels), 2) : 0;
    for (int i = -stepCount; i <= stepCount; ++i)
    {
        scales.push_back(1.0 + tolerance * i / qMax(stepCount, 1));
    }

    // The scale 1 is the first one
    std::stable_sort(scales.begin(), scales.end(), [](double l, double r) { return std::abs(l - 1.0) < std::abs(r - 1.0); });
    return scales;
}

double FixtureSymbolFinderHelper::getCorrelation(const RotatedTemplate& tmpl, float sum, float sumOfSquares, float numerator, double contrastTolerance)
{
    const double n = double(tmpl.values.size());
    const double variance = std::max(double(sumOfSquares) - double(sum) * sum / n, 0.0);
    if (variance < MIN_DEVIATION * MIN_DEVIATION * n)
    {
        return 0.0;
    }

    // Sum of squared deviations of the template is the square of its norm
    const double templateVariance = tmpl.norm * tmpl.norm;
    const double toleranceSquared = contrastTolerance * contrastTolerance;
    if (variance * toleranceSquared < templateVariance || variance > templateVariance * toleranceSquared)
    {
        return 0.0;
    }

    return numerator / (tmpl.norm * std::sqrt(variance));
}

double FixtureSymbolFinderHelper::correlate(const Image& image, const RotatedTemplate& tmpl, int x, int y, double contrastTolerance)
{
    if (x < tmpl.radius || y < tmpl.radius || x + tmpl.radius >= image.width || y + tmpl.radius >= image.height)
    {
        return -1.0;
    }

    const size_t count = tmpl.values.size();
    const float* center = image.values.data() + size_t(y) * image.width + x;

    float sum = 0.0f;
    float sumOfSquares = 0.0f;
    float numerator = 0.0f;
    for (size_t i = 0; i < count; ++i)
    {
        const float value = center[ptrdiff_t(tmpl.offsetsY[i]) * image.width + tmpl.offsetsX[i]];
        sum += value;
        sumOfSquares += value * value;
        numerator += value * tmpl.values[i];
    }

    return getCorrelation(tmpl, sum, sumOfSquares, numerator, contrastTolerance);
}

void FixtureSymbolFinderHelper::correlateRow(const Image& image, const RotatedTemplate& tmpl, int y, int left, int count, std::vector<float>& sums, double contrastTolerance, float* scores)
{
    sums.assign(size_t(count) * 3, 0.0f);
    float* __restrict sum = sums.data();
    float* __restrict sumOfSquares = sum + count;
    float* __restrict numerator = sumOfSquares + count;

    // Each pixel accumulates the pixels of the template in the same order
    // as in correlate, so the correlations are exactly the same
    const size_t templateCount = tmpl.values.size();
    for (size_t i = 0; i < templateCount; ++i)
    {
        const float* __restrict values = image.values.data() + size_t(y + tmpl.offsetsY[i]) * image.width + (left + tmpl.offsetsX[i]);
        const float templateValue = tmpl.values[i];
        for (int x = 0; x < count; ++x)
        {
            const float value = values[x];
            sum[x] += value;
            sumOfSquares[x] += value * value;
            numerator[x] += value * templateValue;
        }
    }

    for (int x = 0; x < count; ++x)
    {
        scores[x] = float(getCorrelation(tmpl, sum[x], sumOfSquares[x], numerator[x], contrastTolerance));
    }
}

FixtureSymbolFinderHelper::OcclusionResult FixtureSymbolFinderHelper::correlateOccluded(const Image& image,
                                                                                         const Image& edgeImage,
                                                                                         const RotatedTemplate& tmpl,
                                                                                         const RotatedTemplate& edgeTemplate,
                                                                                         int x,
                                                                                         int y)
{
    OcclusionResult result;

    const int radius = tmpl.radius;
    const size_t count = tmpl.values.size();
    if (x < radius || y < radius || x + radius >= image.width || y + radius >= image.height || edgeTemplate.values.size() != count || count == 0)
    {
        return result;
    }

    // Pixels of the template in the square window around the center
    const int side = 2 * radius + 1;
    std::vector<int> windowIndices(size_t(side) * side, -1);
    std::vector<float> imageValues(count, 0.0f);
    std::vector<bool> isExtraInk(count, false);
    const float* center = image.values.data() + size_t(y) * image.width + x;
    for (size_t i = 0; i < count; ++i)
    {
        windowIndices[size_t(tmpl.offsetsY[i] + radius) * side + (tmpl.offsetsX[i] + radius)] = int(i);
        imageValues[i] = center[ptrdiff_t(tmpl.offsetsY[i]) * image.width + tmpl.offsetsX[i]];
        isExtraInk[i] = imageValues[i] < tmpl.values[i] + tmpl.mean - EXTRA_INK_DIFFERENCE;
    }

    auto getIndex = [&](int dx, int dy)
    {
        if (dx < -radius || dy < -radius || dx > radius || dy > radius)
        {
            return -1;
        }
        return windowIndices[size_t(dy + radius) * side + (dx + radius)];
    };

    // Covered pixels are the extra ink connected with the border of the template
    std::vector<bool> isOccluded(count, false);
    std::vector<size_t> stack;
    for (size_t i = 0; i < count; ++i)
    {
        const int dx = tmpl.offsetsX[i];
        const int dy = tmpl.offsetsY[i];
        const bool isBorder = getIndex(dx - 1, dy) < 0 || getIndex(dx + 1, dy) < 0 || getIndex(dx, dy - 1) < 0 || getIndex(dx, dy + 1) < 0;
        if (isBorder && isExtraInk[i])
        {
            isOccluded[i] = true;
            stack.push_back(i);
        }
    }

    while (!stack.empty())
    {
        const size_t i = stack.back();
        stack.pop_back();
        for (int ny = -1; ny <= 1; ++ny)
        {
            for (int nx = -1; nx <= 1; ++nx)
            {
                const int neighbour = getIndex(tmpl.offsetsX[i] + nx, tmpl.offsetsY[i] + ny);
                if (neighbour >= 0 && isExtraInk[neighbour] && !isOccluded[neighbour])
                {
                    isOccluded[neighbour] = true;
                    stack.push_back(size_t(neighbour));
                }
            }
        }
    }

    const size_t occludedCount = size_t(std::count(isOccluded.cbegin(), isOccluded.cend(), true));
    result.occludedFraction = double(occludedCount) / count;

    // Edges of the covering drawing lie around the covered pixels
    constexpr int edgeMargin = 2;
    std::vector<bool> isEdgeOccluded = isOccluded;
    for (size_t i = 0; i < count; ++i)
    {
        if (!isOccluded[i])
        {
            continue;
        }

        for (int ny = -edgeMargin; ny <= edgeMargin; ++ny)
        {
            for (int nx = -edgeMargin; nx <= edgeMargin; ++nx)
            {
                const int neighbour = getIndex(tmpl.offsetsX[i] + nx, tmpl.offsetsY[i] + ny);
                if (neighbour >= 0)
                {
                    isEdgeOccluded[neighbour] = true;
                }
            }
        }
    }

    // Normalized cross correlation of the pixels, which are not covered
    auto correlateMasked = [&](const std::vector<float>& values, const std::vector<float>& templateValues, const std::vector<bool>& isMasked)
    {
        double n = 0.0;
        double sumI = 0.0;
        double sumT = 0.0;
        double sumII = 0.0;
        double sumTT = 0.0;
        double sumIT = 0.0;
        for (size_t i = 0; i < count; ++i)
        {
            if (isMasked[i])
            {
                continue;
            }

            const double imageValue = values[i];
            const double templateValue = templateValues[i];
            n += 1.0;
            sumI += imageValue;
            sumT += templateValue;
            sumII += imageValue * imageValue;
            sumTT += templateValue * templateValue;
            sumIT += imageValue * templateValue;
        }

        if (n < 0.5 * count)
        {
            return -1.0;
        }

        const double varianceI = std::max(sumII - sumI * sumI / n, 0.0);
        const double varianceT = std::max(sumTT - sumT * sumT / n, 0.0);
        const double toleranceSquared = FINE_CONTRAST_TOLERANCE * FINE_CONTRAST_TOLERANCE;
        if (varianceI < MIN_DEVIATION * MIN_DEVIATION * n || varianceT < MIN_DEVIATION * MIN_DEVIATION * n ||
            varianceI * toleranceSquared < varianceT || varianceI > varianceT * toleranceSquared)
        {
            return 0.0;
        }

        return (sumIT - sumI * sumT / n) / std::sqrt(varianceI * varianceT);
    };

    std::vector<float> edgeValues(count, 0.0f);
    const float* edgeCenter = edgeImage.values.data() + size_t(y) * edgeImage.width + x;
    for (size_t i = 0; i < count; ++i)
    {
        edgeValues[i] = edgeCenter[ptrdiff_t(tmpl.offsetsY[i]) * edgeImage.width + tmpl.offsetsX[i]];
    }

    // Edges of the symbol must stay mostly visible, otherwise a larger symbol,
    // whose ink around the sample looks like a covering drawing, would be found
    double edges = 0.0;
    double visibleEdges = 0.0;
    for (size_t i = 0; i < count; ++i)
    {
        // Edge image is dark at the edges (255 - magnitude)
        const double edge = 255.0 - (edgeTemplate.values[i] + edgeTemplate.mean);
        edges += edge;
        if (!isEdgeOccluded[i])
        {
            visibleEdges += edge;
        }
    }
    result.visibleEdgeFraction = edges > 0.0 ? visibleEdges / edges : 0.0;

    result.score = correlateMasked(imageValues, tmpl.values, isOccluded);
    result.edgeScore = correlateMasked(edgeValues, edgeTemplate.values, isEdgeOccluded);
    return result;
}

std::vector<FixtureSymbolFinderHelper::Candidate> FixtureSymbolFinderHelper::findCandidates(const Image& image,
                                                                                             const std::vector<RotatedTemplate>& templates,
                                                                                             double minimalInk,
                                                                                             double threshold,
                                                                                             const pdf::PDFOperationControl* control)
{
    std::vector<Candidate> candidates;
    if (templates.empty())
    {
        return candidates;
    }

    int radius = 0;
    size_t minimalCount = std::numeric_limits<size_t>::max();
    for (const RotatedTemplate& tmpl : templates)
    {
        radius = std::max(radius, tmpl.radius);
        minimalCount = std::min(minimalCount, tmpl.values.size());
    }

    const int width = image.width;
    const int height = image.height;
    if (width <= 2 * radius || height <= 2 * radius)
    {
        return candidates;
    }

    std::vector<float> scores(size_t(width) * height, -1.0f);
    std::vector<int> bestTemplates(size_t(width) * height, 0);
    std::vector<int> rows(height - 2 * radius);
    std::iota(rows.begin(), rows.end(), radius);

    const int side = 2 * radius + 1;
    const double windowArea = double(side) * side;
    const double minimalVariance = MIN_DEVIATION * MIN_DEVIATION * double(minimalCount);
    const float previewThreshold = templates.size() > ANGLE_PREVIEW_STEP ? float(threshold - ANGLE_PREVIEW_TOLERANCE) : -1.0f;

    const int rowLength = width - 2 * radius;
    pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, rows.cbegin(), rows.cend(), [&](int y)
    {
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            return;
        }

        // The square around the pixel contains the rotated symbol for any angle,
        // so its ink and its variance are bounds independent of the angle (the sum
        // of squared deviations of a window is not lower than of its part).
        std::vector<int> activePixels;
        activePixels.reserve(rowLength);
        for (int x = radius; x < width - radius; ++x)
        {
            const double sum = image.getSum(image.sum, x - radius, y - radius, side, side);
            const double sumOfSquares = image.getSum(image.sumOfSquares, x - radius, y - radius, side, side);
            const double ink = 255.0 * windowArea - sum;
            if (ink >= minimalInk && sumOfSquares - sum * sum / windowArea >= minimalVariance)
            {
                activePixels.push_back(x);
            }
        }

        if (activePixels.empty())
        {
            return;
        }

        std::vector<float> bestScores(rowLength, -1.0f);
        std::vector<int> bestTemplateIndices(rowLength, 0);
        std::vector<float> rowScores;
        std::vector<float> sums;

        // A sparse row (blank paper, a few lines) is correlated pixel by pixel,
        // a dense row (hatching, text) at once, both give the same correlations
        auto correlateTemplate = [&](size_t templateIndex, const std::vector<int>& pixels)
        {
            const RotatedTemplate& tmpl = templates[templateIndex];
            const bool isDense = pixels.size() * DENSE_ROW_FRACTION >= size_t(rowLength);
            if (isDense)
            {
                rowScores.resize(rowLength);
                correlateRow(image, tmpl, y, radius, rowLength, sums, COARSE_CONTRAST_TOLERANCE, rowScores.data());
            }

            for (int x : pixels)
            {
                const int index = x - radius;
                const float score = isDense ? rowScores[index] : float(correlate(image, tmpl, x, y, COARSE_CONTRAST_TOLERANCE));
                if (score > bestScores[index])
                {
                    bestScores[index] = score;
                    bestTemplateIndices[index] = int(templateIndex);
                }
            }
        };

        // The correlation changes slowly with the angle (the image is blurred),
        // so every third angle is tried first and the remaining angles only
        // when the symbol is likely there
        for (size_t i = 0; i < templates.size(); i += ANGLE_PREVIEW_STEP)
        {
            correlateTemplate(i, activePixels);
        }

        std::vector<int> likelyPixels;
        for (int x : activePixels)
        {
            if (bestScores[x - radius] >= previewThreshold)
            {
                likelyPixels.push_back(x);
            }
        }

        if (!likelyPixels.empty())
        {
            for (size_t i = 0; i < templates.size(); ++i)
            {
                if (i % ANGLE_PREVIEW_STEP != 0)
                {
                    correlateTemplate(i, likelyPixels);
                }
            }
        }

        for (int x : activePixels)
        {
            scores[size_t(y) * width + x] = bestScores[x - radius];
            bestTemplates[size_t(y) * width + x] = bestTemplateIndices[x - radius];
        }
    });

    if (pdf::PDFOperationControl::isOperationCancelled(control))
    {
        return candidates;
    }

    for (int y = radius; y < height - radius; ++y)
    {
        for (int x = radius; x < width - radius; ++x)
        {
            const float score = scores[size_t(y) * width + x];
            if (score < threshold)
            {
                continue;
            }

            bool isMaximum = true;
            for (int j = -1; j <= 1 && isMaximum; ++j)
            {
                for (int i = -1; i <= 1; ++i)
                {
                    const float neighbourScore = scores[size_t(y + j) * width + (x + i)];

                    // Plateaus are resolved by the order of the pixels
                    if ((i != 0 || j != 0) && (neighbourScore > score || (neighbourScore == score && (j < 0 || (j == 0 && i < 0)))))
                    {
                        isMaximum = false;
                        break;
                    }
                }
            }

            if (isMaximum)
            {
                const RotatedTemplate& tmpl = templates[bestTemplates[size_t(y) * width + x]];
                candidates.push_back({ QPointF(x + 0.5, y + 0.5), score, tmpl.angle, tmpl.scale, tmpl.mirrored });
            }
        }
    }

    return candidates;
}

std::vector<FixtureSymbolFinderHelper::Candidate> FixtureSymbolFinderHelper::suppressNonMaxima(std::vector<Candidate> candidates, double distance)
{
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& l, const Candidate& r) { return l.score > r.score; });

    // A simple symbol (a dot, a small circle) on a dense sheet can give tens of thousands
    // of candidates. The kept candidates are found through a grid of cells of the size of the
    // distance (only the neighbouring cells can hold a candidate closer than the distance),
    // and only the best candidates are confirmed - far more, than can be added as markers.
    constexpr size_t MAXIMAL_CANDIDATES = 4000;

    std::vector<Candidate> result;
    const double distanceSquared = distance * distance;
    std::map<std::pair<qint64, qint64>, std::vector<size_t>> grid;
    auto getCell = [distance](const QPointF& point) { return std::make_pair(qint64(std::floor(point.x() / distance)), qint64(std::floor(point.y() / distance))); };

    for (const Candidate& candidate : candidates)
    {
        const auto [cellX, cellY] = getCell(candidate.center);
        bool isSuppressed = false;
        for (qint64 y = cellY - 1; y <= cellY + 1 && !isSuppressed; ++y)
        {
            for (qint64 x = cellX - 1; x <= cellX + 1 && !isSuppressed; ++x)
            {
                auto it = grid.find(std::make_pair(x, y));
                if (it == grid.end())
                {
                    continue;
                }

                isSuppressed = std::any_of(it->second.cbegin(), it->second.cend(), [&](size_t keptIndex)
                {
                    const QPointF difference = result[keptIndex].center - candidate.center;
                    return QPointF::dotProduct(difference, difference) < distanceSquared;
                });
            }
        }

        if (!isSuppressed)
        {
            grid[std::make_pair(cellX, cellY)].push_back(result.size());
            result.push_back(candidate);

            if (result.size() >= MAXIMAL_CANDIDATES)
            {
                break;
            }
        }
    }

    return result;
}

std::vector<FixtureSymbolFinderHelper::Candidate> FixtureSymbolFinderHelper::suppressOverlapping(std::vector<Candidate> candidates, const QSizeF& sampleSize, double minimalDistance)
{
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& l, const Candidate& r) { return l.score > r.score; });

    std::vector<Candidate> result;
    const double minimalDistanceSquared = minimalDistance * minimalDistance;
    for (const Candidate& candidate : candidates)
    {
        const bool isSuppressed = std::any_of(result.cbegin(), result.cend(), [&](const Candidate& kept)
        {
            const QPointF difference = candidate.center - kept.center;
            if (QPointF::dotProduct(difference, difference) < minimalDistanceSquared)
            {
                return true;
            }

            // Offset in the coordinates of the sample (the inverse of the rotation
            // of the template, the mirroring does not change the absolute values)
            const double radians = qDegreesToRadians(kept.angle);
            const double cosAngle = std::cos(radians);
            const double sinAngle = std::sin(radians);
            const double scale = kept.scale > 0.0 ? kept.scale : 1.0;
            const double x = (cosAngle * difference.x() + sinAngle * difference.y()) / scale;
            const double y = (-sinAngle * difference.x() + cosAngle * difference.y()) / scale;
            return std::abs(x) < 0.5 * sampleSize.width() && std::abs(y) < 0.5 * sampleSize.height();
        });

        if (!isSuppressed)
        {
            result.push_back(candidate);
        }
    }

    return result;
}

QImage FixtureSymbolFinderHelper::blur(const QImage& image)
{
    QImage result(image.size(), QImage::Format_Grayscale8);
    const int width = image.width();
    const int height = image.height();

    std::vector<int> rows(height);
    std::iota(rows.begin(), rows.end(), 0);
    pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, rows.cbegin(), rows.cend(), [&](int y)
    {
        const uchar* lines[3] = { image.constScanLine(qMax(y - 1, 0)), image.constScanLine(y), image.constScanLine(qMin(y + 1, height - 1)) };
        uchar* target = result.scanLine(y);
        for (int x = 0; x < width; ++x)
        {
            const int x0 = qMax(x - 1, 0);
            const int x1 = qMin(x + 1, width - 1);
            int sum = 0;
            for (const uchar* line : lines)
            {
                sum += line[x0] + line[x] + line[x1];
            }
            target[x] = uchar((sum + 4) / 9);
        }
    });

    return result;
}

QImage FixtureSymbolFinderHelper::getEdges(const QImage& image)
{
    QImage edges(image.size(), QImage::Format_Grayscale8);
    const int width = image.width();
    const int height = image.height();
    for (int y = 0; y < height; ++y)
    {
        const uchar* top = image.constScanLine(qMax(y - 1, 0));
        const uchar* line = image.constScanLine(y);
        const uchar* bottom = image.constScanLine(qMin(y + 1, height - 1));
        uchar* target = edges.scanLine(y);
        for (int x = 0; x < width; ++x)
        {
            const int dx = int(line[qMin(x + 1, width - 1)]) - int(line[qMax(x - 1, 0)]);
            const int dy = int(bottom[x]) - int(top[x]);
            target[x] = uchar(255 - qMin(255, qRound(0.5 * std::sqrt(double(dx * dx + dy * dy)))));
        }
    }
    return blur(edges);
}

QImage FixtureSymbolFinderHelper::addMargin(const QImage& sample, int margin)
{
    QImage result(sample.width() + 2 * margin, sample.height() + 2 * margin, QImage::Format_Grayscale8);
    result.fill(Qt::white);
    for (int y = 0; y < sample.height(); ++y)
    {
        const uchar* source = sample.constScanLine(y);
        std::copy(source, source + sample.width(), result.scanLine(y + margin) + margin);
    }
    return result;
}

QImage FixtureSymbolFinderHelper::copyArea(const QImage& image, const QRect& area)
{
    QImage result(area.size(), QImage::Format_Grayscale8);
    result.fill(Qt::white);
    const QRect clippedArea = area.intersected(image.rect());
    for (int y = clippedArea.top(); y <= clippedArea.bottom(); ++y)
    {
        const uchar* source = image.constScanLine(y) + clippedArea.left();
        std::copy(source, source + clippedArea.width(), result.scanLine(y - area.top()) + (clippedArea.left() - area.left()));
    }
    return result;
}

FixtureSymbolFinderHelper::SampleImage FixtureSymbolFinderHelper::createSampleImage(const QImage& sample, int radius)
{
    SampleImage result;
    const int margin = radius + 2;
    result.image = createImage(addMargin(sample, margin), false);
    result.x = margin + (sample.width() - 1) / 2;
    result.y = margin + (sample.height() - 1) / 2;
    return result;
}

double FixtureSymbolFinderHelper::correlateWithSample(const SampleImage& sampleImage, const RotatedTemplate& tmpl)
{
    double score = 0.0;
    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            score = std::max(score, correlate(sampleImage.image, tmpl, sampleImage.x + dx, sampleImage.y + dy, std::numeric_limits<double>::max()));
        }
    }
    return score;
}

size_t FixtureSymbolFinderHelper::getDistinctTemplateCount(const QImage& sample, const std::vector<RotatedTemplate>& templates)
{
    if (templates.size() < 2)
    {
        return templates.size();
    }

    int radius = 0;
    for (const RotatedTemplate& tmpl : templates)
    {
        radius = std::max(radius, tmpl.radius);
    }

    const SampleImage sampleImage = createSampleImage(sample, radius);
    std::vector<bool> isSame(templates.size(), true);
    for (size_t i = 1; i < templates.size(); ++i)
    {
        isSame[i] = correlateWithSample(sampleImage, templates[i]) >= SYMMETRY_THRESHOLD;
    }

    // The sample is symmetric by an angle, if the angle divides the full circle
    // and the sample looks the same rotated by all multiples of the angle
    for (size_t i = 1; i < templates.size(); ++i)
    {
        if (templates.size() % i != 0)
        {
            continue;
        }

        bool isSymmetric = true;
        for (size_t j = i; j < templates.size() && isSymmetric; j += i)
        {
            isSymmetric = isSame[j];
        }

        if (isSymmetric)
        {
            return i;
        }
    }

    return templates.size();
}

std::vector<double> FixtureSymbolFinderHelper::getAmbiguousAngles(const QImage& sample, const std::vector<RotatedTemplate>& templates, double minimalAngle)
{
    std::vector<double> result;
    if (templates.empty())
    {
        return result;
    }

    int radius = 0;
    for (const RotatedTemplate& tmpl : templates)
    {
        radius = std::max(radius, tmpl.radius);
    }

    const SampleImage sampleImage = createSampleImage(sample, radius);
    std::vector<double> correlations(templates.size(), 0.0);
    for (size_t i = 0; i < templates.size(); ++i)
    {
        correlations[i] = correlateWithSample(sampleImage, templates[i]);
    }

    const size_t count = templates.size();
    for (size_t i = 0; i < count; ++i)
    {
        const double angle = templates[i].angle;
        const double distanceFromZero = std::min(angle, 360.0 - angle);
        const double previous = correlations[(i + count - 1) % count];
        const double next = correlations[(i + 1) % count];
        if (distanceFromZero >= minimalAngle && correlations[i] >= AMBIGUITY_THRESHOLD && correlations[i] >= previous && correlations[i] >= next)
        {
            result.push_back(angle);
        }
    }

    return result;
}

bool FixtureSymbolFinderHelper::isMirrorDistinct(const QImage& sample, const std::vector<RotatedTemplate>& mirroredTemplates)
{
    int radius = 0;
    for (const RotatedTemplate& tmpl : mirroredTemplates)
    {
        radius = std::max(radius, tmpl.radius);
    }

    const SampleImage sampleImage = createSampleImage(sample, radius);
    return std::none_of(mirroredTemplates.cbegin(), mirroredTemplates.cend(), [&sampleImage](const RotatedTemplate& tmpl) { return correlateWithSample(sampleImage, tmpl) >= SYMMETRY_THRESHOLD; });
}

double FixtureSymbolFinderHelper::getInk(const QImage& image, const QRect& rect)
{
    const QRect clippedRect = rect.intersected(image.rect());
    double ink = 0.0;
    for (int y = clippedRect.top(); y <= clippedRect.bottom(); ++y)
    {
        const uchar* line = image.constScanLine(y);
        for (int x = clippedRect.left(); x <= clippedRect.right(); ++x)
        {
            ink += 255 - line[x];
        }
    }
    return ink;
}

FixtureSymbolFinderHelper::InkColor FixtureSymbolFinderHelper::getInkColor(const QImage& colorImage, const QRect& sampleRect)
{
    InkColor result;

    const QRect rect = sampleRect.normalized().intersected(colorImage.rect());
    if (rect.isEmpty())
    {
        return result;
    }

    // Color of the ink is the color of the darkest tenth of the sample
    std::vector<int> luminances;
    luminances.reserve(size_t(rect.width()) * rect.height());
    for (int y = rect.top(); y <= rect.bottom(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(colorImage.constScanLine(y));
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            luminances.push_back(qGray(line[x]));
        }
    }

    auto darkest = luminances.begin() + luminances.size() / 10;
    std::nth_element(luminances.begin(), darkest, luminances.end());
    const int luminanceThreshold = *darkest;

    // A colored symbol (a red square, a blue circle) is usually lighter than
    // the black lines and digits around it, so the darkest pixels are black.
    // When most of the ink of the sample is of a saturated color, the ink is
    // the colored symbol and the black drawing around it is not a part of it.
    int inkCount = 0;
    std::vector<int> saturatedReds;
    std::vector<int> saturatedGreens;
    std::vector<int> saturatedBlues;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(colorImage.constScanLine(y));
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            const QRgb pixel = line[x];
            const int maximum = std::max({ qRed(pixel), qGreen(pixel), qBlue(pixel) });
            const int minimum = std::min({ qRed(pixel), qGreen(pixel), qBlue(pixel) });
            if (255 - minimum < MINIMAL_INK_DISTANCE)
            {
                continue;
            }

            ++inkCount;
            if (maximum - minimum >= MINIMAL_SATURATION)
            {
                saturatedReds.push_back(qRed(pixel));
                saturatedGreens.push_back(qGreen(pixel));
                saturatedBlues.push_back(qBlue(pixel));
            }
        }
    }

    // Median of each channel, so a few pixels of another dark color in the sample
    // (a colored line crossing the symbol) do not change the color of the ink
    std::vector<int> reds;
    std::vector<int> greens;
    std::vector<int> blues;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(colorImage.constScanLine(y));
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            if (qGray(line[x]) <= luminanceThreshold)
            {
                reds.push_back(qRed(line[x]));
                greens.push_back(qGreen(line[x]));
                blues.push_back(qBlue(line[x]));
            }
        }
    }

    auto getMedian = [](std::vector<int>& values)
    {
        auto middle = values.begin() + values.size() / 2;
        std::nth_element(values.begin(), middle, values.end());
        return *middle;
    };

    if (inkCount > 0 && 2 * saturatedReds.size() > size_t(inkCount))
    {
        result.red = getMedian(saturatedReds);
        result.green = getMedian(saturatedGreens);
        result.blue = getMedian(saturatedBlues);
    }
    else
    {
        result.red = getMedian(reds);
        result.green = getMedian(greens);
        result.blue = getMedian(blues);
    }
    const int range = std::max({ 255 - result.red, 255 - result.green, 255 - result.blue });

    // Without ink in the sample, the image is only converted to grayscale
    result.isValid = range >= 32;
    result.whiteDistance = qMax(1, range * 7 / 10);
    return result;
}

QImage FixtureSymbolFinderHelper::applyInkColor(const QImage& image, const InkColor& inkColor)
{
    if (!inkColor.isValid)
    {
        return image.convertToFormat(QImage::Format_Grayscale8);
    }

    // Distance from the color of the ink (the largest difference of the channels),
    // white paper and the ink of other colors have the largest distance. Colors
    // far from the ink (also light colored backgrounds) are white.
    const QImage colorImage = image.convertToFormat(QImage::Format_RGB32);
    QImage result(colorImage.size(), QImage::Format_Grayscale8);
    std::vector<int> rows(colorImage.height());
    std::iota(rows.begin(), rows.end(), 0);
    pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, rows.cbegin(), rows.cend(), [&](int y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(colorImage.constScanLine(y));
        uchar* target = result.scanLine(y);
        for (int x = 0; x < colorImage.width(); ++x)
        {
            const QRgb pixel = line[x];
            const int distance = std::max({ std::abs(qRed(pixel) - inkColor.red), std::abs(qGreen(pixel) - inkColor.green), std::abs(qBlue(pixel) - inkColor.blue) });
            target[x] = uchar(std::min(255, distance * 255 / inkColor.whiteDistance));
        }
    });

    return result;
}

double FixtureSymbolFinderHelper::getCoarseScale(int sampleSize, int coarseSampleSize)
{
    return std::min(1.0, double(std::max(coarseSampleSize, 6)) / std::max(sampleSize, 1));
}

double FixtureSymbolFinderHelper::getCoarseWork(const Image& image, const CoarseSample& sample)
{
    if (!sample.isValid())
    {
        return 0.0;
    }

    int radius = 0;
    size_t minimalCount = std::numeric_limits<size_t>::max();
    size_t previewCount = 0;
    for (size_t i = 0; i < sample.templates.size(); ++i)
    {
        const RotatedTemplate& tmpl = sample.templates[i];
        radius = std::max(radius, tmpl.radius);
        minimalCount = std::min(minimalCount, tmpl.values.size());
        if (i % ANGLE_PREVIEW_STEP == 0)
        {
            previewCount += tmpl.values.size();
        }
    }

    const int width = image.width;
    const int height = image.height;
    if (width <= 2 * radius || height <= 2 * radius)
    {
        return 0.0;
    }

    // Windows are tested on every fourth row, the same way as in findCandidates
    const int side = 2 * radius + 1;
    const double windowArea = double(side) * side;
    const double minimalVariance = MIN_DEVIATION * MIN_DEVIATION * double(minimalCount);
    constexpr int rowStep = 4;
    size_t activePixels = 0;
    for (int y = radius; y < height - radius; y += rowStep)
    {
        for (int x = radius; x < width - radius; ++x)
        {
            const double sum = image.getSum(image.sum, x - radius, y - radius, side, side);
            const double sumOfSquares = image.getSum(image.sumOfSquares, x - radius, y - radius, side, side);
            const double ink = 255.0 * windowArea - sum;
            if (ink >= sample.minimalInk && sumOfSquares - sum * sum / windowArea >= minimalVariance)
            {
                ++activePixels;
            }
        }
    }

    return double(activePixels) * rowStep * double(previewCount);
}

QImage FixtureSymbolFinderHelper::createCoarseImage(const QImage& grayImage, double scale)
{
    // Coarse search on the reduced and blurred image, the blur makes the
    // correlation tolerant to the step of the angle and to the size
    return blur(scale < 1.0 ? grayImage.scaled(qMax(1, qRound(grayImage.width() * scale)), qMax(1, qRound(grayImage.height() * scale)), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                            : grayImage);
}

FixtureSymbolFinderHelper::CoarseSample FixtureSymbolFinderHelper::createCoarseSample(const QImage& coarseImage, const QRect& inkRect, double scale, const FixtureSymbolFinder::Settings& settings)
{
    CoarseSample result;
    result.scale = scale;

    const QRect coarseInkRect = QRect(qFloor(inkRect.left() * scale), qFloor(inkRect.top() * scale),
                                      qMax(3, qCeil(inkRect.width() * scale)), qMax(3, qCeil(inkRect.height() * scale))).intersected(coarseImage.rect());
    const QImage coarseSample = addMargin(coarseImage.copy(coarseInkRect), 1);

    const double angleStep = settings.rotations ? qBound(2.0, getAngleStep(coarseSample.size(), 1.5), 30.0) : 360.0;
    result.angleStep = angleStep;

    const std::vector<double> angles = getAngles(angleStep);
    std::vector<RotatedTemplate> templates = createTemplates(coarseSample, angles, { 1.0 }, settings.mirrors ? std::vector<bool>{ false, true } : std::vector<bool>{ false });
    if (std::any_of(templates.cbegin(), templates.cend(), [](const RotatedTemplate& tmpl) { return !tmpl.isValid(); }))
    {
        return result;
    }

    std::vector<RotatedTemplate> mirroredTemplates;
    if (settings.mirrors)
    {
        mirroredTemplates.assign(std::make_move_iterator(templates.begin() + angles.size()), std::make_move_iterator(templates.end()));
        templates.resize(angles.size());
    }

    // Symmetric samples are searched only by the distinct angles
    const size_t distinctCount = getDistinctTemplateCount(coarseSample, templates);
    if (distinctCount == angles.size())
    {
        result.ambiguousAngles = getAmbiguousAngles(coarseSample, templates, 1.5 * angleStep);
    }
    templates.resize(distinctCount);
    result.symmetryAngle = 360.0 * distinctCount / angles.size();
    if (settings.mirrors && isMirrorDistinct(coarseSample, mirroredTemplates))
    {
        result.isMirrorSearched = true;
        result.ambiguousMirrorAngles = getAmbiguousAngles(coarseSample, mirroredTemplates, -1.0);
        mirroredTemplates.resize(distinctCount);
        templates.insert(templates.end(), std::make_move_iterator(mirroredTemplates.begin()), std::make_move_iterator(mirroredTemplates.end()));
    }

    // Reduced image is blurred, so the threshold of the coarse search is lower,
    // the candidates are confirmed in the image of the higher resolution. Parts
    // of the symbol can be covered by other lines, so the ink is only roughly bounded.
    result.threshold = std::max(0.3, std::min(settings.threshold, COARSE_THRESHOLD_LIMIT) - 0.25);
    result.minimalInk = 0.5 * getInk(coarseImage, coarseInkRect);
    result.suppressDistance = std::max(0.5 * std::min(coarseInkRect.width(), coarseInkRect.height()), 1.0);
    result.templates = std::move(templates);
    return result;
}

FixtureSymbolFinderHelper::CoarseResult FixtureSymbolFinderHelper::searchCoarse(const Image& coarseImage, const CoarseSample& sample, const pdf::PDFOperationControl* control)
{
    CoarseResult result;
    result.scale = sample.scale;
    result.angleStep = sample.angleStep;
    result.symmetryAngle = sample.symmetryAngle;
    result.isMirrorSearched = sample.isMirrorSearched;
    result.ambiguousAngles = sample.ambiguousAngles;
    result.ambiguousMirrorAngles = sample.ambiguousMirrorAngles;

    if (!sample.isValid())
    {
        return result;
    }

    std::vector<Candidate> candidates = findCandidates(coarseImage, sample.templates, sample.minimalInk, sample.threshold, control);
    candidates = suppressNonMaxima(std::move(candidates), sample.suppressDistance);

    for (Candidate& candidate : candidates)
    {
        candidate.center /= sample.scale;
    }

    result.candidates = std::move(candidates);
    return result;
}

std::vector<FixtureSymbolFinderHelper::Candidate> FixtureSymbolFinderHelper::confirm(const QImage& sample,
                                                                                      double fineScale,
                                                                                      const CoarseResult& coarse,
                                                                                      const AreaRenderer& renderer,
                                                                                      const FixtureSymbolFinder::Settings& settings,
                                                                                      const pdf::PDFOperationControl* control)
{
    const std::vector<Candidate>& candidates = coarse.candidates;
    const double coarseAngleStep = coarse.angleStep;
    const double positionTolerance = 1.0 / coarse.scale;

    std::vector<Candidate> confirmed;
    if (candidates.empty() || sample.isNull())
    {
        return confirmed;
    }

    const int sampleSize = std::max(sample.width(), sample.height());
    const int margin = qMax(2, qRound(0.15 * sampleSize));
    const QImage sampleWithMargin = addMargin(sample, margin);
    const QImage edgeSample = getEdges(sampleWithMargin);

    // Templates for all angles, sizes and mirrors
    const double angleStep = settings.rotations ? qBound(0.5, getAngleStep(sampleWithMargin.size(), 1.25), coarseAngleStep) : 360.0;
    const std::vector<double> angles = getAngles(angleStep);
    const std::vector<double> scales = getScales(sample.size(), qBound(0.0, settings.scaleTolerance, 0.5), 1.5);
    std::vector<RotatedTemplate> templates = createTemplates(sampleWithMargin, angles, scales, { false });
    if (std::any_of(templates.cbegin(), templates.cend(), [](const RotatedTemplate& tmpl) { return !tmpl.isValid(); }))
    {
        return confirmed;
    }

    // Mirror image of a symmetric sample is the sample rotated, it is not searched
    // (unless the reduced sample was not symmetric, because its pixels are large: then
    // the angles of the mirrored candidates are the angles of the mirror image)
    size_t mirrorCount = 1;
    if (settings.mirrors && (coarse.isMirrorSearched || isMirrorDistinct(sampleWithMargin, createTemplates(sampleWithMargin, angles, { 1.0 }, { true }))))
    {
        std::vector<RotatedTemplate> mirroredTemplates = createTemplates(sampleWithMargin, angles, scales, { true });
        templates.insert(templates.end(), std::make_move_iterator(mirroredTemplates.begin()), std::make_move_iterator(mirroredTemplates.end()));
        mirrorCount = 2;
    }

    // The reduced sample can be more symmetric than the sample (a small rectangle
    // looks like a square), then a candidate can be rotated by the multiples of
    // the angle of the symmetry of the reduced sample, up to the angle of the
    // symmetry of the sample. A mirror image can be found as the sample.
    const double fineAngleStep = 360.0 / angles.size();
    const double fineSymmetryAngle = fineAngleStep * getDistinctTemplateCount(sampleWithMargin, std::vector<RotatedTemplate>(templates.begin(), templates.begin() + angles.size()));
    std::vector<int> angleOffsets;
    for (double offset = 0.0; offset < fineSymmetryAngle - 0.5 * coarse.symmetryAngle; offset += coarse.symmetryAngle)
    {
        angleOffsets.push_back(qRound(offset / fineAngleStep));
    }
    if (angleOffsets.empty())
    {
        angleOffsets.push_back(0);
    }
    std::vector<int> ambiguousOffsets;
    if (settings.rotations)
    {
        for (double angle : coarse.ambiguousAngles)
        {
            ambiguousOffsets.push_back(qRound(angle / fineAngleStep));
        }
    }
    std::vector<int> ambiguousMirrorOffsets;
    for (double angle : coarse.ambiguousMirrorAngles)
    {
        if (settings.rotations || qFuzzyIsNull(angle))
        {
            ambiguousMirrorOffsets.push_back(qRound(angle / fineAngleStep));
        }
    }
    auto getTemplate = [&](size_t mirror, size_t scale, int angle) -> const RotatedTemplate&
    {
        const int angleCount = int(angles.size());
        const size_t angleIndex = size_t(((angle % angleCount) + angleCount) % angleCount);
        return templates[(mirror * scales.size() + scale) * angles.size() + angleIndex];
    };

    int maximalRadius = 0;
    for (const RotatedTemplate& tmpl : templates)
    {
        maximalRadius = std::max(maximalRadius, tmpl.radius);
    }

    const int angleRange = settings.rotations ? qCeil(coarseAngleStep / (360.0 / angles.size())) : 0;
    const int searchRadius = qCeil(positionTolerance * fineScale) + 1;
    const int gridStep = qMax(1, searchRadius / 2);
    const int angleStride = qMax(1, angleRange / 2);
    const double roughThreshold = std::max(0.3, std::min(settings.threshold, COARSE_THRESHOLD_LIMIT) - 0.25);

    // Candidates are grouped by cells, the area around the candidates of a cell
    // is drawn at once (areas are drawn one after another, the page is not drawn
    // by more threads at once)
    std::map<std::pair<int, int>, std::vector<size_t>> cells;
    const int cellSize = candidates.size() >= MANY_CANDIDATES ? LARGE_CONFIRMATION_CELL_SIZE : CONFIRMATION_CELL_SIZE;
    std::vector<QPoint> fineCenters(candidates.size());
    for (size_t i = 0; i < candidates.size(); ++i)
    {
        fineCenters[i] = QPoint(qFloor(candidates[i].center.x() * fineScale), qFloor(candidates[i].center.y() * fineScale));
        cells[std::make_pair(qFloor(double(fineCenters[i].y()) / cellSize), qFloor(double(fineCenters[i].x()) / cellSize))].push_back(i);
    }

    std::vector<Candidate> refined(candidates.size());
    for (const auto& cell : cells)
    {
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            return confirmed;
        }

        const std::vector<size_t>& indices = cell.second;
        QRect area;
        for (size_t index : indices)
        {
            area = area.united(QRect(fineCenters[index], QSize(1, 1)));
        }

        const int areaMargin = maximalRadius + searchRadius + gridStep + 2;
        area.adjust(-areaMargin, -areaMargin, areaMargin, areaMargin);
        const QImage areaImage = renderer(area);
        if (areaImage.size() != area.size())
        {
            continue;
        }

        const QImage blurredAreaImage = blur(areaImage);
        const Image image = createImage(blurredAreaImage, false);
        const Image edgeImage = createImage(getEdges(blurredAreaImage), false);
        pdf::PDFExecutionPolicy::execute(pdf::PDFExecutionPolicy::Scope::Unknown, indices.cbegin(), indices.cend(), [&](size_t index)
        {
            const Candidate& candidate = candidates[index];
            const int centerX = fineCenters[index].x() - area.left();
            const int centerY = fineCenters[index].y() - area.top();
            const int angleIndex = qRound(candidate.angle / fineAngleStep);
            const size_t candidateMirror = candidate.mirrored && mirrorCount > 1 ? 1 : 0;
            const bool tryBothMirrors = mirrorCount > 1 && !coarse.isMirrorSearched;

            Candidate best;
            best.score = -1.0;
            int bestX = centerX;
            int bestY = centerY;
            int bestAngle = angleIndex;
            size_t bestMirror = candidateMirror;
            size_t bestScale = 0;

            auto tryPosition = [&](size_t mirror, size_t scale, int angle, int x, int y)
            {
                const RotatedTemplate& tmpl = getTemplate(mirror, scale, angle);
                const double score = correlate(image, tmpl, x, y, FINE_CONTRAST_TOLERANCE);
                if (score > best.score)
                {
                    best.score = score;
                    best.angle = tmpl.angle;
                    best.scale = tmpl.scale;
                    best.mirrored = tmpl.mirrored;
                    bestX = x;
                    bestY = y;
                    bestAngle = angle;
                    bestMirror = mirror;
                    bestScale = scale;
                }
            };

            // Orientations (mirror and angle), which the candidate can have: the angle
            // of the coarse search, its multiples of the symmetry of the reduced sample,
            // and the orientations mistakable for it in the reduced image
            std::vector<std::pair<size_t, int>> orientations;
            for (size_t mirror = 0; mirror < mirrorCount; ++mirror)
            {
                if (mirror != candidateMirror && !tryBothMirrors)
                {
                    continue;
                }

                for (int angleOffset : angleOffsets)
                {
                    orientations.emplace_back(mirror, angleIndex + angleOffset);
                }

                for (int angleOffset : ambiguousOffsets)
                {
                    orientations.emplace_back(mirror, angleIndex + angleOffset);
                }
            }
            if (mirrorCount > 1)
            {
                // Sample S looks like its mirror image R(c) M S, so the candidate R(a) S
                // looks like R(a + c) M S and the candidate R(a) M S like R(a - c) S
                for (int angleOffset : ambiguousMirrorOffsets)
                {
                    orientations.emplace_back(1 - candidateMirror, candidateMirror == 0 ? angleIndex + angleOffset : angleIndex - angleOffset);
                }
            }

            // Positions on a grid and every other angle around each orientation, in the
            // original size. Orientations, which are not similar even roughly, are
            // rejected, the others are refined in the position and the angle (a wrong
            // orientation can be better on the grid). Then all sizes and mirrors are
            // tried near the best position and angle.
            struct GridResult
            {
                double score = -1.0;
                int x = 0;
                int y = 0;
                int angle = 0;
                size_t mirror = 0;
            };

            std::vector<GridResult> gridResults;
            for (const auto& orientation : orientations)
            {
                best.score = -1.0;
                for (int angle = orientation.second - angleRange; angle <= orientation.second + angleRange; angle += angleStride)
                {
                    for (int y = centerY - searchRadius; y <= centerY + searchRadius; y += gridStep)
                    {
                        for (int x = centerX - searchRadius; x <= centerX + searchRadius; x += gridStep)
                        {
                            tryPosition(orientation.first, 0, angle, x, y);
                        }
                    }
                }

                if (best.score >= roughThreshold)
                {
                    gridResults.push_back({ best.score, bestX, bestY, bestAngle, bestMirror });
                }
            }

            if (gridResults.empty())
            {
                return;
            }

            best.score = -1.0;
            for (const GridResult& gridResult : gridResults)
            {
                for (int angle = gridResult.angle - angleStride + 1; angle < gridResult.angle + angleStride; ++angle)
                {
                    for (int y = gridResult.y - gridStep + 1; y < gridResult.y + gridStep; ++y)
                    {
                        for (int x = gridResult.x - gridStep + 1; x < gridResult.x + gridStep; ++x)
                        {
                            tryPosition(gridResult.mirror, 0, angle, x, y);
                        }
                    }
                }
            }

            const int refinedX = bestX;
            const int refinedY = bestY;
            const int refinedAngle = bestAngle;
            const size_t refinedMirror = bestMirror;
            for (size_t mirror = 0; mirror < mirrorCount; ++mirror)
            {
                // A mirror image of a symbol, which is mirror symmetric by an axis,
                // is the symbol rotated, so the other mirror is tried by more angles
                const int mirrorAngleRange = mirror == refinedMirror ? 1 : angleRange;
                for (size_t scale = 0; scale < scales.size(); ++scale)
                {
                    for (int angle = refinedAngle - mirrorAngleRange; angle <= refinedAngle + mirrorAngleRange; ++angle)
                    {
                        for (int y = refinedY - 1; y <= refinedY + 1; ++y)
                        {
                            for (int x = refinedX - 1; x <= refinedX + 1; ++x)
                            {
                                tryPosition(mirror, scale, angle, x, y);
                            }
                        }
                    }
                }
            }

            // Edges of the symbol at the best position, angle, size and mirroring
            best.edgeScore = -1.0;
            for (int angle = bestAngle - 1; angle <= bestAngle + 1; ++angle)
            {
                const RotatedTemplate& tmpl = getTemplate(best.mirrored ? 1 : 0, 0, angle);
                const RotatedTemplate edgeTemplate = createTemplate(edgeSample, tmpl.angle, best.scale, best.mirrored);
                for (int y = bestY - 1; y <= bestY + 1; ++y)
                {
                    for (int x = bestX - 1; x <= bestX + 1; ++x)
                    {
                        best.edgeScore = std::max(best.edgeScore, correlate(edgeImage, edgeTemplate, x, y, FINE_CONTRAST_TOLERANCE));
                    }
                }
            }

            // A symbol partially covered by other drawing (a line or a text running
            // into the symbol, which was not removed) is compared without the covered
            // pixels, if most of the symbol is visible
            if (best.score >= roughThreshold && (best.score < settings.threshold || best.edgeScore < settings.threshold - EDGE_THRESHOLD_TOLERANCE))
            {
                const RotatedTemplate& tmpl = getTemplate(best.mirrored ? 1 : 0, bestScale, bestAngle);
                const RotatedTemplate edgeTemplate = createTemplate(edgeSample, tmpl.angle, tmpl.scale, tmpl.mirrored);
                for (int y = bestY - 1; y <= bestY + 1; ++y)
                {
                    for (int x = bestX - 1; x <= bestX + 1; ++x)
                    {
                        const OcclusionResult occlusion = correlateOccluded(image, edgeImage, tmpl, edgeTemplate, x, y);
                        if (occlusion.occludedFraction <= MAX_OCCLUDED_FRACTION && occlusion.visibleEdgeFraction >= MIN_VISIBLE_EDGE_FRACTION && std::min(occlusion.score, occlusion.edgeScore + EDGE_THRESHOLD_TOLERANCE) > std::min(best.score, best.edgeScore + EDGE_THRESHOLD_TOLERANCE))
                        {
                            best.score = occlusion.score;
                            best.edgeScore = occlusion.edgeScore;
                            best.isOccluded = true;
                            bestX = x;
                            bestY = y;
                        }
                    }
                }
            }

            best.center = QPointF((bestX + area.left() + 0.5) / fineScale, (bestY + area.top() + 0.5) / fineScale);
            refined[index] = best;
        });
    }

    std::vector<Candidate> similarCandidates;
    for (const Candidate& candidate : refined)
    {
        // The ink of a symbol crossed by a thin line matches very well, but the line
        // disturbs its edges, then the edges can be lower by a larger tolerance
        const bool isInkVerySimilar = candidate.score >= settings.threshold + EDGE_THRESHOLD_TOLERANCE;
        const double edgeThreshold = settings.threshold - (isInkVerySimilar ? 2.0 : 1.0) * EDGE_THRESHOLD_TOLERANCE;
        if (candidate.score >= settings.threshold && candidate.edgeScore >= edgeThreshold)
        {
            confirmed.push_back(candidate);
        }
        else if (candidate.score >= settings.threshold - SIMILAR_CANDIDATE_TOLERANCE)
        {
            similarCandidates.push_back(candidate);
        }
    }

    return removeSharedInk(std::move(confirmed), std::move(similarCandidates), sample, fineScale);
}

std::vector<FixtureSymbolFinderHelper::Candidate> FixtureSymbolFinderHelper::removeSharedInk(std::vector<Candidate> candidates, std::vector<Candidate> similarCandidates, const QImage& sample, double fineScale)
{
    // Only the similar candidates near the partially covered symbols are needed
    const double similarDistance = 2.0 * std::hypot(sample.width(), sample.height()) / fineScale;
    similarCandidates.erase(std::remove_if(similarCandidates.begin(), similarCandidates.end(), [&](const Candidate& similarCandidate)
    {
        return std::none_of(candidates.cbegin(), candidates.cend(), [&](const Candidate& candidate) { return (candidate.isOccluded || similarCandidate.isOccluded) && QLineF(candidate.center, similarCandidate.center).length() <= similarDistance; });
    }), similarCandidates.end());

    const size_t confirmedCount = candidates.size();
    candidates.insert(candidates.end(), similarCandidates.cbegin(), similarCandidates.cend());
    if (candidates.size() < 2 || sample.isNull())
    {
        return candidates;
    }

    // Pixels of the ink of each symbol in the image of the confirmation
    std::vector<std::vector<QPoint>> inkPixels(candidates.size());
    std::vector<QPoint> centers(candidates.size());
    int maxRadius = 0;
    for (size_t i = 0; i < candidates.size(); ++i)
    {
        const Candidate& candidate = candidates[i];
        const RotatedTemplate tmpl = createTemplate(sample, candidate.angle, candidate.scale, candidate.mirrored);
        centers[i] = QPoint(qFloor(candidate.center.x() * fineScale), qFloor(candidate.center.y() * fineScale));
        maxRadius = std::max(maxRadius, tmpl.radius);
        for (size_t j = 0; j < tmpl.values.size(); ++j)
        {
            if (tmpl.values[j] + tmpl.mean < SHARED_INK_LEVEL)
            {
                inkPixels[i].emplace_back(centers[i].x() + tmpl.offsetsX[j], centers[i].y() + tmpl.offsetsY[j]);
            }
        }
        std::sort(inkPixels[i].begin(), inkPixels[i].end(), [](const QPoint& l, const QPoint& r) { return std::make_pair(l.y(), l.x()) < std::make_pair(r.y(), r.x()); });
    }

    // Two symbols of the drawing do not share their ink. Symbols, whose ink overlaps
    // (two single heads back to back sharing the pole), are parts of a larger symbol
    // (a double head), which is another fixture type.
    const double sameSymbolDistance = 0.5 * std::min(sample.width(), sample.height());
    std::vector<bool> isShared(candidates.size(), false);
    std::vector<size_t> order(candidates.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&centers](size_t l, size_t r) { return centers[l].x() < centers[r].x(); });
    for (size_t a = 0; a < order.size(); ++a)
    {
        const size_t i = order[a];
        for (size_t b = a + 1; b < order.size() && centers[order[b]].x() - centers[i].x() <= 2 * maxRadius; ++b)
        {
            const size_t j = order[b];
            // Matches of the same symbol (they are suppressed later) are not parts of a larger symbol
            const QPoint delta = centers[j] - centers[i];
            if (std::abs(delta.y()) > 2 * maxRadius || std::hypot(delta.x(), delta.y()) < sameSymbolDistance)
            {
                continue;
            }

            std::vector<QPoint> sharedPixels;
            std::set_intersection(inkPixels[i].cbegin(), inkPixels[i].cend(), inkPixels[j].cbegin(), inkPixels[j].cend(), std::back_inserter(sharedPixels),
                                  [](const QPoint& l, const QPoint& r) { return std::make_pair(l.y(), l.x()) < std::make_pair(r.y(), r.x()); });
            const size_t minimalInk = std::min(inkPixels[i].size(), inkPixels[j].size());
            // Most of the ink shared means the same symbol found twice (it is suppressed later)
            const double sharedFraction = minimalInk > 0 ? double(sharedPixels.size()) / minimalInk : 0.0;
            if (!sharedPixels.empty() && sharedFraction >= MIN_SHARED_INK_FRACTION && sharedFraction <= MAX_SHARED_INK_FRACTION)
            {
                isShared[i] = isShared[i] || j < confirmedCount || candidates[i].isOccluded || candidates[j].isOccluded;
                isShared[j] = isShared[j] || i < confirmedCount || candidates[i].isOccluded || candidates[j].isOccluded;
            }
        }
    }

    std::vector<Candidate> result;
    result.reserve(confirmedCount);
    for (size_t i = 0; i < confirmedCount; ++i)
    {
        if (!isShared[i])
        {
            result.push_back(candidates[i]);
        }
    }
    return result;
}

QRect FixtureSymbolFinder::getInkBoundingRect(const QImage& image, const QRect& rect)
{
    constexpr int inkThreshold = 224;

    const QRect clippedRect = rect.intersected(image.rect());
    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    int maxX = std::numeric_limits<int>::min();
    int maxY = std::numeric_limits<int>::min();

    for (int y = clippedRect.top(); y <= clippedRect.bottom(); ++y)
    {
        const uchar* line = image.constScanLine(y);
        for (int x = clippedRect.left(); x <= clippedRect.right(); ++x)
        {
            if (line[x] < inkThreshold)
            {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }

    if (minX > maxX)
    {
        return QRect();
    }

    return QRect(QPoint(minX, minY), QPoint(maxX, maxY));
}

QImage FixtureSymbolFinder::createInkImage(const QImage& image, const QRect& sampleRect)
{
    const QImage colorImage = image.convertToFormat(QImage::Format_RGB32);
    return FixtureSymbolFinderHelper::applyInkColor(colorImage, FixtureSymbolFinderHelper::getInkColor(colorImage, sampleRect));
}

std::vector<FixtureSymbolFinder::Match> FixtureSymbolFinder::find(const QImage& image, QRect sampleRect, const Settings& settings)
{
    std::vector<Match> matches;

    if (image.isNull())
    {
        return matches;
    }

    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);

    // Whitespace around the symbol, which the user included in the sample, would
    // make the sample depend on the neighbourhood of the symbol
    QRect inkRect = getInkBoundingRect(grayImage, sampleRect.normalized());
    if (inkRect.isEmpty() || inkRect.width() < 3 || inkRect.height() < 3)
    {
        return matches;
    }
    inkRect = inkRect.adjusted(-1, -1, 1, 1).intersected(grayImage.rect());

    const double coarseScale = FixtureSymbolFinderHelper::getCoarseScale(std::max(inkRect.width(), inkRect.height()), settings.coarseSampleSize);
    const QImage coarseImage = FixtureSymbolFinderHelper::createCoarseImage(grayImage, coarseScale);
    const FixtureSymbolFinderHelper::CoarseSample coarseSample = FixtureSymbolFinderHelper::createCoarseSample(coarseImage, inkRect, coarseScale, settings);
    const FixtureSymbolFinderHelper::CoarseResult coarse = FixtureSymbolFinderHelper::searchCoarse(FixtureSymbolFinderHelper::createImage(coarseImage, true), coarseSample, nullptr);

    // Candidates are confirmed in the same image, a large sample in a reduced
    // image (the number of the angles and the size of the templates grow with
    // the size of the sample)
    const int sampleSize = std::max(inkRect.width(), inkRect.height());
    const int maximalSampleSize = 2 * qMax(settings.fineSampleSize, 8);
    const double fineScale = sampleSize > maximalSampleSize ? double(maximalSampleSize) / sampleSize : 1.0;
    const QImage fineImage = fineScale < 1.0 ? grayImage.scaled(qMax(1, qRound(grayImage.width() * fineScale)), qMax(1, qRound(grayImage.height() * fineScale)), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                             : grayImage;
    const QRect fineInkRect = fineScale < 1.0 ? QRectF(QPointF(inkRect.topLeft()) * fineScale, QSizeF(inkRect.size()) * fineScale).toAlignedRect().intersected(fineImage.rect()) : inkRect;
    const QImage sample = FixtureSymbolFinderHelper::blur(FixtureSymbolFinderHelper::copyArea(fineImage, fineInkRect.adjusted(-1, -1, 1, 1))).copy(1, 1, fineInkRect.width(), fineInkRect.height());
    auto renderer = [&fineImage](const QRect& area) { return FixtureSymbolFinderHelper::copyArea(fineImage, area); };
    std::vector<FixtureSymbolFinderHelper::Candidate> confirmed = FixtureSymbolFinderHelper::confirm(sample, fineScale, coarse, renderer, settings, nullptr);

    const double suppressDistance = 0.5 * std::min(inkRect.width(), inkRect.height());
    confirmed = FixtureSymbolFinderHelper::suppressOverlapping(std::move(confirmed), inkRect.size(), std::max(suppressDistance, 1.0));

    for (const FixtureSymbolFinderHelper::Candidate& candidate : confirmed)
    {
        matches.push_back({ candidate.center, candidate.score, candidate.angle, candidate.scale, candidate.mirrored, candidate.score });
    }

    return matches;
}

std::vector<FixtureSymbolFinder::Match> FixtureSymbolFinder::findOnPage(const pdf::PDFPrecompiledPage& compiledPage,
                                                                       const pdf::PDFPage* page,
                                                                       const QRectF& sampleRect,
                                                                       pdf::PDFRenderer::Features features,
                                                                       const Settings& settings)
{
    const Sample sample = prepareSample(compiledPage, page, sampleRect, features, settings);
    return findOnPage(sample, compiledPage, page, features, settings, nullptr);
}

QTransform FixtureSymbolFinderSampleData::getPagePointToImagePoint(const pdf::PDFPage* page, QSize* imageSize) const
{
    const QSizeF pageSize = page->getRotatedMediaBox().size();
    const QSize size(qMax(1, qCeil(pageSize.width() * scale)), qMax(1, qCeil(pageSize.height() * scale)));
    if (imageSize)
    {
        *imageSize = size;
    }
    return pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), size));
}

QImage FixtureSymbolFinderSampleData::drawPage(const pdf::PDFPrecompiledPage& pageToDraw,
                                               const pdf::PDFPage* page,
                                               const QTransform& pagePointToImagePoint,
                                               const QRect& area,
                                               double areaScale,
                                               pdf::PDFRenderer::Features features)
{
    QImage image(area.size(), QImage::Format_RGB32);
    image.fill(Qt::white);
    const QTransform matrix = pagePointToImagePoint * QTransform::fromScale(areaScale, areaScale) * QTransform::fromTranslate(-area.left(), -area.top());

    // The page can be drawn by the main thread at the same time (the search runs
    // in a worker thread), the bands draw their own copies of the paths. Bands
    // skip the paths outside of them, which makes the drawing of a small area of
    // a dense sheet fast.
    pageToDraw.drawParallel(&image, page->getCropBox(), matrix, features, 1.0, qMax(1, QThread::idealThreadCount()));
    return image;
}

pdf::PDFPrecompiledPage FixtureSymbolFinderSampleData::createPageToSearch(const pdf::PDFPrecompiledPage& compiledPage) const
{
    pdf::PDFPrecompiledPage result = compiledPage;
    if (removeImages)
    {
        result.removeImages();
    }
    if (removeText)
    {
        result.removeText();
    }
    if (largePathSize > 0.0)
    {
        result.removeLargePaths(largePathSize);
    }
    if (removeOtherColors)
    {
        result.removePathsOfOtherColors(QColor(inkColor.red, inkColor.green, inkColor.blue), inkColorTolerance);
    }
    removeShapes(result, foreignShapes);
    return result;
}

bool FixtureSymbolFinderSampleData::isSameShape(const pdf::PDFPrecompiledPage::VectorShape& left, const pdf::PDFPrecompiledPage::VectorShape& right)
{
    // Coordinates of plotted drawings are rounded, so small shapes differ a little
    return left.isLine == right.isLine && left.isCross == right.isCross && left.style == right.style &&
           std::abs(left.radius - right.radius) <= std::max(0.25, 0.06 * left.radius) &&
           std::abs(left.length - right.length) <= std::max(0.4, 0.06 * left.length);
}

void FixtureSymbolFinderSampleData::removeShapes(pdf::PDFPrecompiledPage& page, const pdf::PDFPrecompiledPage::VectorShapes& marks)
{
    if (marks.empty())
    {
        return;
    }

    double maximalSize = 0.0;
    for (const pdf::PDFPrecompiledPage::VectorShape& mark : marks)
    {
        maximalSize = std::max(maximalSize, 2.5 * mark.radius + 1.0);
    }

    pdf::PDFPrecompiledPage::VectorShapes shapes = page.getVectorShapes(maximalSize);
    shapes.erase(std::remove_if(shapes.begin(), shapes.end(), [&marks](const pdf::PDFPrecompiledPage::VectorShape& shape)
    {
        return std::none_of(marks.cbegin(), marks.cend(), [&shape](const pdf::PDFPrecompiledPage::VectorShape& mark) { return isSameShape(mark, shape); });
    }), shapes.end());
    page.removeVectorShapes(shapes);
}

pdf::PDFPrecompiledPage::VectorShapes FixtureSymbolFinderSampleData::getForeignShapes(const pdf::PDFPrecompiledPage::VectorShapes& shapes, const QRectF& sampleRect)
{
    using VectorShape = pdf::PDFPrecompiledPage::VectorShape;

    const double sampleSize = std::max(sampleRect.width(), sampleRect.height());
    const double tolerance = std::max(0.6, 0.08 * sampleSize);

    // Shapes of the sample, and the shapes, which only reach into its rectangle
    std::vector<const VectorShape*> sampleShapes;
    std::vector<bool> isInside;
    for (const VectorShape& shape : shapes)
    {
        const bool isCenterInside = sampleRect.contains(shape.center);
        const bool isReaching = !isCenterInside && std::any_of(shape.points.cbegin(), shape.points.cend(), [&sampleRect](const QPointF& point) { return sampleRect.contains(point); });
        if ((isCenterInside || isReaching) && shape.radius >= MINIMAL_MARK_SIZE * sampleSize)
        {
            sampleShapes.push_back(&shape);
            isInside.push_back(isCenterInside);
        }
    }

    // A symbol consists of a few shapes, a hatched symbol or a part of a dense drawing is not analyzed
    if (sampleShapes.size() < 2 || sampleShapes.size() > MAXIMAL_SAMPLE_SHAPES)
    {
        return {};
    }

    // Centers of the same shapes on the sheet
    std::vector<FixtureSymbolFinderPointGrid> grids(sampleShapes.size(), FixtureSymbolFinderPointGrid(std::max(sampleSize, 1.0)));
    std::vector<std::vector<QPointF>> occurrences(sampleShapes.size());
    for (const VectorShape& shape : shapes)
    {
        for (size_t i = 0; i < sampleShapes.size(); ++i)
        {
            if (isSameShape(*sampleShapes[i], shape))
            {
                grids[i].add(shape.center);
                if (!sampleRect.contains(shape.center))
                {
                    occurrences[i].push_back(shape.center);
                }
            }
        }
    }

    std::vector<bool> isForeign(sampleShapes.size(), false);
    std::vector<size_t> aloneCounts(sampleShapes.size(), 0);
    for (size_t i = 0; i < sampleShapes.size(); ++i)
    {
        // Lines are everywhere on a drawing, so a line is not recognized as a mark
        if (sampleShapes[i]->isLine)
        {
            continue;
        }

        size_t aloneCount = 0;
        size_t accompaniedCount = 0;
        const size_t step = occurrences[i].size() / MAXIMAL_TESTED_MARKS + 1;
        for (size_t j = 0; j < occurrences[i].size(); j += step)
        {
            const QPointF& center = occurrences[i][j];
            size_t otherCount = 0;
            size_t foundCount = 0;
            for (size_t k = 0; k < sampleShapes.size(); ++k)
            {
                if (k == i || !isInside[k])
                {
                    continue;
                }

                const double distance = QLineF(sampleShapes[i]->center, sampleShapes[k]->center).length();
                bool isFound = false;
                grids[k].forEach(center, distance + tolerance, [&](const QPointF& point) { isFound = isFound || QLineF(center, point).length() >= distance - tolerance; });
                ++otherCount;
                foundCount += isFound ? 1 : 0;
            }

            if (otherCount > 0)
            {
                ++(2 * foundCount >= otherCount ? accompaniedCount : aloneCount);
            }
        }

        aloneCounts[i] = aloneCount * step;
        isForeign[i] = aloneCount >= MINIMAL_ALONE_MARKS && aloneCount >= 10 * accompaniedCount;
    }

    // Some drawing of the symbol must stay. When all shapes are also alone on the sheet
    // (a dot of a pole and a cross of a calculation point), the symbol is the
    // much rarer one of them.
    auto getInsideLength = [&](bool withForeign)
    {
        double length = 0.0;
        for (size_t i = 0; i < sampleShapes.size(); ++i)
        {
            if (isInside[i] && (withForeign || !isForeign[i]))
            {
                length += sampleShapes[i]->length;
            }
        }
        return length;
    };
    if (getInsideLength(false) < MINIMAL_KEPT_LENGTH * getInsideLength(true))
    {
        size_t rarest = sampleShapes.size();
        for (size_t i = 0; i < sampleShapes.size(); ++i)
        {
            if (isInside[i] && isForeign[i] && (rarest == sampleShapes.size() || aloneCounts[i] < aloneCounts[rarest]))
            {
                rarest = i;
            }
        }
        if (rarest == sampleShapes.size())
        {
            return {};
        }

        for (size_t i = 0; i < sampleShapes.size(); ++i)
        {
            if (isForeign[i] && i != rarest && aloneCounts[i] < 3 * aloneCounts[rarest])
            {
                return {};
            }
        }
        isForeign[rarest] = false;
        if (getInsideLength(false) < MINIMAL_KEPT_LENGTH * getInsideLength(true))
        {
            return {};
        }
    }

    pdf::PDFPrecompiledPage::VectorShapes result;
    for (size_t i = 0; i < sampleShapes.size(); ++i)
    {
        // The same shape can't be a part of the symbol and a mark
        const bool isPartOfSymbol = [&]()
        {
            for (size_t j = 0; j < sampleShapes.size(); ++j)
            {
                if (!isForeign[j] && isInside[j] && isSameShape(*sampleShapes[i], *sampleShapes[j]))
                {
                    return true;
                }
            }
            return false;
        }();
        if (isForeign[i] && !isPartOfSymbol)
        {
            result.push_back(*sampleShapes[i]);
        }
    }
    return result;
}

pdf::PDFPrecompiledPage::VectorShapes FixtureSymbolFinderSampleData::getConfirmedForeignShapes(const pdf::PDFPrecompiledPage::VectorShapes& marks,
                                                                                                const pdf::PDFPrecompiledPage::VectorShapes& shapes,
                                                                                                const std::vector<FixtureSymbolFinder::Match>& matches,
                                                                                                const QRectF& sampleRect,
                                                                                                const pdf::PDFPage* page) const
{
    using VectorShape = pdf::PDFPrecompiledPage::VectorShape;

    const double sampleSize = std::max(sampleRect.width(), sampleRect.height());
    const double tolerance = std::max(0.6, 0.08 * sampleSize);

    // The sample itself must be found too
    const FixtureSymbolFinder::Match* sampleMatch = nullptr;
    for (const FixtureSymbolFinder::Match& match : matches)
    {
        if (sampleRect.contains(match.center) && (!sampleMatch || QLineF(match.center, sampleRect.center()).length() < QLineF(sampleMatch->center, sampleRect.center()).length()))
        {
            sampleMatch = &match;
        }
    }
    if (!sampleMatch || matches.size() < MINIMAL_MATCHES_WITHOUT_MARKS)
    {
        return {};
    }

    const QTransform pagePointToImagePoint = getPagePointToImagePoint(page, nullptr);
    const QTransform imagePointToPagePoint = pagePointToImagePoint.inverted();
    const double symmetryAngle = coarseSamples.front().symmetryAngle;
    const bool isMirrorSymmetric = !coarseSamples.front().isMirrorSearched;
    const bool isRound = symmetryAngle <= 45.0;

    // Convex hull of the symbol without the marks
    std::vector<QPointF> points;
    for (const VectorShape& shape : shapes)
    {
        if (sampleRect.contains(shape.center) && std::none_of(marks.cbegin(), marks.cend(), [&shape](const VectorShape& mark) { return isSameShape(mark, shape); }))
        {
            points.insert(points.end(), shape.points.cbegin(), shape.points.cend());
        }
    }
    auto isInsideOfSymbol = [&points](const QPointF& center)
    {
        // The point is outside, if all points of the symbol lie in a half plane from it
        std::vector<double> angles;
        for (const QPointF& point : points)
        {
            angles.push_back(std::atan2(point.y() - center.y(), point.x() - center.x()));
        }
        if (angles.size() < 3)
        {
            return false;
        }
        std::sort(angles.begin(), angles.end());
        double largestGap = angles.front() + 2.0 * std::numbers::pi - angles.back();
        for (size_t i = 1; i < angles.size(); ++i)
        {
            largestGap = std::max(largestGap, angles[i] - angles[i - 1]);
        }
        return largestGap < std::numbers::pi;
    };

    pdf::PDFPrecompiledPage::VectorShapes result;
    for (const VectorShape& mark : marks)
    {
        FixtureSymbolFinderPointGrid grid(std::max(sampleSize, 1.0));
        for (const VectorShape& shape : shapes)
        {
            if (isSameShape(mark, shape))
            {
                grid.add(shape.center);
            }
        }

        const QPointF imageOffset = pagePointToImagePoint.map(mark.center) - pagePointToImagePoint.map(sampleMatch->center);
        const double distance = QLineF(mark.center, sampleMatch->center).length();
        const double neighbourhoodRadius = distance + 1.5 * sampleSize;

        size_t samePlaceCount = 0;
        size_t otherPlaceCount = 0;
        double expectedSamePlaceCount = 0.0;
        for (const FixtureSymbolFinder::Match& match : matches)
        {
            if (&match == sampleMatch)
            {
                continue;
            }

            // Places of the mark, if it was a part of the symbol (more of them for a symmetric symbol)
            std::vector<QPointF> places;
            if (!isRound)
            {
                const QPointF imageCenter = pagePointToImagePoint.map(match.center);
                for (double symmetry = 0.0; symmetry < 359.9; symmetry += symmetryAngle)
                {
                    for (bool mirrored : { false, true })
                    {
                        if (mirrored != match.mirrored && !isMirrorSymmetric)
                        {
                            continue;
                        }

                        const double radians = qDegreesToRadians(match.angle + symmetry);
                        const double x = (mirrored ? -imageOffset.x() : imageOffset.x()) * match.scale;
                        const double y = imageOffset.y() * match.scale;
                        places.push_back(imagePointToPagePoint.map(imageCenter + QPointF(std::cos(radians) * x - std::sin(radians) * y, std::sin(radians) * x + std::cos(radians) * y)));
                    }
                }
            }

            size_t nearCount = 0;
            size_t neighbourCount = 0;
            bool isAtSamePlace = false;
            grid.forEach(match.center, neighbourhoodRadius, [&](const QPointF& point)
            {
                const bool isSame = isRound ? std::abs(QLineF(match.center, point).length() - distance) <= tolerance
                                            : std::any_of(places.cbegin(), places.cend(), [&](const QPointF& place) { return QLineF(place, point).length() <= tolerance; });
                if (isSame)
                {
                    isAtSamePlace = true;
                    return;
                }
                ++neighbourCount;
                nearCount += QLineF(match.center, point).length() <= 0.75 * sampleSize ? 1 : 0;
            });

            samePlaceCount += isAtSamePlace ? 1 : 0;
            otherPlaceCount += nearCount > 0 ? 1 : 0;

            // Marks spread over the sheet (a grid of calculation points) are sometimes at the same place by chance
            const double samePlaceArea = isRound ? 4.0 * std::numbers::pi * distance * tolerance : places.size() * std::numbers::pi * tolerance * tolerance;
            expectedSamePlaceCount += neighbourCount * samePlaceArea / (std::numbers::pi * neighbourhoodRadius * neighbourhoodRadius);
        }

        // Probability, that so many marks are at the same place by chance (Poisson distribution)
        double probability = 1.0;
        double term = std::exp(-expectedSamePlaceCount);
        for (size_t i = 0; i < samePlaceCount; ++i)
        {
            probability -= term;
            term *= expectedSamePlaceCount / double(i + 1);
        }

        const bool isPartOfSymbol = samePlaceCount > 0 && probability < MINIMAL_CHANCE_PROBABILITY;
        const bool isAccent = isInsideOfSymbol(mark.center) && otherPlaceCount < 2;
        if (!isPartOfSymbol && !isAccent)
        {
            result.push_back(mark);
        }
    }
    return result;
}

FixtureSymbolFinder::Sample FixtureSymbolFinder::prepareSample(const pdf::PDFPrecompiledPage& compiledPage,
                                                               const pdf::PDFPage* page,
                                                               const QRectF& sampleRect,
                                                               pdf::PDFRenderer::Features features,
                                                               const Settings& settings,
                                                               const pdf::PDFOperationControl* control)
{
    Sample result;

    const double sampleSize = qMax(sampleRect.width(), sampleRect.height());
    if (!page || sampleSize <= 0.0 || page->getRotatedMediaBox().isEmpty())
    {
        return result;
    }

    std::shared_ptr<FixtureSymbolFinderSampleData> data = FixtureSymbolFinderSampleData::create(compiledPage, page, sampleRect, features, settings, {});

    // The rectangle drawn by the user often catches a mark of the drawing next to the
    // symbol, then the other symbols are not similar enough to the sample, because
    // they have no mark at that place. The marks are removed, if the symbols found
    // without them show, that the marks do not belong to the symbol.
    if (settings.removeForeignShapes && data->hasImage() && data->removeImages && !pdf::PDFOperationControl::isOperationCancelled(control))
    {
        const pdf::PDFPrecompiledPage::VectorShapes shapes = data->createPageToSearch(compiledPage).getVectorShapes(FixtureSymbolFinderSampleData::LARGE_PATH_FACTOR * sampleSize);
        pdf::PDFPrecompiledPage::VectorShapes foreignShapes = FixtureSymbolFinderSampleData::getForeignShapes(shapes, sampleRect);
        while (!foreignShapes.empty() && !pdf::PDFOperationControl::isOperationCancelled(control))
        {
            Sample cleanSample;
            const std::shared_ptr<FixtureSymbolFinderSampleData> cleanData = FixtureSymbolFinderSampleData::create(compiledPage, page, sampleRect, features, settings, foreignShapes);
            if (!cleanData->hasImage())
            {
                break;
            }

            cleanSample.m_data = cleanData;
            const std::vector<Match> matches = findOnPage(cleanSample, compiledPage, page, features, settings, control);
            if (pdf::PDFOperationControl::isOperationCancelled(control))
            {
                break;
            }

            pdf::PDFPrecompiledPage::VectorShapes confirmedShapes = cleanData->getConfirmedForeignShapes(foreignShapes, shapes, matches, sampleRect, page);
            if (confirmedShapes.size() == foreignShapes.size())
            {
                cleanData->samplePageMatches = matches;
                cleanData->hasSamplePageMatches = true;
                data = cleanData;
                break;
            }
            foreignShapes = std::move(confirmedShapes);
        }
    }

    if (settings.searchBlocks && data->removeImages && !pdf::PDFOperationControl::isOperationCancelled(control))
    {
        data->block = FixtureBlockFinder::createBlock(FixtureBlockFinder::createDrawing(compiledPage), sampleRect);
    }

    if (data->hasImage() || data->block.isValid())
    {
        result.m_data = std::move(data);
    }
    return result;
}

std::shared_ptr<FixtureSymbolFinderSampleData> FixtureSymbolFinderSampleData::create(const pdf::PDFPrecompiledPage& compiledPage,
                                                                                      const pdf::PDFPage* page,
                                                                                      const QRectF& sampleRect,
                                                                                      pdf::PDFRenderer::Features features,
                                                                                      const FixtureSymbolFinder::Settings& settings,
                                                                                      pdf::PDFPrecompiledPage::VectorShapes foreignShapes)
{
    const QSizeF pageSize = page->getRotatedMediaBox().size();
    const pdf::PDFReal sampleSize = qMax(sampleRect.width(), sampleRect.height());

    auto data = std::make_shared<FixtureSymbolFinderSampleData>();
    data->samplePage = page;
    data->samplePageReference = page->getPageReference();

    // Resolution of the search is chosen so the sample has about 40 pixels,
    // but the image of the whole sheet must not be too large
    constexpr pdf::PDFReal targetSamplePixels = 40.0;
    pdf::PDFReal scale = qBound(0.5, targetSamplePixels / sampleSize, 6.0);
    const pdf::PDFReal pixels = pageSize.width() * pageSize.height() * scale * scale;
    if (pixels > FixtureSymbolFinderSampleData::MAXIMAL_PIXELS)
    {
        scale *= std::sqrt(FixtureSymbolFinderSampleData::MAXIMAL_PIXELS / pixels);
    }
    data->scale = scale;

    QSize imageSize;
    const QTransform pagePointToImagePoint = data->getPagePointToImagePoint(page, &imageSize);
    data->samplePagePointToImagePoint = pagePointToImagePoint;
    const QRect sampleImageRect = pagePointToImagePoint.mapRect(sampleRect).toAlignedRect();

    auto drawPage = [&](const pdf::PDFPrecompiledPage& pageToDraw, const QRect& area, double areaScale)
    {
        return FixtureSymbolFinderSampleData::drawPage(pageToDraw, page, pagePointToImagePoint, area, areaScale, features);
    };

    // Amount of the ink (darkness) of the sample drawn from the page
    auto getSampleInk = [&](const pdf::PDFPrecompiledPage& candidatePage)
    {
        const QImage sampleImage = drawPage(candidatePage, sampleImageRect, 1.0).convertToFormat(QImage::Format_Grayscale8);
        return FixtureSymbolFinderHelper::getInk(sampleImage, sampleImage.rect());
    };

    // Photos (aerial images of site plans), scans and text (light levels, labels,
    // title block) are not drawn, so they do not disturb the search. The sample
    // symbol itself can be a part of an image (scanned plan) or of the text
    // (glyph of a symbol font): images are removed only if something of the sample
    // stays visible, text only if most of the sample stays visible.
    pdf::PDFPrecompiledPage vectorPage = compiledPage;
    vectorPage.removeImages();
    pdf::PDFPrecompiledPage reducedPage = vectorPage;
    reducedPage.removeText();

    constexpr double minimalInk = 255.0;
    constexpr double minimalInkWithoutText = 0.6;
    const double vectorInk = getSampleInk(vectorPage);

    const pdf::PDFPrecompiledPage* pageToSearch = &compiledPage;
    if (vectorInk >= minimalInk)
    {
        data->removeImages = true;
        data->removeText = getSampleInk(reducedPage) >= minimalInkWithoutText * vectorInk;
        pageToSearch = data->removeText ? &reducedPage : &vectorPage;
    }

    // Lines and curves of the drawing larger than the symbol (isolines, curbs,
    // property lines, outlines of buildings) are not drawn, so a symbol crossed
    // or touched by such a line looks the same as an isolated symbol, and the
    // sample does not contain the lines around it. Some drawings consist of short
    // segments only, then nothing is removed. If the sample itself is a part of
    // a large path, the paths are kept.
    pdf::PDFPrecompiledPage smallPathsPage;
    if (settings.removeLargePaths && vectorInk >= minimalInk)
    {
        smallPathsPage = *pageToSearch;
        smallPathsPage.removeLargePaths(LARGE_PATH_FACTOR * sampleSize);
        if (getSampleInk(smallPathsPage) >= MINIMAL_INK_OF_SMALL_PATHS * getSampleInk(*pageToSearch))
        {
            data->largePathSize = LARGE_PATH_FACTOR * sampleSize;
            pageToSearch = &smallPathsPage;
        }
    }

    // Drawing of other colors (calculation points and isolines of photometric
    // plans, gray background layers) is not drawn. Antialiased edges of black
    // ink are gray, so a gray drawing can't be separated from the black ink
    // in the image, only by the colors of the paths.
    data->inkColor = FixtureSymbolFinderHelper::getInkColor(drawPage(*pageToSearch, sampleImageRect, 1.0), sampleImageRect.translated(-sampleImageRect.topLeft()));
    data->inkColorTolerance = INK_COLOR_TOLERANCE;
    pdf::PDFPrecompiledPage inkColorPage;
    if (data->inkColor.isValid && vectorInk >= minimalInk)
    {
        inkColorPage = *pageToSearch;
        inkColorPage.removePathsOfOtherColors(QColor(data->inkColor.red, data->inkColor.green, data->inkColor.blue), INK_COLOR_TOLERANCE);
        if (getSampleInk(inkColorPage) >= MINIMAL_INK_OF_INK_COLOR * getSampleInk(*pageToSearch))
        {
            data->removeOtherColors = true;
            pageToSearch = &inkColorPage;
        }
    }

    // Marks of the drawing next to the symbol
    pdf::PDFPrecompiledPage cleanPage;
    if (!foreignShapes.empty())
    {
        cleanPage = *pageToSearch;
        removeShapes(cleanPage, foreignShapes);
        pageToSearch = &cleanPage;
        data->foreignShapes = std::move(foreignShapes);
    }

    const QImage image = drawPage(*pageToSearch, QRect(QPoint(0, 0), imageSize), 1.0);
    const QImage grayImage = FixtureSymbolFinderHelper::applyInkColor(image, data->inkColor);

    QRect inkRect = FixtureSymbolFinder::getInkBoundingRect(grayImage, sampleImageRect);
    if (inkRect.isEmpty() || inkRect.width() < 3 || inkRect.height() < 3)
    {
        return data;
    }
    inkRect = inkRect.adjusted(-1, -1, 1, 1).intersected(grayImage.rect());
    data->inkSize = inkRect.size();

    // Reduced samples of all sizes, the smaller ones only if the image is reduced more
    std::vector<int> coarseSampleSizes = { settings.coarseSampleSize };
    for (int size : FixtureSymbolFinderHelper::SMALLER_COARSE_SAMPLE_SIZES)
    {
        if (size < coarseSampleSizes.back())
        {
            coarseSampleSizes.push_back(size);
        }
    }

    const int inkSize = std::max(inkRect.width(), inkRect.height());
    for (int coarseSampleSize : coarseSampleSizes)
    {
        const double coarseScale = FixtureSymbolFinderHelper::getCoarseScale(inkSize, coarseSampleSize);
        if (!data->coarseSamples.empty() && coarseScale >= data->coarseSamples.back().scale)
        {
            break;
        }

        // The default reduced sample is cut from the reduced image of the whole sheet,
        // the smaller ones (used rarely) from a reduced area around the sample
        FixtureSymbolFinderHelper::CoarseSample coarseSample;
        if (data->coarseSamples.empty())
        {
            coarseSample = FixtureSymbolFinderHelper::createCoarseSample(FixtureSymbolFinderHelper::createCoarseImage(grayImage, coarseScale), inkRect, coarseScale, settings);
        }
        else
        {
            const int margin = 4 * inkSize;
            const QRect area = inkRect.adjusted(-margin, -margin, margin, margin).intersected(grayImage.rect());
            coarseSample = FixtureSymbolFinderHelper::createCoarseSample(FixtureSymbolFinderHelper::createCoarseImage(grayImage.copy(area), coarseScale), inkRect.translated(-area.topLeft()), coarseScale, settings);
        }
        if (!coarseSample.isValid())
        {
            break;
        }
        data->coarseSamples.push_back(std::move(coarseSample));
    }

    if (data->coarseSamples.empty())
    {
        return data;
    }
    data->sampleGrayImage = grayImage;

    // Candidates are confirmed in the areas of the page drawn at the resolution,
    // at which the sample has the requested size
    data->fineScale = qBound(0.125, double(qMax(settings.fineSampleSize, 8)) / qMax(inkRect.width(), inkRect.height()), 16.0);
    const QRect fineSampleArea = QRectF(QPointF(sampleImageRect.topLeft()) * data->fineScale, QPointF(sampleImageRect.bottomRight() + QPoint(1, 1)) * data->fineScale).toAlignedRect();
    const QImage fineSampleImage = FixtureSymbolFinderHelper::applyInkColor(drawPage(*pageToSearch, fineSampleArea, data->fineScale), data->inkColor);
    QRect fineInkRect = FixtureSymbolFinder::getInkBoundingRect(fineSampleImage, fineSampleImage.rect());
    if (fineInkRect.isEmpty() || fineInkRect.width() < 3 || fineInkRect.height() < 3)
    {
        return data;
    }
    fineInkRect = fineInkRect.adjusted(-1, -1, 1, 1);
    data->inkCenter = (QRectF(fineInkRect).center() + QPointF(fineSampleArea.topLeft())) / data->fineScale;
    data->fineSample = FixtureSymbolFinderHelper::blur(FixtureSymbolFinderHelper::copyArea(fineSampleImage, fineInkRect.adjusted(-1, -1, 1, 1))).copy(1, 1, fineInkRect.width(), fineInkRect.height());

    return data;
}

std::vector<FixtureSymbolFinder::Match> FixtureSymbolFinderSampleData::combineMatches(const std::vector<FixtureSymbolFinder::Match>& matches,
                                                                                      const FixtureBlockFinder::Result& blocks,
                                                                                      const FixtureBlockFinder::Drawing& drawing,
                                                                                      const pdf::PDFPage* page) const
{
    const QTransform imagePointToSamplePagePoint = samplePagePointToImagePoint.inverted();
    const QTransform pagePointToImagePoint = getPagePointToImagePoint(page, nullptr);

    // The center in the image is the center of all ink in the rectangle of the sample
    const double maximalDistance = 0.5 * std::min(block.rect.width(), block.rect.height()) + 0.2 * std::max(block.rect.width(), block.rect.height());

    auto getDistance = [](const FixtureSymbolFinder::Match& match, const std::vector<FixtureBlockFinder::Match>& blockMatches)
    {
        double distance = std::numeric_limits<double>::infinity();
        for (const FixtureBlockFinder::Match& blockMatch : blockMatches)
        {
            distance = std::min(distance, QLineF(match.center, blockMatch.center).length());
        }
        return distance;
    };

    // The copies are certain, the other symbols found in the image are kept, if the lines
    // of the symbol are drawn there and they are not known to be something else
    std::vector<FixtureSymbolFinder::Match> result;
    for (const FixtureBlockFinder::Match& blockMatch : blocks.matches)
    {
        const QTransform transform = imagePointToSamplePagePoint * blockMatch.transform * pagePointToImagePoint;
        const double sign = blockMatch.mirrored ? -1.0 : 1.0;

        FixtureSymbolFinder::Match match;
        match.center = blockMatch.center;
        match.score = std::min(blockMatch.score + blockMatch.extra, 1.0);
        match.edgeScore = match.score;
        match.mirrored = blockMatch.mirrored;
        match.angle = std::fmod(qRadiansToDegrees(std::atan2(sign * transform.m12(), sign * transform.m11())) + 360.0, 360.0);
        result.push_back(match);
    }
    std::optional<FixtureBlockFinder::Lines> lines;
    for (const FixtureSymbolFinder::Match& match : matches)
    {
        if (getDistance(match, blocks.matches) <= maximalDistance || getDistance(match, blocks.otherSymbols) <= maximalDistance)
        {
            continue;
        }

        // An arrowhead, a dash or a letter can look as the symbol, but the lines of
        // the symbol are not drawn there
        if (!lines)
        {
            lines.emplace(drawing, std::max(block.rect.width(), block.rect.height()));
        }
        const QPointF imageCenter = pagePointToImagePoint.map(match.center);
        const QTransform transform = samplePagePointToImagePoint * QTransform::fromTranslate(-inkCenter.x(), -inkCenter.y()) *
                                     QTransform::fromScale(match.mirrored ? -match.scale : match.scale, match.scale) * QTransform().rotate(match.angle) *
                                     QTransform::fromTranslate(imageCenter.x(), imageCenter.y()) * pagePointToImagePoint.inverted();
        if (FixtureBlockFinder::getDrawnPart(block, *lines, transform) < MINIMAL_DRAWN_PART)
        {
            continue;
        }
        result.push_back(match);
    }
    return result;
}

std::vector<FixtureSymbolFinder::Match> FixtureSymbolFinder::findOnPage(const Sample& sample,
                                                                       const pdf::PDFPrecompiledPage& compiledPage,
                                                                       const pdf::PDFPage* page,
                                                                       pdf::PDFRenderer::Features features,
                                                                       const Settings& settings,
                                                                       const pdf::PDFOperationControl* control)
{
    std::vector<Match> result = findInImage(sample, compiledPage, page, features, settings, control);

    const FixtureSymbolFinderSampleData* data = sample.m_data.get();
    if (!data || !data->block.isValid() || !page || pdf::PDFOperationControl::isOperationCancelled(control))
    {
        return result;
    }

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(compiledPage);
    const FixtureBlockFinder::Result blocks = FixtureBlockFinder::find(data->block, drawing, { settings.rotations, settings.mirrors }, control);
    if (pdf::PDFOperationControl::isOperationCancelled(control))
    {
        return std::vector<Match>();
    }
    return data->combineMatches(result, blocks, drawing, page);
}

std::vector<FixtureSymbolFinder::Match> FixtureSymbolFinder::findInImage(const Sample& sample,
                                                                        const pdf::PDFPrecompiledPage& compiledPage,
                                                                        const pdf::PDFPage* page,
                                                                        pdf::PDFRenderer::Features features,
                                                                        const Settings& settings,
                                                                        const pdf::PDFOperationControl* control)
{
    std::vector<Match> result;

    const FixtureSymbolFinderSampleData* data = sample.m_data.get();
    if (!data || !data->hasImage() || !page || page->getRotatedMediaBox().isEmpty())
    {
        return result;
    }

    // The symbols have the same size in the points of all sheets, so all sheets
    // are drawn at the scale of the sheet of the sample
    QSize imageSize;
    const QTransform pagePointToImagePoint = data->getPagePointToImagePoint(page, &imageSize);
    if (double(imageSize.width()) * imageSize.height() > FixtureSymbolFinderSampleData::MAXIMAL_PIXELS_OF_OTHER_SHEETS)
    {
        return result;
    }

    // The sheet of the sample was already drawn, when the sample was prepared
    const bool isSamplePage = page == data->samplePage && page->getPageReference() == data->samplePageReference;
    if (isSamplePage && data->hasSamplePageMatches)
    {
        return data->samplePageMatches;
    }

    const pdf::PDFPrecompiledPage pageToSearch = data->createPageToSearch(compiledPage);
    if (pdf::PDFOperationControl::isOperationCancelled(control))
    {
        return result;
    }

    QImage grayImage = data->sampleGrayImage;
    if (!isSamplePage)
    {
        const QImage image = FixtureSymbolFinderSampleData::drawPage(pageToSearch, page, pagePointToImagePoint, QRect(QPoint(0, 0), imageSize), 1.0, features);
        if (pdf::PDFOperationControl::isOperationCancelled(control))
        {
            return result;
        }
        grayImage = FixtureSymbolFinderHelper::applyInkColor(image, data->inkColor);
    }

    // A small sample on a dense sheet (every window of the reduced image has ink)
    // would take minutes, then a smaller reduced sample is used: there are more
    // candidates, which are confirmed in the sharp image as all candidates
    size_t level = 0;
    FixtureSymbolFinderHelper::Image coarseImage;
    for (; level < data->coarseSamples.size(); ++level)
    {
        coarseImage = FixtureSymbolFinderHelper::createImage(FixtureSymbolFinderHelper::createCoarseImage(grayImage, data->coarseSamples[level].scale), true);
        if (level + 1 == data->coarseSamples.size() ||
            FixtureSymbolFinderHelper::getCoarseWork(coarseImage, data->coarseSamples[level]) <= FixtureSymbolFinderHelper::COARSE_WORK_LIMIT ||
            pdf::PDFOperationControl::isOperationCancelled(control))
        {
            break;
        }
    }
    grayImage = QImage();

    const FixtureSymbolFinderHelper::CoarseResult coarse = FixtureSymbolFinderHelper::searchCoarse(coarseImage, data->coarseSamples[level], control);
    if (pdf::PDFOperationControl::isOperationCancelled(control))
    {
        return result;
    }

    auto renderer = [&](const QRect& area)
    {
        return FixtureSymbolFinderHelper::applyInkColor(FixtureSymbolFinderSampleData::drawPage(pageToSearch, page, pagePointToImagePoint, area, data->fineScale, features), data->inkColor);
    };
    Settings confirmSettings = settings;
    if (!data->removeImages)
    {
        // The sample is a part of a picture
        confirmSettings.threshold = std::min(confirmSettings.threshold, FixtureSymbolFinderSampleData::SCANNED_SYMBOL_THRESHOLD);
    }
    std::vector<FixtureSymbolFinderHelper::Candidate> confirmed = FixtureSymbolFinderHelper::confirm(data->fineSample, data->fineScale, coarse, renderer, confirmSettings, control);
    if (pdf::PDFOperationControl::isOperationCancelled(control))
    {
        return result;
    }

    const double suppressDistance = 0.5 * std::min(data->inkSize.width(), data->inkSize.height());
    confirmed = FixtureSymbolFinderHelper::suppressOverlapping(std::move(confirmed), data->inkSize, std::max(suppressDistance, 1.0));

    const QTransform imagePointToPagePoint = pagePointToImagePoint.inverted();
    for (const FixtureSymbolFinderHelper::Candidate& candidate : confirmed)
    {
        result.push_back({ imagePointToPagePoint.map(candidate.center), candidate.score, candidate.angle, candidate.scale, candidate.mirrored, candidate.edgeScore });
    }

    return result;
}

bool FixtureSymbolFinder::isSimilar(const Match& match, double threshold)
{
    return match.score >= threshold && match.edgeScore >= threshold - FixtureSymbolFinderHelper::EDGE_THRESHOLD_TOLERANCE;
}

}   // namespace pdfplugin
