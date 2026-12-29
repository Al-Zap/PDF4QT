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

#ifndef PDFPAINTER_H
#define PDFPAINTER_H

#include "pdfutils.h"
#include "pdfpattern.h"
#include "pdfrenderer.h"
#include "pdfpagecontentprocessor.h"
#include "pdftextlayout.h"
#include "pdfcolorconvertor.h"
#include "pdfcompactpath.h"
#include "pdfsnapper.h"
#include "pdfimagescaling.h"

#include <QPen>
#include <QBrush>
#include <QElapsedTimer>

#include <atomic>
#include <compare>
#include <unordered_map>
#include <array>

namespace pdf
{

/// Base painter, encapsulating common functionality for all PDF painters (for example,
/// direct painter, or painter, which generates list of graphic commands).
class PDFPainterBase : public PDFPageContentProcessor
{
    using BaseClass = PDFPageContentProcessor;

public:
    explicit PDFPainterBase(PDFRenderer::Features features,
                            const PDFPage* page,
                            const PDFDocument* document,
                            const PDFFontCache* fontCache,
                            const PDFICCProfileCache* iccProfileCache,
                            const PDFCMS* cms,
                            const PDFOptionalContentActivity* optionalContentActivity,
                            QTransform pagePointToDevicePointMatrix,
                            const PDFMeshQualitySettings& meshQualitySettings);

    virtual bool isContentSuppressedByOC(PDFObjectReference ocgOrOcmd) override;

protected:
    virtual void performUpdateGraphicsState(const PDFPageContentProcessorState& state) override;
    virtual void performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup) override;
    virtual void setWorldMatrix(const QTransform& matrix) = 0;
    virtual void setCompositionMode(QPainter::CompositionMode mode) = 0;

    /// Returns current pen
    const QPen& getCurrentPen() { return m_currentPen.get(this, &PDFPainterBase::getCurrentPenImpl); }

    /// Returns current brush
    const QBrush& getCurrentBrush() { return m_currentBrush.get(this, &PDFPainterBase::getCurrentBrushImpl); }

    /// Returns effective stroking alpha from transparency groups and current graphic state
    PDFReal getEffectiveStrokingAlpha() const;

    /// Returns effective filling alpha from transparency groups and current graphic state
    PDFReal getEffectiveFillingAlpha() const;

    /// Returns true, if blend mode can be set according the transparency group stack
    bool canSetBlendMode(BlendMode mode) const;

    /// Returns, if feature is turned on
    bool hasFeature(PDFRenderer::Feature feature) const { return m_features.testFlag(feature); }

private:
    /// Returns current pen (implementation)
    QPen getCurrentPenImpl() const;

    /// Returns current brush (implementation)
    QBrush getCurrentBrushImpl() const;

    struct PDFTransparencyGroupPainterData
    {
        PDFTransparencyGroup group;
        PDFReal alphaStroke = 1.0;
        PDFReal alphaFill = 1.0;
        BlendMode blendMode = BlendMode::Normal;
    };

    PDFRenderer::Features m_features;
    PDFCachedItem<QPen> m_currentPen;
    PDFCachedItem<QBrush> m_currentBrush;
    std::vector<PDFTransparencyGroupPainterData> m_transparencyGroupDataStack;
};

/// Processor, which processes PDF's page commands on the QPainter. It works with QPainter
/// and with transformation matrix, which translates page points to the device points.
/// Only basic transparency is supported, advanced transparency, such as transparency groups,
/// are not supported. Painter will try to emulate them so painting will not fail completely.
class PDFPainter : public PDFPainterBase
{
    using BaseClass = PDFPainterBase;

public:
    /// Constructs new PDFPainter object, with default parameters.
    /// \param painter Painter, on which page content is drawn
    /// \param features Features of the painter
    /// \param pagePointToDevicePointMatrix Matrix, which translates page points to device points
    /// \param page Page, which will be drawn
    /// \param document Document owning the page
    /// \param fontCache Font cache
    /// \param iccProfileCache Cache of the decoded ICC profiles of the document (can be nullptr)
    /// \param cms Color management system
    /// \param optionalContentActivity Activity of optional content
    /// \param meshQualitySettings Mesh quality settings
    explicit PDFPainter(QPainter* painter,
                        PDFRenderer::Features features,
                        QTransform pagePointToDevicePointMatrix,
                        const PDFPage* page,
                        const PDFDocument* document,
                        const PDFFontCache* fontCache,
                        const PDFICCProfileCache* iccProfileCache,
                        const PDFCMS* cms,
                        const PDFOptionalContentActivity* optionalContentActivity,
                        const PDFMeshQualitySettings& meshQualitySettings);
    virtual ~PDFPainter() override;

    /// Sets the color convertor, which is applied to all colors painted by this painter.
    /// By default, no color convertor is set, so colors are painted unmodified.
    ///
    /// Jakub Melka: the convertor is intentionally set on this class and not on the base
    /// class PDFPainterBase. The other descendant of the base class, PDFPrecompiledPageGenerator,
    /// must not convert colors while generating the page - the conversion is performed
    /// afterwards, on the resulting precompiled page (see PDFPrecompiledPage::convertColors),
    /// so colors would be converted twice.
    /// \param colorConvertor Color convertor
    void setColorConvertor(const PDFColorConvertor& colorConvertor) { m_colorConvertor = colorConvertor; }

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual void performPointPainting(const QPainterPath& path) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual void performImagePainting(const QImage& image) override;
    virtual void performMeshPainting(const PDFMesh& mesh) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual void setWorldMatrix(const QTransform& matrix) override;
    virtual void setCompositionMode(QPainter::CompositionMode mode) override;
    virtual bool performTextCharacterDrawing(const PDFRealTextDrawInfo& info) override;

private:
    QPainter* m_painter;
    PDFColorConvertor m_colorConvertor;
};

/// Precompiled page contains precompiled graphic instructions of a PDF page to draw it quickly
/// on the target painter. It enables very fast drawing, because instructions are not decoded
/// and interpreted from the PDF stream, but they are just "played" on the painter.
class PDF4QTLIBCORESHARED_EXPORT PDFPrecompiledPage
{
public:
    explicit inline PDFPrecompiledPage() = default;

    inline PDFPrecompiledPage(const PDFPrecompiledPage&) = default;
    inline PDFPrecompiledPage(PDFPrecompiledPage&&) = default;
    inline PDFPrecompiledPage& operator=(const PDFPrecompiledPage&) = default;
    inline PDFPrecompiledPage& operator=(PDFPrecompiledPage&&) = default;

    enum class InstructionType : uint8_t
    {
        Invalid,
        DrawPath,
        DrawImage,
        DrawMesh,
        Clip,
        SaveGraphicState,
        RestoreGraphicState,
        SetWorldMatrix,
        SetCompositionMode
    };

    struct Instruction
    {
        inline Instruction() = default;
        inline Instruction(InstructionType type, size_t dataIndex) :
            type(type),
            dataIndex(uint32_t(dataIndex))
        {

        }

        InstructionType type = InstructionType::Invalid;
        uint32_t dataIndex = 0;
    };

    /// Paints page onto the painter using matrix
    /// \param painter Painter, onto which is page drawn
    /// \param cropBox Page's crop box
    /// \param pagePointToDevicePointMatrix Page point to device point transformation matrix
    /// \param features Renderer features
    /// \param opacity Opacity of page graphics
    /// \param scaledImageCache Cache of the downscaled images (it can be nullptr). The
    ///        cache is owned by the caller and it is shared between the successive
    ///        drawings, so an image drawn at the same size again is scaled only once.
    ///        The cache is not thread safe - pass nullptr, when the page is drawn
    ///        from a worker thread.
    void draw(QPainter* painter,
              const QRectF& cropBox,
              const QTransform& pagePointToDevicePointMatrix,
              PDFRenderer::Features features,
              PDFReal opacity,
              PDFScaledImageCache* scaledImageCache = nullptr) const;

    /// Draws the page into the raster image using multiple threads. The image is divided
    /// into horizontal bands, each band is drawn by its own thread with its own painter,
    /// and the paths and images, which lie outside of the band, are skipped. The bands
    /// share no painter paths with each other nor with other threads: each band draws
    /// its own copies of them (see the note about the painter paths in CLAUDE.md), so
    /// this function can be called on a worker thread while the page is also drawn
    /// by the main thread. The image must be already filled by its background.
    /// \param image Target image (its device pixel ratio is taken into account)
    /// \param cropBox Crop box of the page
    /// \param pagePointToDevicePointMatrix Matrix mapping page points to the logical pixels of the image
    /// \param features Renderer features
    /// \param opacity Opacity of the page
    /// \param bandCount Number of bands (and threads), at least 1
    /// \param cancelFlag Optional flag, drawing stops early, when it is set
    void drawParallel(QImage* image,
                      const QRectF& cropBox,
                      const QTransform& pagePointToDevicePointMatrix,
                      PDFRenderer::Features features,
                      PDFReal opacity,
                      int bandCount,
                      const std::atomic_bool* cancelFlag = nullptr) const;

    /// Redact path - remove all content intersecting given path,
    /// and fill redact path with given color.
    /// \param redactPath Redaction path in page coordinates
    /// \param color Redaction color (if invalid, nothing is being drawn)
    void redact(QPainterPath redactPath, const QTransform& matrix, QColor color);

    /// Calls the callback for each path of the vector graphics drawn by the page,
    /// i.e. for each drawn path, which is not a text glyph. The matrix passed to
    /// the callback maps the path to the page coordinates. It is used to collect
    /// the geometry of a drawing, to which the measuring tools snap. Points (see
    /// \p addPoints) are not lines, so the callback is not called for them.
    /// \param callback Callback called with the path and its page matrix
    void enumerateVectorPaths(const std::function<void(const QPainterPath& path, const QTransform& matrix)>& callback) const;

    /// Returns count of the drawn paths (including the text glyphs)
    size_t getPathCount() const { return m_paths.size(); }

    void addPath(const QPen& pen, const QBrush& brush, const QPainterPath& path, bool isText);

    /// Adds points painted as dots by the round caps of the pen
    /// \param pen Pen
    /// \param path Path with a very short line for each point
    void addPoints(const QPen& pen, const QPainterPath& path);

    void addClip(QPainterPath path);
    void addImage(QImage image);

    /// Adds a large JPEG image, which is decoded at the size, at which it is drawn. Its
    /// preview is decoded by \p prepareDeferredImages. \sa PDFDeferredImage
    void addDeferredImage(PDFDeferredImagePointer image);

    /// Decodes the previews of the deferred images (in parallel), see \p addDeferredImage.
    /// Images, which can't be decoded, are removed and the errors are appended to \p errors.
    /// \param errors Rendering errors
    /// \param operationControl Operation control (cancellation)
    void prepareDeferredImages(QList<PDFRenderError>& errors, const PDFOperationControl* operationControl);
    void addMesh(PDFMesh mesh, PDFReal alpha);
    void addSaveGraphicState() { m_instructions.emplace_back(InstructionType::SaveGraphicState, 0); }
    void addRestoreGraphicState() { m_instructions.emplace_back(InstructionType::RestoreGraphicState, 0); }
    void addSetWorldMatrix(const QTransform& matrix);
    void addSetCompositionMode(QPainter::CompositionMode compositionMode);

    /// Removes the images and the meshes (shadings) from the page, so only
    /// the vector graphics and the text are drawn. It is used, when the
    /// drawing must be analyzed without a photo or a scan in the background.
    void removeImages();

    /// Removes the text from the page, so only the vector graphics
    /// and the images are drawn
    void removeText();

    /// Removes the parts of the vector graphics, which are larger than the given
    /// size in the page coordinates: whole paths, or the subpaths of a larger path
    /// (subpaths of a filled path lying inside of a removed subpath are removed too,
    /// so holes of the removed areas do not become filled shapes). Long lines,
    /// curves and areas of a drawing are removed, small symbols stay. The text
    /// is not changed.
    /// \param maximalSize Maximal width and height of a path or subpath
    void removeLargePaths(PDFReal maximalSize);

    /// Removes the vector paths lying outside of all rectangles (page coordinates), so
    /// a part of a page with millions of paths is drawn quickly for an analysis. Images
    /// and text stay. Clipping paths keep their subpaths in the rectangles, a clipping
    /// path of more than 1024 points is replaced by its bounds.
    /// \param rectangles Rectangles of the page, whose paths are kept
    void removePathsOutside(const std::vector<QRectF>& rectangles);

    /// Removes the paths (also the text), whose color differs from the given color
    /// (the largest difference of the red, green and blue channels is larger than
    /// the tolerance). Paths, which are stroked or filled by the given color,
    /// stay, and so do the paths painted by a pattern or a gradient.
    /// \param color Color
    /// \param tolerance Tolerance of the channels (0 - 255)
    void removePathsOfOtherColors(const QColor& color, int tolerance);

    /// Pen and brush, by which a shape is painted
    struct VectorShapeStyle
    {
        QRgb penColor = 0;
        PDFReal penWidth = 0.0;
        int penStyle = 0;
        QRgb brushColor = 0;
        int brushStyle = 0;

        auto operator<=>(const VectorShapeStyle&) const = default;
    };

    /// Subpath of the vector graphics
    struct VectorPath
    {
        VectorShapeStyle style;

        /// Points of the subpath (also the control points of the curves) in the page coordinates
        std::vector<QPointF> points;

        /// Index of the path and index of its subpath
        std::pair<size_t, size_t> subpath;
    };

    using VectorPaths = std::vector<VectorPath>;

    /// Returns the subpaths of the vector graphics (without the text and the points)
    /// in the order, in which they are drawn
    VectorPaths getVectorPaths() const;

    /// Shape of the vector graphics: subpaths of the same style, whose ends meet
    /// (an outline drawn by separate lines), or a cross of two lines. Its length
    /// and its radius do not depend on its rotation, so the same marks of
    /// a drawing are recognized by them.
    struct VectorShape
    {
        VectorShapeStyle style;

        /// Points of the shape (also the control points of the curves) in the page coordinates
        std::vector<QPointF> points;

        /// Center of the lines of the shape in the page coordinates
        QPointF center;

        /// Length of the lines of the shape
        PDFReal length = 0.0;

        /// Distance of the farthest point from the center
        PDFReal radius = 0.0;

        /// All points lie on a line
        bool isLine = false;

        /// Two lines crossing in their centers
        bool isCross = false;

        /// Subpaths of the shape (index of the path and index of its subpath)
        std::vector<std::pair<size_t, size_t>> subpaths;
    };

    using VectorShapes = std::vector<VectorShape>;

    /// Returns the shapes of the vector graphics (without the text) not larger
    /// than the given size in the page coordinates
    /// \param maximalSize Maximal width and height of a shape
    VectorShapes getVectorShapes(PDFReal maximalSize) const;

    /// Removes the shapes returned by \ref getVectorShapes of this page (the page
    /// must not be changed between the calls)
    /// \param shapes Shapes
    void removeVectorShapes(const VectorShapes& shapes);

    /// Optimizes page memory allocation to contain less space
    void optimize();

    /// Converts all colors
    void convertColors(const PDFColorConvertor& colorConvertor);

    /// Finalizes precompiled page
    /// \param compilingTimeNS Compiling time in nanoseconds
    /// \param errors List of rendering errors
    void finalize(qint64 compilingTimeNS, QList<PDFRenderError> errors);

    /// Returns compiling time in nanoseconds
    qint64 getCompilingTimeNS() const { return m_compilingTimeNS; }

    /// Returns a list of rendering errors
    const QList<PDFRenderError>& getErrors() const { return m_errors; }

    /// Returns true, if page is valid (i.e. has nonzero instruction count)
    bool isValid() const { return !m_instructions.empty(); }

    /// Returns memory consumption estimate
    qint64 getMemoryConsumptionEstimate() const { return m_memoryConsumptionEstimate; }

    /// Returns paper color
    QColor getPaperColor() const { return m_paperColor; }
    void setPaperColor(QColor paperColor) { m_paperColor = paperColor; }

    PDFSnapInfo* getSnapInfo() { return &m_snapInfo; }
    const PDFSnapInfo* getSnapInfo() const { return &m_snapInfo; }

    /// Mark this precompiled page as accessed at a current time
    void markAccessed() { m_expirationTimer.start(); }

    /// Has page content expired with given timeout? This function
    /// is used together with function \p markAccessed to control
    /// cached pages expiration policy. Pages can be marked as accessed,
    /// and too old accessed pages can be removed.
    /// \sa markAccessed
    bool hasExpired(qint64 timeout) const { return m_expirationTimer.hasExpired(timeout); }

    struct GraphicPieceInfo
    {
        enum class Type
        {
            Unknown,
            Text,
            VectorGraphics,
            Image,
            Shading
        };

        bool operator<(const GraphicPieceInfo& other) const
        {
            return std::tie(type, hash) < std::tie(other.type, other.hash);
        }

        bool isText() const { return type == Type::Text; }
        bool isVectorGraphics() const { return type == Type::VectorGraphics; }
        bool isImage() const { return type == Type::Image; }
        bool isShading() const { return type == Type::Shading; }

        Type type = Type::Unknown;
        QRectF boundingRect;
        std::array<uint8_t, 64> hash = { }; ///< Hash of all data
        std::array<uint8_t, 64> imageHash = { }; ///< Hash of the image only
        QPainterPath pagePath;
    };

    using GraphicPieceInfos = std::vector<GraphicPieceInfo>;

    /// Creates information about piece of graphic in this page,
    /// for example, for comparation reasons. Parameter \p epsilon
    /// is for numerical precision - values under epsilon are considered
    /// as equal.
    /// \param mediaBox Page's media box
    /// \param epsilon Epsilon
    GraphicPieceInfos calculateGraphicPieceInfos(QRectF mediaBox,
                                                 PDFReal epsilon) const;

private:
    /// Computes the distance of the clipped paths from the outline of each clip of a graphic
    /// state (\p ClipData::contentMargin), so a clip, whose paths lie inside of it, is not set
    void computeClipContentMargins();

    /// Pen and brush of the drawn paths. A sheet has hundreds of thousands of paths,
    /// but only a few pens and brushes.
    struct PathStyle
    {
        inline PathStyle() = default;
        PathStyle(const QPen& pen, const QBrush& brush, bool isText);

        /// Returns the bounds of the painted area of the path in the coordinates of the path
        /// (before the world matrix is applied), null rectangle means unknown bounds
        QRectF getBounds(const QPainterPath& path) const;

        QPen pen;
        QBrush brush;
        bool isText = false;
        bool isCosmeticPen = false; ///< Pen width is in the device pixels
        PDFReal cosmeticPenWidth = 0.0;
        bool isPoints = false; ///< Path consists of points painted by the round caps, it has no lines
    };

    /// Drawn path. Its elements are stored in the storage of the paths, so
    /// a line of a drawing takes tens of bytes instead of hundreds of them.
    struct PathData
    {
        /// Returns conservative bounds of the painted area (path control points + stroke),
        /// null rectangle means unknown bounds
        QRectF getBounds() const { return QRectF(QPointF(left, top), QPointF(right, bottom)); }

        /// Sets the bounds, they are rounded outwards to the single precision
        void setBounds(const QRectF& bounds);

        PDFCompactPathStorage::Reference path;
        uint32_t styleIndex = 0;
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
    };

    /// Stores the path
    /// \param path Path
    /// \param styleIndex Index of the pen and of the brush of the path
    PathData createPathData(const QPainterPath& path, uint32_t styleIndex);

    /// Returns the index of the style with the pen and the brush, the style is added, if it doesn't exist
    uint32_t getStyleIndex(const QPen& pen, const QBrush& brush, bool isText, bool isPoints = false);

    /// Removes the instructions, which change nothing: matrices, clips and composition modes, with
    /// which nothing is drawn, and saved states, in which nothing is drawn. Equal matrices are shared.
    void removeUselessInstructions();

    /// Converts the images to the smallest format, which holds their pixels exactly, and
    /// shares the data of the equal small images
    void compactImages();

    /// Returns the style of the path
    const PathStyle& getStyle(const PathData& pathData) const { return m_styles[pathData.styleIndex]; }

    struct DrawContext;

    /// Draws the instructions, see \p draw and \p drawParallel
    void drawImpl(QPainter* painter,
                  const QRectF& cropBox,
                  const QTransform& pagePointToDevicePointMatrix,
                  PDFRenderer::Features features,
                  PDFReal opacity,
                  PDFScaledImageCache* scaledImageCache,
                  const DrawContext& context) const;

    /// Appends the elements of the path (a whole subpath) to another path
    /// \param target Path, to which the subpath is added
    /// \param path Path
    /// \param begin First element of the subpath
    /// \param end Element after the last element of the subpath
    static void appendSubpath(QPainterPath& target, const QPainterPath& path, int begin, int end);

    /// Returns the subpaths of the path, whose bounds (transformed by the matrix and
    /// enlarged by the margin) intersect any of the rectangles
    static QPainterPath getSubpathsIntersecting(const QPainterPath& path, const QTransform& matrix, PDFReal margin, const std::vector<QRectF>& rectangles);

    struct ClipData
    {
        inline ClipData() = default;
        inline ClipData(QPainterPath path) :
            clipPath(qMove(path))
        {
            updateBounds();
        }

        /// Computes the bounds of the clip path and detects, if the clip path is
        /// an axis aligned rectangle. Must be called by the thread, which owns
        /// the path, after each change of the path.
        void updateBounds();

        QPainterPath clipPath;
        QRectF bounds; ///< Control point rectangle of the clip path
        bool isRectangle = false; ///< Clip path is an axis aligned rectangle equal to \p bounds
        PDFReal contentMargin = -1.0; ///< Distance of the paths clipped by this clip from its outline (in the coordinates of the clip), negative, if they may cross it
        PDFReal contentCosmeticPenWidth = 0.0; ///< Largest width of the cosmetic pens of the clipped paths (device pixels)
        QPainterPath reducedClipPath; ///< Clip path cut around the clipped paths (if they cross the outline of the clip)
        PDFReal reducedClipMargin = -1.0; ///< Distance of the clipped paths from the cut of \p reducedClipPath, negative, if there is none
    };

    struct PDF4QTLIBCORESHARED_EXPORT ImageData
    {
        inline ImageData() = default;
        inline ImageData(QImage image, PDFImageScaling::ImageType imageType) :
            image(qMove(image)),
            imageType(imageType)
        {

        }

        /// Image in the smallest format, which holds its pixels (see \p compactImages)
        QImage image;

        /// Format, to which the image is converted, when it is drawn (invalid, if it is not converted)
        QImage::Format drawFormat = QImage::Format_Invalid;

        /// Deferred image (decoded at the size, at which it is drawn). If it is set,
        /// then \p image is its preview. \sa PDFDeferredImage
        PDFDeferredImagePointer deferredImage;

        /// Returns the image at its full resolution
        QImage getFullResolutionImage() const;

        /// Type of the image, which selects the downscaler used, when the image is drawn
        /// at a smaller size than its own. It is determined once, when the image is added
        /// to the page, because determining it is expensive. \sa PDFImageScaling
        PDFImageScaling::ImageType imageType = PDFImageScaling::ImageType::Generic;
    };

    /// World matrix (always affine), it takes 48 bytes instead of 80 bytes of QTransform
    struct Matrix
    {
        inline Matrix() = default;
        inline Matrix(const QTransform& matrix) :
            values{ matrix.m11(), matrix.m12(), matrix.m21(), matrix.m22(), matrix.dx(), matrix.dy() }
        {

        }

        inline operator QTransform() const { return QTransform(values[0], values[1], values[2], values[3], values[4], values[5]); }

        std::array<PDFReal, 6> values = { 1.0, 0.0, 0.0, 1.0, 0.0, 0.0 };
    };

    struct MeshPaintData
    {
        inline MeshPaintData() = default;
        inline MeshPaintData(PDFMesh mesh, PDFReal alpha) :
            mesh(qMove(mesh)),
            alpha(alpha)
        {

        }

        PDFMesh mesh;
        PDFReal alpha = 1.0;
    };

    qint64 m_compilingTimeNS = 0;
    qint64 m_memoryConsumptionEstimate = 0;
    QColor m_paperColor = QColor(Qt::white);
    std::vector<Instruction> m_instructions;
    std::vector<PathData> m_paths;
    std::vector<PathStyle> m_styles;
    PDFCompactPathStorage m_pathStorage; ///< Elements of the drawn paths
    std::vector<ClipData> m_clips;
    std::vector<ImageData> m_images;
    std::vector<MeshPaintData> m_meshes;
    std::vector<Matrix> m_matrices;
    std::vector<QPainter::CompositionMode> m_compositionModes;
    QList<PDFRenderError> m_errors;
    PDFSnapInfo m_snapInfo;
    QElapsedTimer m_expirationTimer;

    /// Approximate size of the private data of a painter path (without its elements),
    /// including the overhead of the memory allocations of the data and of its elements
    static constexpr qint64 PAINTER_PATH_DATA_SIZE = 160;

    /// Approximate size of the private data of a pen (including the data of its brush)
    static constexpr qint64 PEN_DATA_SIZE = 160;

    /// Approximate size of the private data of an image (without its pixels), including
    /// the overhead of the memory allocations
    static constexpr qint64 IMAGE_DATA_SIZE = 224;

    /// Equal images with at most this size (in bytes) share their data
    static constexpr qint64 MAXIMAL_SHARED_IMAGE_SIZE = 4096;

    /// Approximate size of the private data of a brush
    static constexpr qint64 BRUSH_DATA_SIZE = 64;

    // Plan sheets exported from CAD programs set the graphic state for each drawn
    // object, so each path would get its own pen and brush, and each object is
    // clipped by the rectangle of its viewport - a sheet can have a hundred thousand
    // clips with only a few different clip paths. Equal pens, brushes and clip paths
    // are found by their hash while the page is being created, and they are
    // shared. Lookups are released by optimize().
    std::unordered_map<size_t, size_t> m_clipLookup;    ///< Hash of the clip path -> index of a clip with this hash
    std::unordered_map<size_t, uint32_t> m_styleLookup; ///< Hash of the pen and the brush -> index of the style with this hash
};

/// Processor, which processes PDF's page commands and writes them to the precompiled page.
/// Precompiled page then can be used to execute these commands on QPainter.
class PDF4QTLIBCORESHARED_EXPORT PDFPrecompiledPageGenerator : public PDFPainterBase
{
    using BaseClass = PDFPainterBase;

public:
    explicit PDFPrecompiledPageGenerator(PDFPrecompiledPage* precompiledPage,
                                         PDFRenderer::Features features,
                                         const PDFPage* page,
                                         const PDFDocument* document,
                                         const PDFFontCache* fontCache,
                                         const PDFICCProfileCache* iccProfileCache,
                                         const PDFCMS* cms,
                                         const PDFOptionalContentActivity* optionalContentActivity,
                                         const PDFMeshQualitySettings& meshQualitySettings);

protected:
    virtual void performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule) override;
    virtual void performPointPainting(const QPainterPath& path) override;
    virtual void performClipping(const QPainterPath& path, Qt::FillRule fillRule) override;
    virtual void performImagePainting(const QImage& image) override;
    virtual bool isDeferredImagePaintingSupported() const override;
    virtual void performDeferredImagePainting(const std::shared_ptr<PDFDeferredImage>& image) override;
    virtual void performMeshPainting(const PDFMesh& mesh) override;
    virtual void performSaveGraphicState(ProcessOrder order) override;
    virtual void performRestoreGraphicState(ProcessOrder order) override;
    virtual void setWorldMatrix(const QTransform& matrix) override;
    virtual void setCompositionMode(QPainter::CompositionMode mode) override;

private:
    PDFPrecompiledPage* m_precompiledPage;
};

}   // namespace pdf

#endif // PDFPAINTER_H
