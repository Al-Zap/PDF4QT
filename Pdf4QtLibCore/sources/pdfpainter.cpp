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

#include "pdfpainter.h"
#include "pdfpattern.h"
#include "pdfcms.h"
#include "pdfpainterutils.h"
#include "pdfpathboolean.h"
#include "pdfexecutionpolicy.h"

#include <QLineF>
#include <QPainter>
#include <QCryptographicHash>
#include <QtMath>

#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <unordered_map>

#include "pdfdbgheap.h"

namespace pdf
{

PDFPainterBase::PDFPainterBase(PDFRenderer::Features features,
                               const PDFPage* page,
                               const PDFDocument* document,
                               const PDFFontCache* fontCache,
                               const PDFICCProfileCache* iccProfileCache,
                               const PDFCMS* cms,
                               const PDFOptionalContentActivity* optionalContentActivity,
                               QTransform pagePointToDevicePointMatrix,
                               const PDFMeshQualitySettings& meshQualitySettings) :
    BaseClass(page, document, fontCache, iccProfileCache, cms, optionalContentActivity, pagePointToDevicePointMatrix, meshQualitySettings),
    m_features(features)
{

}

void PDFPainterBase::performUpdateGraphicsState(const PDFPageContentProcessorState& state)
{
    const PDFPageContentProcessorState::StateFlags flags = state.getStateFlags();

    // If current transformation matrix has changed, then update it
    if (flags.testFlag(PDFPageContentProcessorState::StateCurrentTransformationMatrix))
    {
        setWorldMatrix(getCurrentWorldMatrix());
    }

    if (flags.testFlag(PDFPageContentProcessorState::StateStrokeColor) ||
        flags.testFlag(PDFPageContentProcessorState::StateLineWidth) ||
        flags.testFlag(PDFPageContentProcessorState::StateLineCapStyle) ||
        flags.testFlag(PDFPageContentProcessorState::StateLineJoinStyle) ||
        flags.testFlag(PDFPageContentProcessorState::StateMitterLimit) ||
        flags.testFlag(PDFPageContentProcessorState::StateLineDashPattern) ||
        flags.testFlag(PDFPageContentProcessorState::StateAlphaStroking))
    {
        m_currentPen.dirty();
    }

    if (flags.testFlag(PDFPageContentProcessorState::StateFillColor) ||
        flags.testFlag(PDFPageContentProcessorState::StateAlphaFilling))
    {
        m_currentBrush.dirty();
    }

    // If current blend mode has changed, then update it
    if (flags.testFlag(PDFPageContentProcessorState::StateBlendMode))
    {
        // Try to simulate transparency groups. Use only first composition mode,
        // outside the transparency groups (so we are on pages main transparency
        // groups).

        const BlendMode blendMode = state.getBlendMode();
        if (canSetBlendMode(blendMode))
        {
            if (!PDFBlendModeInfo::isSupportedByQt(blendMode))
            {
                reportRenderErrorOnce(RenderErrorType::NotSupported, PDFTranslationContext::tr("Blend mode '%1' not supported.").arg(PDFBlendModeInfo::getBlendModeName(blendMode)));
            }

            const QPainter::CompositionMode compositionMode = PDFBlendModeInfo::getCompositionModeFromBlendMode(blendMode);
            setCompositionMode(compositionMode);
        }
        else if (blendMode != BlendMode::Normal && blendMode != BlendMode::Compatible)
        {
            reportRenderErrorOnce(RenderErrorType::NotSupported, PDFTranslationContext::tr("Blend mode '%1' is in transparency group, which is not supported.").arg(PDFBlendModeInfo::getBlendModeName(blendMode)));
        }
    }

    if (flags.testFlag(PDFPageContentProcessorState::StateSoftMask) && state.getSoftMask())
    {
        reportRenderErrorOnce(RenderErrorType::NotSupported, PDFTranslationContext::tr("Soft masks not supported."));
    }

    BaseClass::performUpdateGraphicsState(state);
}

bool PDFPainterBase::isContentSuppressedByOC(PDFObjectReference ocgOrOcmd)
{
    if (m_features.testFlag(PDFRenderer::IgnoreOptionalContent))
    {
        return false;
    }

    return PDFPageContentProcessor::isContentSuppressedByOC(ocgOrOcmd);
}

QPen PDFPainterBase::getCurrentPenImpl() const
{
    return PDFPainterHelper::createPenFromState(getGraphicState(), getEffectiveStrokingAlpha());
}

QBrush PDFPainterBase::getCurrentBrushImpl() const
{
    return PDFPainterHelper::createBrushFromState(getGraphicState(), getEffectiveFillingAlpha());
}

PDFReal PDFPainterBase::getEffectiveStrokingAlpha() const
{
    PDFReal alpha = getGraphicState()->getAlphaStroking();

    auto it = m_transparencyGroupDataStack.crbegin();
    auto itEnd = m_transparencyGroupDataStack.crend();
    for (; it != itEnd; ++it)
    {
        const PDFTransparencyGroupPainterData& transparencyGroup = *it;
        alpha *= transparencyGroup.alphaStroke;

        if (transparencyGroup.group.isolated)
        {
            break;
        }
    }

    return alpha;
}

PDFReal PDFPainterBase::getEffectiveFillingAlpha() const
{
    PDFReal alpha = getGraphicState()->getAlphaFilling();

    auto it = m_transparencyGroupDataStack.crbegin();
    auto itEnd = m_transparencyGroupDataStack.crend();
    for (; it != itEnd; ++it)
    {
        const PDFTransparencyGroupPainterData& transparencyGroup = *it;
        alpha *= transparencyGroup.alphaFill;

        if (transparencyGroup.group.isolated)
        {
            break;
        }
    }

    return alpha;
}

bool PDFPainterBase::canSetBlendMode(BlendMode mode) const
{
    // We will assume, that we can set blend mode, when
    // all other blend modes on transparency stack are normal,
    // or compatible. It should work.

    Q_UNUSED(mode);
    return std::all_of(m_transparencyGroupDataStack.cbegin(), m_transparencyGroupDataStack.cend(), [](const PDFTransparencyGroupPainterData& group) { return group.blendMode == BlendMode::Normal || group.blendMode == BlendMode::Compatible; });
}

void PDFPainterBase::performBeginTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup)
{
    if (order == ProcessOrder::BeforeOperation)
    {
        PDFTransparencyGroupPainterData data;
        data.group = transparencyGroup;
        data.alphaFill = getGraphicState()->getAlphaFilling();
        data.alphaStroke = getGraphicState()->getAlphaStroking();
        data.blendMode = getGraphicState()->getBlendMode();
        m_transparencyGroupDataStack.emplace_back(qMove(data));
    }
}

void PDFPainterBase::performEndTransparencyGroup(ProcessOrder order, const PDFTransparencyGroup& transparencyGroup)
{
    Q_UNUSED(transparencyGroup);

    if (order == ProcessOrder::AfterOperation)
    {
        m_transparencyGroupDataStack.pop_back();
    }
}

PDFPainter::PDFPainter(QPainter* painter,
                       PDFRenderer::Features features,
                       QTransform pagePointToDevicePointMatrix,
                       const PDFPage* page,
                       const PDFDocument* document,
                       const PDFFontCache* fontCache,
                       const PDFICCProfileCache* iccProfileCache,
                       const PDFCMS* cms,
                       const PDFOptionalContentActivity* optionalContentActivity,
                       const PDFMeshQualitySettings& meshQualitySettings) :
    BaseClass(features, page, document, fontCache, iccProfileCache, cms, optionalContentActivity, pagePointToDevicePointMatrix, meshQualitySettings),
    m_painter(painter)
{
    Q_ASSERT(painter);
    Q_ASSERT(pagePointToDevicePointMatrix.isInvertible());

    m_painter->save();

    if (features.testFlag(PDFRenderer::ClipToCropBox))
    {
        QRectF cropBox = page->getCropBox();
        if (cropBox.isValid())
        {
            QPainterPath path;
            path.addPolygon(pagePointToDevicePointMatrix.map(cropBox));

            m_painter->setClipPath(path, Qt::IntersectClip);
        }
    }

    m_painter->setRenderHint(QPainter::SmoothPixmapTransform, features.testFlag(PDFRenderer::SmoothImages));
}

PDFPainter::~PDFPainter()
{
    m_painter->restore();
}

void PDFPainter::performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    Q_ASSERT(stroke || fill);

    // Set antialiasing
    const bool antialiasing = (text && hasFeature(PDFRenderer::TextAntialiasing)) || (!text && hasFeature(PDFRenderer::Antialiasing));
    m_painter->setRenderHint(QPainter::Antialiasing, antialiasing);

    // Jakub Melka: only text is treated as a foreground color, other graphics keep
    // their lightness relationship (see PDFColorConvertor::mixCustomColors). This is
    // the same rule which PDFPrecompiledPage::convertColors uses for the page content,
    // so a content stream is converted the same way, no matter whether it is played
    // from a precompiled page or painted directly by this painter.
    if (stroke)
    {
        m_painter->setPen(m_colorConvertor.isActive() ? m_colorConvertor.convert(getCurrentPen(), false, text) : getCurrentPen());
    }
    else
    {
        m_painter->setPen(Qt::NoPen);
    }

    if (fill)
    {
        m_painter->setBrush(m_colorConvertor.isActive() ? m_colorConvertor.convert(getCurrentBrush(), false, text) : getCurrentBrush());
    }
    else
    {
        m_painter->setBrush(Qt::NoBrush);
    }

    Q_ASSERT(path.fillRule() == fillRule);
    m_painter->drawPath(path);
}

void PDFPainter::performPointPainting(const QPainterPath& path)
{
    performPathPainting(path, true, false, false, path.fillRule());
}

bool PDFPainter::performTextCharacterDrawing(const PDFRealTextDrawInfo& info)
{
    if (!hasFeature(PDFRenderer::RealText))
    {
        return false;
    }

    if (isContentSuppressed())
    {
        return false;
    }

    const PDFFontCache::TextDrawingFontInfo* fontInfo = getFontCache()->getFontForTextDrawing(info.font, this);
    if (!fontInfo || !fontInfo->isUsable)
    {
        return false;
    }

    // QFont::setPointSizeF() would resolve to a local (pre-world-transform) pixel size using
    // the paint device's own logical DPI - but the world transform below already contains its
    // own, independent points-to-device-pixels factor (via pagePointToDevicePointMatrix), so
    // combining the two would apply that DPI scaling twice. QFont::setPixelSize() sets the
    // font size directly in local units, bypassing any DPI conversion - the same way FreeType's
    // glyph outlines (used by path-based painting) are generated directly in fontSize-scaled
    // units. We render at a fixed, large reference pixel size for good rasterization precision,
    // and bake the missing (fontSize / referenceSize) factor into the local transform instead.
    constexpr int referencePixelSize = 1000;
    QFont font = fontInfo->font;
    font.setPixelSize(referencePixelSize);

    m_painter->save();

    // Glyph outlines (used by the path-based painting) are in a y-up local space, while
    // QPainter::drawText's own local glyph space is y-down (baseline at origin, ascenders
    // in the -y direction) - the same axis mismatch handled for images in performImagePainting.
    // We must flip locally, so the result matches the path-based rendering after being mapped
    // by textRenderingMatrix and the current world transform (which already contains the
    // PDF-page-space-to-device-space flip). The sign of fontSize is already carried by
    // textRenderingMatrix (via adjustMatrix's fontFactor), so only its magnitude is used here.
    const qreal fontScale = qAbs(info.fontSize) / referencePixelSize;
    const QTransform localFlipAndScale(fontScale, 0.0, 0.0, -fontScale, 0.0, 0.0);
    m_painter->setWorldTransform(localFlipAndScale * info.textRenderingMatrix * m_painter->worldTransform(), false);
    m_painter->setRenderHint(QPainter::Antialiasing, hasFeature(PDFRenderer::TextAntialiasing));
    m_painter->setFont(font);

    QColor textColor = getCurrentBrush().color();
    if (m_colorConvertor.isActive())
    {
        textColor = m_colorConvertor.convert(textColor, false, true);
    }
    m_painter->setPen(QPen(textColor));
    m_painter->drawText(QPointF(0.0, 0.0), QString(info.character));

    m_painter->restore();
    return true;
}

void PDFPainter::performClipping(const QPainterPath& path, Qt::FillRule fillRule)
{
    Q_ASSERT(path.fillRule() == fillRule);
    m_painter->setClipPath(path, Qt::IntersectClip);
}

void PDFPainter::performImagePainting(const QImage& image)
{
    if (isContentSuppressed())
    {
        // Content is suppressed, do not paint anything
        return;
    }

    m_painter->save();

    QImage adjustedImage = image;

    // Jakub Melka: if the image is being shrunk, then we must downscale it explicitly.
    // The raster paint engines resample from a 2x2 neighbourhood only, so most of the
    // source pixels would never be sampled at all. Bitonal images are downscaled by
    // the ink coverage downscaler, so thin strokes of a scan do not wash out, and they
    // are downscaled even without the feature SmoothImages. The size is computed from
    // the device transform and not from the world transform - the world transform is
    // in the logical pixels, which are not the real pixels of the target on a display
    // with a device pixel ratio above one.
    const QSize downscaledSize = PDFImageScaling::getDownscaledSize(adjustedImage.size(), m_painter->deviceTransform());
    if (!downscaledSize.isEmpty())
    {
        const PDFImageScaling::ImageType imageType = PDFImageScaling::getImageType(adjustedImage);
        if (PDFImageScaling::isDownscalingEnabled(m_painter->device(), imageType, hasFeature(PDFRenderer::SmoothImages)))
        {
            QImage downscaledImage = PDFImageScaling::scaleDown(adjustedImage, downscaledSize, imageType);
            if (!downscaledImage.isNull())
            {
                adjustedImage = qMove(downscaledImage);
            }
        }
    }

    if (m_colorConvertor.isActive())
    {
        // Jakub Melka: convert the image after the eventual downscaling above, so we
        // convert as few pixels as possible.
        adjustedImage = m_colorConvertor.convert(qMove(adjustedImage));
    }

    QTransform imageTransform(1.0 / adjustedImage.width(), 0, 0, 1.0 / adjustedImage.height(), 0, 0);
    QTransform worldTransform = imageTransform * m_painter->worldTransform();

    // Because Qt uses opposite axis direction than PDF, then we must transform the y-axis
    // to the opposite (so the image is then unchanged)
    worldTransform.translate(0, adjustedImage.height());
    worldTransform.scale(1, -1);

    m_painter->setWorldTransform(worldTransform);
    m_painter->setOpacity(m_painter->opacity() * getEffectiveFillingAlpha());
    m_painter->drawImage(0, 0, adjustedImage);

    m_painter->restore();
}

void PDFPainter::performMeshPainting(const PDFMesh& mesh)
{
    m_painter->save();
    m_painter->setWorldTransform(QTransform());

    if (m_colorConvertor.isActive())
    {
        PDFMesh convertedMesh = mesh;
        convertedMesh.convertColors(m_colorConvertor);
        convertedMesh.paint(m_painter, getEffectiveFillingAlpha());
    }
    else
    {
        mesh.paint(m_painter, getEffectiveFillingAlpha());
    }

    m_painter->restore();
}

void PDFPainter::performSaveGraphicState(ProcessOrder order)
{
    if (order == ProcessOrder::AfterOperation)
    {
        m_painter->save();
    }
}

void PDFPainter::performRestoreGraphicState(ProcessOrder order)
{
    if (order == ProcessOrder::BeforeOperation)
    {
        m_painter->restore();
    }
}

void PDFPainter::setWorldMatrix(const QTransform& matrix)
{
    m_painter->setWorldTransform(QTransform(matrix), false);
}

void PDFPainter::setCompositionMode(QPainter::CompositionMode mode)
{
    m_painter->setCompositionMode(mode);
}

PDFPrecompiledPageGenerator::PDFPrecompiledPageGenerator(PDFPrecompiledPage* precompiledPage,
                                                         PDFRenderer::Features features,
                                                         const PDFPage* page,
                                                         const PDFDocument* document,
                                                         const PDFFontCache* fontCache,
                                                         const PDFICCProfileCache* iccProfileCache,
                                                         const PDFCMS* cms,
                                                         const PDFOptionalContentActivity* optionalContentActivity,
                                                         const PDFMeshQualitySettings& meshQualitySettings) :
    BaseClass(features, page, document, fontCache, iccProfileCache, cms, optionalContentActivity, QTransform(), meshQualitySettings),
    m_precompiledPage(precompiledPage)
{
    m_precompiledPage->setPaperColor(cms->getPaperColor());
    m_precompiledPage->getSnapInfo()->addPageMediaBox(page->getRotatedMediaBox());
}

void PDFPrecompiledPageGenerator::performPathPainting(const QPainterPath& path, bool stroke, bool fill, bool text, Qt::FillRule fillRule)
{
    Q_ASSERT(stroke || fill);
    Q_ASSERT(path.fillRule() == fillRule);

    QPen pen = stroke ? getCurrentPen() : QPen(Qt::NoPen);
    QBrush brush = fill ? getCurrentBrush() : QBrush(Qt::NoBrush);
    m_precompiledPage->addPath(qMove(pen), qMove(brush), path, text);
}

void PDFPrecompiledPageGenerator::performPointPainting(const QPainterPath& path)
{
    m_precompiledPage->addPoints(getCurrentPen(), path);
}

void PDFPrecompiledPageGenerator::performClipping(const QPainterPath& path, Qt::FillRule fillRule)
{
    Q_ASSERT(path.fillRule() == fillRule);
    m_precompiledPage->addClip(path);
}

void PDFPrecompiledPageGenerator::performImagePainting(const QImage& image)
{
    if (isContentSuppressed())
    {
        // Content is suppressed, do not paint anything
        return;
    }

    // Add snap info for image to the snapper
    QTransform matrix = getCurrentWorldMatrix();
    PDFSnapInfo* snapInfo = m_precompiledPage->getSnapInfo();
    snapInfo->addImage({
                           matrix.map(QPointF(0.0, 0.0)),
                           matrix.map(QPointF(1.0, 0.0)),
                           matrix.map(QPointF(1.0, 1.0)),
                           matrix.map(QPointF(0.0, 1.0)),
                           matrix.map(QPointF(0.5, 0.5)),
                       }, image);

    const PDFReal alpha = getEffectiveFillingAlpha();
    if (alpha != 1.0)
    {
        // Opacity of the image (transparency groups are approximated by it too) is
        // multiplied into the alpha channel
        QColor opacityColor(Qt::black);
        opacityColor.setAlphaF(qBound(0.0, alpha, 1.0));

        QImage imageWithAlpha = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&imageWithAlpha);
        painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        painter.fillRect(imageWithAlpha.rect(), opacityColor);
        painter.end();

        m_precompiledPage->addImage(qMove(imageWithAlpha));
        return;
    }

    m_precompiledPage->addImage(image);
}

bool PDFPrecompiledPageGenerator::isDeferredImagePaintingSupported() const
{
    return true;
}

void PDFPrecompiledPageGenerator::performDeferredImagePainting(const std::shared_ptr<PDFDeferredImage>& image)
{
    if (isContentSuppressed())
    {
        // Content is suppressed, do not paint anything
        return;
    }

    if (getEffectiveFillingAlpha() != 1.0)
    {
        // Transparency is approximated by the alpha channel of the image, which
        // must be decoded now (it is very rare for the plotted sheets)
        performImagePainting(image->decode(1, this, true));
        return;
    }

    // Add snap info for image to the snapper
    QTransform matrix = getCurrentWorldMatrix();
    PDFSnapInfo* snapInfo = m_precompiledPage->getSnapInfo();
    snapInfo->addImage({
                           matrix.map(QPointF(0.0, 0.0)),
                           matrix.map(QPointF(1.0, 0.0)),
                           matrix.map(QPointF(1.0, 1.0)),
                           matrix.map(QPointF(0.0, 1.0)),
                           matrix.map(QPointF(0.5, 0.5)),
                       }, QImage(), image);

    m_precompiledPage->addDeferredImage(image);
}

void PDFPrecompiledPageGenerator::performMeshPainting(const PDFMesh& mesh)
{
    m_precompiledPage->addMesh(mesh, getEffectiveFillingAlpha());
}

void PDFPrecompiledPageGenerator::performSaveGraphicState(PDFPageContentProcessor::ProcessOrder order)
{
    if (order == ProcessOrder::AfterOperation)
    {
        m_precompiledPage->addSaveGraphicState();
    }
}

void PDFPrecompiledPageGenerator::performRestoreGraphicState(PDFPageContentProcessor::ProcessOrder order)
{
    if (order == ProcessOrder::BeforeOperation)
    {
        m_precompiledPage->addRestoreGraphicState();
    }
}

void PDFPrecompiledPageGenerator::setWorldMatrix(const QTransform& matrix)
{
    m_precompiledPage->addSetWorldMatrix(matrix);
}

void PDFPrecompiledPageGenerator::setCompositionMode(QPainter::CompositionMode mode)
{
    m_precompiledPage->addSetCompositionMode(mode);
}

class PDFPrecompiledPageHelper
{
public:
    PDFPrecompiledPageHelper() = delete;

    /// Returns rectangle in the logical coordinates of the painter (with identity world matrix),
    /// outside of which nothing can be visible, or invalid rectangle, if culling is not possible.
    /// \param painter Painter
    /// \param region Region to be drawn (invalid rectangle means the whole device)
    static QRectF getCullRectangle(QPainter* painter, const QRectF& region);

    /// Returns true, if the path with given bounds can be visible in the cull rectangle
    static bool isPathVisible(const QRectF& bounds, bool isCosmeticPen, PDFReal cosmeticPenWidth, const QTransform& matrix, const QRectF& cullRect);

    /// Creates a copy of the brush, which does not share the data with the original brush
    /// (except gradients and textures)
    static QBrush createIsolatedCopy(const QBrush& brush);

    /// Creates a copy of the pen, which does not share the data with the original pen
    static QPen createIsolatedCopy(const QPen& pen);

    /// Creates a copy of the path, which does not share any data with the original path
    static QPainterPath createIsolatedCopy(const QPainterPath& path);

    /// Returns hash of the elements and of the fill rule of the path
    static size_t getHash(const QPainterPath& path);

    /// Returns true, if the paths have exactly the same elements and fill rule
    /// (QPainterPath::operator== compares the coordinates with a tolerance)
    static bool isSame(const QPainterPath& left, const QPainterPath& right);

    /// Replaces the pen by an equal pen of the lookup, so they share their data.
    /// Pens painted by a gradient or a texture are not shared.
    /// \param pen Pen
    /// \param lookup Lookup of the pens of the page
    /// \param dataCount Number of the pens with own data, increased for a new pen
    static void share(QPen& pen, std::unordered_map<size_t, QPen>& lookup, qint64& dataCount);

    /// Replaces the solid brush by an equal brush of the lookup, so they share their data
    /// \param brush Brush
    /// \param lookup Lookup of the brushes of the page
    /// \param dataCount Number of the brushes with own data, increased for a new brush
    static void share(QBrush& brush, std::unordered_map<size_t, QBrush>& lookup, qint64& dataCount);

    /// Creates a pen for a line of zero width (the thinnest line of the device), whose color
    /// is lighter, if the device is small. Such line is drawn one pixel wide, so a dense
    /// drawing (AutoCAD plots all lines in zero width) becomes a dark blob in a thumbnail.
    /// The line is taken as one pixel wide at 100 % zoom and its color is lighter by the
    /// part of the device pixel covered by it. Lines of other widths are left to the
    /// antialiasing. Returns false, if the pen is drawn as it is.
    /// \param pen Pen of the path
    /// \param pageScale Scale from the page points to the device pixels (the matrix of the
    ///        content is not used, the line is one pixel wide in any user space)
    /// \param thinPen Pen with the lighter color
    static bool createThinLinePen(const QPen& pen, PDFReal pageScale, QPen& thinPen);

    /// Returns the distance of the rectangle from the outline of the polygon path, if the
    /// rectangle lies inside of the path, otherwise a negative number. Only a single subpath
    /// of lines is measured, a path with curves or more subpaths gives a negative number.
    static PDFReal getDistanceInside(const QPainterPath& path, const QRectF& rectangle);

    /// Returns the clip path cut by the rectangle (polygon of the lines of a single subpath),
    /// an empty path, if the path is not such polygon
    static QPainterPath getPolygonInRectangle(const QPainterPath& path, const QRectF& rectangle);

    /// Returns the points of a single subpath of lines (closed), false for other paths
    static bool getPolygon(const QPainterPath& path, QPolygonF& polygon);

    /// Returns the distance of the line segment from the rectangle (zero, if they intersect)
    static PDFReal getDistance(const QLineF& segment, const QRectF& rectangle);

    /// Returns the smallest stretch of a vector by the matrix (zero for a perspective matrix)
    static PDFReal getMinimalScale(const QTransform& matrix);
};

PDFReal PDFPrecompiledPageHelper::getDistance(const QLineF& segment, const QRectF& rectangle)
{
    const QPointF p1 = segment.p1();
    const QPointF p2 = segment.p2();
    if (rectangle.contains(p1) || rectangle.contains(p2))
    {
        return 0.0;
    }

    const std::array<QPointF, 4> corners = { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft() };
    for (size_t i = 0; i < corners.size(); ++i)
    {
        const QLineF edge(corners[i], corners[(i + 1) % corners.size()]);
        if (segment.intersects(edge, nullptr) == QLineF::BoundedIntersection)
        {
            return 0.0;
        }
    }

    auto getPointSegmentDistance = [](const QPointF& point, const QPointF& a, const QPointF& b)
    {
        const QPointF ab = b - a;
        const PDFReal lengthSquared = QPointF::dotProduct(ab, ab);
        PDFReal t = lengthSquared > 0.0 ? QPointF::dotProduct(point - a, ab) / lengthSquared : 0.0;
        t = qBound(0.0, t, 1.0);
        const QPointF difference = point - (a + ab * t);
        return std::hypot(difference.x(), difference.y());
    };

    auto getPointRectangleDistance = [&rectangle](const QPointF& point)
    {
        const PDFReal dx = std::max({ rectangle.left() - point.x(), 0.0, point.x() - rectangle.right() });
        const PDFReal dy = std::max({ rectangle.top() - point.y(), 0.0, point.y() - rectangle.bottom() });
        return std::hypot(dx, dy);
    };

    PDFReal distance = std::min(getPointRectangleDistance(p1), getPointRectangleDistance(p2));
    for (const QPointF& corner : corners)
    {
        distance = std::min(distance, getPointSegmentDistance(corner, p1, p2));
    }
    return distance;
}

bool PDFPrecompiledPageHelper::getPolygon(const QPainterPath& path, QPolygonF& polygon)
{
    const int elementCount = path.elementCount();
    if (elementCount < 3 || !path.elementAt(0).isMoveTo())
    {
        return false;
    }

    polygon.clear();
    polygon.reserve(elementCount + 1);
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (i > 0 && !element.isLineTo())
        {
            return false;
        }
        polygon << QPointF(element.x, element.y);
    }

    // The polygon is closed (the fill of a path closes its subpaths)
    if (polygon.front() != polygon.back())
    {
        polygon << polygon.front();
    }

    return true;
}

QPainterPath PDFPrecompiledPageHelper::getPolygonInRectangle(const QPainterPath& path, const QRectF& rectangle)
{
    QPolygonF polygon;
    if (!rectangle.isValid() || !getPolygon(path, polygon))
    {
        return QPainterPath();
    }

    // Sutherland-Hodgman clipping by the four half planes of the rectangle. The area of
    // the result is the area of the polygon in the rectangle (by any fill rule), parts
    // joined along the edges of the rectangle add only edges without an area.
    polygon.removeLast();
    auto clipByHalfPlane = [&polygon](auto isInside, auto getIntersection)
    {
        QPolygonF result;
        result.reserve(polygon.size() + 4);
        for (qsizetype i = 0; i < polygon.size(); ++i)
        {
            const QPointF& current = polygon[i];
            const QPointF& previous = polygon[(i + polygon.size() - 1) % polygon.size()];
            const bool isCurrentInside = isInside(current);
            const bool isPreviousInside = isInside(previous);
            if (isCurrentInside != isPreviousInside)
            {
                result << getIntersection(previous, current);
            }
            if (isCurrentInside)
            {
                result << current;
            }
        }
        polygon = std::move(result);
    };

    auto intersectX = [](const QPointF& a, const QPointF& b, PDFReal x)
    {
        const PDFReal t = (x - a.x()) / (b.x() - a.x());
        return QPointF(x, a.y() + t * (b.y() - a.y()));
    };
    auto intersectY = [](const QPointF& a, const QPointF& b, PDFReal y)
    {
        const PDFReal t = (y - a.y()) / (b.y() - a.y());
        return QPointF(a.x() + t * (b.x() - a.x()), y);
    };

    const PDFReal left = rectangle.left();
    const PDFReal right = rectangle.right();
    const PDFReal top = rectangle.top();
    const PDFReal bottom = rectangle.bottom();
    clipByHalfPlane([left](const QPointF& point) { return point.x() >= left; }, [&](const QPointF& a, const QPointF& b) { return intersectX(a, b, left); });
    clipByHalfPlane([right](const QPointF& point) { return point.x() <= right; }, [&](const QPointF& a, const QPointF& b) { return intersectX(a, b, right); });
    clipByHalfPlane([top](const QPointF& point) { return point.y() >= top; }, [&](const QPointF& a, const QPointF& b) { return intersectY(a, b, top); });
    clipByHalfPlane([bottom](const QPointF& point) { return point.y() <= bottom; }, [&](const QPointF& a, const QPointF& b) { return intersectY(a, b, bottom); });

    QPainterPath result;
    result.setFillRule(path.fillRule());
    if (polygon.size() < 3)
    {
        // Nothing of the polygon is in the rectangle, an empty clip draws nothing
        result.addRect(QRectF());
        return result;
    }
    result.addPolygon(polygon);
    result.closeSubpath();
    return result;
}

PDFReal PDFPrecompiledPageHelper::getDistanceInside(const QPainterPath& path, const QRectF& rectangle)
{
    QPolygonF polygon;
    if (!rectangle.isValid() || !getPolygon(path, polygon))
    {
        return -1.0;
    }

    // No edge comes near the rectangle, so the rectangle lies in one part of the plane
    // divided by the edges, it is inside, if its center is inside (by the fill rule)
    PDFReal distance = std::numeric_limits<PDFReal>::infinity();
    for (qsizetype i = 0; i + 1 < polygon.size(); ++i)
    {
        distance = std::min(distance, getDistance(QLineF(polygon[i], polygon[i + 1]), rectangle));
        if (distance <= 0.0)
        {
            return -1.0;
        }
    }

    return polygon.containsPoint(rectangle.center(), path.fillRule()) ? distance : -1.0;
}

PDFReal PDFPrecompiledPageHelper::getMinimalScale(const QTransform& matrix)
{
    if (matrix.type() == QTransform::TxProject)
    {
        return 0.0;
    }

    // Smaller singular value of the linear part of the matrix
    const PDFReal sum = matrix.m11() * matrix.m11() + matrix.m12() * matrix.m12() + matrix.m21() * matrix.m21() + matrix.m22() * matrix.m22();
    const PDFReal determinant = std::abs(matrix.m11() * matrix.m22() - matrix.m12() * matrix.m21());
    const PDFReal discriminant = std::max(sum * sum - 4.0 * determinant * determinant, 0.0);
    return std::sqrt(std::max((sum - std::sqrt(discriminant)) * 0.5, 0.0));
}

size_t PDFPrecompiledPageHelper::getHash(const QPainterPath& path)
{
    const int elementCount = path.elementCount();
    size_t hash = qHashMulti(0, elementCount, int(path.fillRule()));
    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        hash = qHashMulti(hash, element.x, element.y, int(element.type));
    }
    return hash;
}

bool PDFPrecompiledPageHelper::isSame(const QPainterPath& left, const QPainterPath& right)
{
    const int elementCount = left.elementCount();
    if (elementCount != right.elementCount() || left.fillRule() != right.fillRule())
    {
        return false;
    }

    for (int i = 0; i < elementCount; ++i)
    {
        const QPainterPath::Element leftElement = left.elementAt(i);
        const QPainterPath::Element rightElement = right.elementAt(i);
        if (leftElement.x != rightElement.x || leftElement.y != rightElement.y || leftElement.type != rightElement.type)
        {
            return false;
        }
    }

    return true;
}

void PDFPrecompiledPageHelper::share(QPen& pen, std::unordered_map<size_t, QPen>& lookup, qint64& dataCount)
{
    if (pen.style() == Qt::NoPen)
    {
        // Pen without the stroke shares the default data
        return;
    }

    const Qt::BrushStyle brushStyle = pen.brush().style();
    if (brushStyle != Qt::SolidPattern && brushStyle != Qt::NoBrush)
    {
        // Pen painted by a gradient or a texture is not shared (its brush is not compared)
        ++dataCount;
        return;
    }

    size_t hash = qHashMulti(0, pen.color().rgba64().operator quint64(), int(pen.color().spec()), pen.widthF(), int(pen.style()), int(pen.capStyle()),
                             int(pen.joinStyle()), pen.miterLimit(), pen.isCosmetic(), pen.dashOffset(), int(brushStyle));
    if (pen.style() == Qt::CustomDashLine)
    {
        const QList<qreal> dashPattern = pen.dashPattern();
        hash = qHashRange(dashPattern.cbegin(), dashPattern.cend(), hash);
    }

    auto it = lookup.find(hash);
    if (it != lookup.end() && it->second == pen)
    {
        pen = it->second;
        return;
    }

    lookup[hash] = pen;
    ++dataCount;
}

void PDFPrecompiledPageHelper::share(QBrush& brush, std::unordered_map<size_t, QBrush>& lookup, qint64& dataCount)
{
    if (brush.style() != Qt::SolidPattern)
    {
        // Empty brush shares the default data, gradients and textures are not shared
        if (brush.style() != Qt::NoBrush)
        {
            ++dataCount;
        }
        return;
    }

    const size_t hash = qHashMulti(0, brush.color().rgba64().operator quint64(), int(brush.color().spec()));
    auto it = lookup.find(hash);
    if (it != lookup.end() && it->second == brush)
    {
        brush = it->second;
        return;
    }

    lookup[hash] = brush;
    ++dataCount;
}

bool PDFPrecompiledPageHelper::createThinLinePen(const QPen& pen, PDFReal pageScale, QPen& thinPen)
{
    // A pen of zero width is cosmetic in Qt
    if (pen.style() == Qt::NoPen || pen.widthF() > 0.0 || pen.brush().style() != Qt::SolidPattern)
    {
        return false;
    }

    // Width of the zero width line - one pixel at 96 dpi (100 % zoom) in points
    constexpr PDFReal ZERO_WIDTH_LINE = 72.0 / 96.0;

    // Lines are never lighter than this, so the sparse drawings stay visible
    constexpr PDFReal MINIMAL_COVERAGE = 0.15;

    const PDFReal deviceWidth = ZERO_WIDTH_LINE * pageScale;

    if (!(deviceWidth < 1.0))
    {
        return false;
    }

    QColor color = pen.color();
    color.setAlphaF(color.alphaF() * qMax(deviceWidth, MINIMAL_COVERAGE));
    thinPen = pen;
    thinPen.setColor(color);
    return true;
}

QRectF PDFPrecompiledPageHelper::getCullRectangle(QPainter* painter, const QRectF& region)
{
    const QPaintDevice* device = painter->device();
    if (!device || painter->worldTransform().type() != QTransform::TxNone)
    {
        return QRectF();
    }

    switch (device->devType())
    {
        case QInternal::Widget:
        case QInternal::Pixmap:
        case QInternal::Image:
        case QInternal::CustomRaster:
            break;

        default:
            return QRectF();
    }

    // Some devices report their size in the logical pixels, others in the physical
    // ones. A larger rectangle never removes a visible item, so we take the larger one.
    const qreal devicePixelRatio = qMax(qreal(1.0), device->devicePixelRatioF());
    QRectF cullRect(0.0, 0.0, device->width() * devicePixelRatio, device->height() * devicePixelRatio);

    if (painter->hasClipping())
    {
        cullRect = cullRect.intersected(painter->clipBoundingRect());
    }

    if (region.isValid())
    {
        cullRect = cullRect.intersected(region);
    }

    if (!cullRect.isValid())
    {
        // Nothing is visible - an empty, but valid rectangle culls everything
        return QRectF(-1.0e9, -1.0e9, 0.5, 0.5);
    }

    // Antialiasing can touch the neighbouring pixels
    return cullRect.adjusted(-2.0, -2.0, 2.0, 2.0);
}

bool PDFPrecompiledPageHelper::isPathVisible(const QRectF& bounds, bool isCosmeticPen, PDFReal cosmeticPenWidth, const QTransform& matrix, const QRectF& cullRect)
{
    if (bounds.isNull())
    {
        // Bounds are unknown, path must be drawn
        return true;
    }

    QRectF deviceBounds = matrix.mapRect(bounds);
    const qreal margin = 1.0 + (isCosmeticPen ? cosmeticPenWidth : 0.0);
    deviceBounds.adjust(-margin, -margin, margin, margin);
    return deviceBounds.intersects(cullRect);
}

QBrush PDFPrecompiledPageHelper::createIsolatedCopy(const QBrush& brush)
{
    switch (brush.style())
    {
        case Qt::NoBrush:
        {
            // All brushes of this style share single global instance, the change
            // of the style gives the copy its own data.
            QBrush copy(Qt::SolidPattern);
            copy.setStyle(Qt::NoBrush);
            return copy;
        }

        case Qt::LinearGradientPattern:
        case Qt::RadialGradientPattern:
        case Qt::ConicalGradientPattern:
        case Qt::TexturePattern:
            // Rare brushes, the data are shared
            return brush;

        default:
        {
            QBrush copy(brush.color(), brush.style());
            if (!brush.transform().isIdentity())
            {
                copy.setTransform(brush.transform());
            }
            return copy;
        }
    }
}

QPen PDFPrecompiledPageHelper::createIsolatedCopy(const QPen& pen)
{
    QPen copy(createIsolatedCopy(pen.brush()), pen.widthF(), pen.style(), pen.capStyle(), pen.joinStyle());
    copy.setMiterLimit(pen.miterLimit());
    copy.setCosmetic(pen.isCosmetic());

    if (pen.style() == Qt::CustomDashLine)
    {
        copy.setDashPattern(pen.dashPattern());
    }

    copy.setDashOffset(pen.dashOffset());
    return copy;
}

QPainterPath PDFPrecompiledPageHelper::createIsolatedCopy(const QPainterPath& path)
{
    // A change of an element detaches the copy - the elements are copied and the copy
    // gets its own private data (including the cached data of the paint engine).
    QPainterPath copy = path;
    if (copy.elementCount() > 0)
    {
        const QPainterPath::Element element = copy.elementAt(0);
        copy.setElementPositionAt(0, element.x, element.y);
    }
    return copy;
}

struct PDFPrecompiledPage::DrawContext
{
    QRectF region; ///< Region of the device to be drawn, invalid rectangle means whole device
    bool isolatePaths = false; ///< Draw copies of the paths, which share no data with the page
    const std::atomic_bool* cancelFlag = nullptr;
};

void PDFPrecompiledPage::PathPaintData::updateBounds()
{
    isCosmeticPen = false;
    cosmeticPenWidth = 0.0;

    if (path.isEmpty())
    {
        // Null rectangle means unknown bounds, empty path is drawn as before
        bounds = QRectF();
        return;
    }

    bounds = path.controlPointRect();

    if (pen.style() != Qt::NoPen)
    {
        const PDFReal penWidth = pen.widthF();
        if (pen.isCosmetic())
        {
            isCosmeticPen = true;
            cosmeticPenWidth = qMax(penWidth, 1.0);
        }
        else
        {
            // Miter joins can reach far from the path, square caps add half of the
            // width diagonally. Both are covered by the generous multiplier.
            const bool isMiterJoin = pen.joinStyle() == Qt::MiterJoin || pen.joinStyle() == Qt::SvgMiterJoin;
            const PDFReal miterFactor = isMiterJoin ? qMax(pen.miterLimit(), 1.0) : 1.0;
            const PDFReal halfWidth = 0.75 * penWidth * miterFactor;
            bounds.adjust(-halfWidth, -halfWidth, halfWidth, halfWidth);
        }
    }

    if (bounds.isNull())
    {
        // A single point (for example a round cap dot of zero length), keep it valid
        bounds.adjust(-0.5, -0.5, 0.5, 0.5);
    }
}

void PDFPrecompiledPage::ClipData::updateBounds()
{
    isRectangle = false;
    contentMargin = -1.0;
    contentCosmeticPenWidth = 0.0;
    reducedClipPath = QPainterPath();
    reducedClipMargin = -1.0;

    if (clipPath.isEmpty())
    {
        bounds = QRectF();
        return;
    }

    bounds = clipPath.controlPointRect();

    // Rectangle is a single subpath of four corners, optionally closed by a fifth
    // point equal to the first one, with each edge horizontal or vertical.
    const int elementCount = clipPath.elementCount();
    if (elementCount == 4 || elementCount == 5)
    {
        std::array<QPointF, 5> points;
        bool isPolygon = clipPath.elementAt(0).isMoveTo();
        for (int i = 0; i < elementCount && isPolygon; ++i)
        {
            const QPainterPath::Element element = clipPath.elementAt(i);
            isPolygon = (i == 0) ? element.isMoveTo() : element.isLineTo();
            points[i] = QPointF(element.x, element.y);
        }

        if (isPolygon && (elementCount == 4 || points[4] == points[0]))
        {
            points[4] = points[0];
            bool isAxisAligned = true;
            for (size_t i = 0; i < 4 && isAxisAligned; ++i)
            {
                const QPointF& a = points[i];
                const QPointF& b = points[i + 1];
                isAxisAligned = qFuzzyCompare(a.x(), b.x()) || qFuzzyCompare(a.y(), b.y());
            }

            // Edges must alternate - a degenerate "rectangle" along a single line is not one
            const bool isAlternating = qFuzzyCompare(points[0].x(), points[1].x()) != qFuzzyCompare(points[1].x(), points[2].x());
            isRectangle = isAxisAligned && isAlternating && bounds.width() > 0.0 && bounds.height() > 0.0;
        }
    }
}

void PDFPrecompiledPage::draw(QPainter* painter,
                              const QRectF& cropBox,
                              const QTransform& pagePointToDevicePointMatrix,
                              PDFRenderer::Features features,
                              PDFReal opacity,
                              PDFScaledImageCache* scaledImageCache) const
{
    // Paths are drawn as copies: the paint engine caches its own form of each drawn path
    // in the data of the path (as much memory as the path itself). Thumbnails of the heavy
    // sheets of Lot B left 480 MB of these caches in the compiled pages, which the cache of
    // the compiled pages did not count. Copies also never write into the data of the page,
    // which can be drawn by other threads at the same time.
    DrawContext context;
    context.isolatePaths = true;
    drawImpl(painter, cropBox, pagePointToDevicePointMatrix, features, opacity, scaledImageCache, context);
}

void PDFPrecompiledPage::drawParallel(QImage* image,
                                      const QRectF& cropBox,
                                      const QTransform& pagePointToDevicePointMatrix,
                                      PDFRenderer::Features features,
                                      PDFReal opacity,
                                      int bandCount,
                                      const std::atomic_bool* cancelFlag) const
{
    Q_ASSERT(image);

    if (image->isNull() || !pagePointToDevicePointMatrix.isInvertible())
    {
        return;
    }

    const int height = image->height();
    bandCount = qBound(1, bandCount, qMax(1, height / 16));
    const qreal devicePixelRatio = image->devicePixelRatio();

    std::vector<int> bands(bandCount, 0);
    std::iota(bands.begin(), bands.end(), 0);

    // Bits are taken here, by the calling thread - a non-const access to the
    // image from the worker threads could detach it.
    uchar* bits = image->bits();
    const qsizetype bytesPerLine = image->bytesPerLine();
    const int width = image->width();
    const QImage::Format format = image->format();

    auto drawBand = [&](int band)
    {
        const int top = height * band / bandCount;
        const int bottom = height * (band + 1) / bandCount;

        // The band image shares the memory of the target image, each band
        // writes only into its own rows.
        QImage bandImage(bits + qsizetype(top) * bytesPerLine, width, bottom - top, bytesPerLine, format);
        bandImage.setDevicePixelRatio(devicePixelRatio);

        const qreal logicalTop = top / devicePixelRatio;
        const QTransform bandMatrix = pagePointToDevicePointMatrix * QTransform::fromTranslate(0.0, -logicalTop);

        DrawContext context;
        context.isolatePaths = true;
        context.cancelFlag = cancelFlag;

        QPainter painter(&bandImage);
        drawImpl(&painter, cropBox, bandMatrix, features, opacity, nullptr, context);
        painter.end();
    };

    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Unknown, bands.begin(), bands.end(), drawBand);
}

void PDFPrecompiledPage::drawImpl(QPainter* painter,
                                  const QRectF& cropBox,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  PDFRenderer::Features features,
                                  PDFReal opacity,
                                  PDFScaledImageCache* scaledImageCache,
                                  const DrawContext& context) const
{
    Q_ASSERT(painter);
    Q_ASSERT(pagePointToDevicePointMatrix.isInvertible());

    painter->save();
    painter->setWorldTransform(QTransform());
    painter->setOpacity(opacity);

    if (features.testFlag(PDFRenderer::ClipToCropBox))
    {
        if (cropBox.isValid())
        {
            const bool isRightAngle = (qFuzzyIsNull(pagePointToDevicePointMatrix.m12()) && qFuzzyIsNull(pagePointToDevicePointMatrix.m21())) ||
                                      (qFuzzyIsNull(pagePointToDevicePointMatrix.m11()) && qFuzzyIsNull(pagePointToDevicePointMatrix.m22()));

            if (pagePointToDevicePointMatrix.type() <= QTransform::TxRotate && isRightAngle)
            {
                // Crop box is a rectangle also on the device. Clip path is converted
                // to the spans of the clip region by the raster engine, and each drawn
                // shape is then intersected with them, which is slow - a rectangle is not.
                painter->setClipRect(pagePointToDevicePointMatrix.mapRect(cropBox), Qt::IntersectClip);
            }
            else
            {
                QPainterPath path;
                path.addPolygon(pagePointToDevicePointMatrix.map(cropBox));
                painter->setClipPath(path, Qt::IntersectClip);
            }
        }
    }

    painter->setRenderHint(QPainter::SmoothPixmapTransform, features.testFlag(PDFRenderer::SmoothImages));

    // The world matrix of the painter is mirrored here, so the paths and the images lying
    // outside of the visible area can be skipped without asking the painter. Each skipped
    // path saves its whole stroking and rasterization, which matters a lot for the large plan
    // sheets with hundreds of thousands of paths viewed at a high zoom. The culling is done
    // only for the raster devices - a pdf writer or a printer gets all the content.
    //
    // The clip paths narrow the visible area further. Plan sets exported from CAD programs
    // often clip each drawn object by the rectangle of its viewport (as a path, not as a
    // rectangle operator). Such clip is skipped, when it contains the whole visible area,
    // and it is set as a rectangle otherwise - a clip path is converted to the spans of
    // the clip region by the raster engine, which is slow, a rectangle is not.
    const QRectF cullRect = PDFPrecompiledPageHelper::getCullRectangle(painter, context.region);
    const bool isCullingEnabled = cullRect.isValid();

    struct CullState
    {
        QTransform matrix;
        QRectF visibleRect; ///< Visible area in device coordinates, null rectangle means nothing is visible
        bool isPainterStateSaved = false; ///< State of the painter has been saved for this graphic state
    };

    CullState cullState;
    cullState.visibleRect = cullRect;
    std::vector<CullState> cullStateStack;
    const QTransform& currentMatrix = cullState.matrix;

    // State of the painter is saved lazily. The pen, the brush and the antialiasing are set
    // for each path, and the world matrix is mirrored here, so a graphic state must be saved
    // by the painter only if it changes the clipping or the composition mode. Plan sheets
    // enclose each object into its own graphic state, and saving of the painter copies its
    // whole state - it is not cheap, and the bands drawn in parallel moreover compete
    // for the reference counters of the data shared by these copies.
    bool isPainterMatrixDirty = false;

    auto updatePainterMatrix = [&]()
    {
        if (isPainterMatrixDirty)
        {
            painter->setWorldTransform(cullState.matrix);
            isPainterMatrixDirty = false;
        }
    };

    auto savePainterState = [&]()
    {
        if (!cullState.isPainterStateSaved && !cullStateStack.empty())
        {
            painter->save();
            cullState.isPainterStateSaved = true;
        }
    };

    // Pens and brushes of the page share their data (and the reference counters) across
    // the paths, so the bands drawn in parallel use their own copies of them.
    const QPen* lastPen = nullptr;
    const QBrush* lastBrush = nullptr;
    QPen isolatedPen;
    QBrush isolatedBrush;

    const bool isThinLineCoverage = features.testFlag(PDFRenderer::ThinLineCoverage);
    const PDFReal pageScale = std::sqrt(std::abs(pagePointToDevicePointMatrix.determinant()));
    QPen thinPen;

    // Process all instructions
    size_t instructionIndex = 0;
    for (const Instruction& instruction : m_instructions)
    {
        if (context.cancelFlag && (++instructionIndex % 1024) == 0 && context.cancelFlag->load(std::memory_order_relaxed))
        {
            // Drawing is cancelled in the middle of the page, states
            // of the painter saved by the page must be restored.
            if (cullState.isPainterStateSaved)
            {
                painter->restore();
            }

            for (const CullState& savedCullState : cullStateStack)
            {
                if (savedCullState.isPainterStateSaved)
                {
                    painter->restore();
                }
            }
            break;
        }

        switch (instruction.type)
        {
            case InstructionType::DrawPath:
            {
                const PathPaintData& data = m_paths[instruction.dataIndex];

                if (isCullingEnabled && !PDFPrecompiledPageHelper::isPathVisible(data.bounds, data.isCosmeticPen, data.cosmeticPenWidth, currentMatrix, cullState.visibleRect))
                {
                    break;
                }

                // Set antialiasing
                const bool antialiasing = (data.isText && features.testFlag(PDFRenderer::TextAntialiasing)) || (!data.isText && features.testFlag(PDFRenderer::Antialiasing));
                updatePainterMatrix();
                painter->setRenderHint(QPainter::Antialiasing, antialiasing);

                if (isThinLineCoverage && antialiasing && !data.isText && PDFPrecompiledPageHelper::createThinLinePen(data.pen, pageScale, thinPen))
                {
                    // Pen of the thin line is a copy of its own
                    painter->setPen(PDFPrecompiledPageHelper::createIsolatedCopy(thinPen));
                    painter->setBrush(context.isolatePaths ? PDFPrecompiledPageHelper::createIsolatedCopy(data.brush) : data.brush);
                    painter->drawPath(context.isolatePaths ? PDFPrecompiledPageHelper::createIsolatedCopy(data.path) : data.path);
                    lastPen = nullptr;
                    lastBrush = nullptr;
                }
                else if (context.isolatePaths)
                {
                    if (!lastPen || !(*lastPen == data.pen))
                    {
                        isolatedPen = PDFPrecompiledPageHelper::createIsolatedCopy(data.pen);
                        lastPen = &data.pen;
                    }

                    if (!lastBrush || !(*lastBrush == data.brush))
                    {
                        isolatedBrush = PDFPrecompiledPageHelper::createIsolatedCopy(data.brush);
                        lastBrush = &data.brush;
                    }

                    painter->setPen(isolatedPen);
                    painter->setBrush(isolatedBrush);
                    painter->drawPath(PDFPrecompiledPageHelper::createIsolatedCopy(data.path));
                }
                else
                {
                    painter->setPen(data.pen);
                    painter->setBrush(data.brush);
                    painter->drawPath(data.path);
                }
                break;
            }

            case InstructionType::DrawImage:
            {
                const ImageData& data = m_images[instruction.dataIndex];

                if (isCullingEnabled && !currentMatrix.mapRect(QRectF(0.0, 0.0, 1.0, 1.0)).adjusted(-1.0, -1.0, 1.0, 1.0).intersects(cullState.visibleRect))
                {
                    break;
                }

                updatePainterMatrix();
                painter->save();

                // Jakub Melka: a precompiled page is independent on the zoom, so the images
                // are stored in it at their full resolution. The raster paint engines resample
                // from a 2x2 neighbourhood only, so we must downscale the image to the target
                // resolution ourselves - otherwise most of the source pixels would never be
                // sampled at all and thin strokes of a bitonal scan would wash out. The
                // downscaled images are memoized in the cache of the caller, because they
                // depend on the zoom and so they cannot become a part of this page. Bitonal
                // images are downscaled even without the feature SmoothImages, but only for
                // a raster target - the redaction replays the page into a pdf writer, which
                // must get the image at its full resolution.
                QImage downscaledImage;
                QImage deferredImage;
                const QImage* image = &data.image;

                if (image->isNull())
                {
                    painter->restore();
                    break;
                }

                if (data.deferredImage)
                {
                    // Jakub Melka: the deferred image is decoded at the size, at which it is
                    // drawn (a vector device gets the full resolution). The preview is used,
                    // if it is large enough, otherwise the image is decoded at a larger scale
                    // and memoized in the cache of the caller.
                    unsigned int scaleDenominator = 1;
                    if (PDFImageScaling::isRasterPaintDevice(painter->device()))
                    {
                        const QTransform& deviceTransform = painter->deviceTransform();
                        const qreal deviceWidth = std::hypot(deviceTransform.m11(), deviceTransform.m12());
                        const qreal deviceHeight = std::hypot(deviceTransform.m21(), deviceTransform.m22());
                        scaleDenominator = data.deferredImage->getScaleDenominator(deviceWidth, deviceHeight);
                    }

                    if (scaleDenominator < data.deferredImage->getPreviewScaleDenominator())
                    {
                        deferredImage = scaledImageCache ? scaledImageCache->getDeferredImage(*data.deferredImage, scaleDenominator)
                                                         : data.deferredImage->getImage(scaleDenominator);

                        if (!deferredImage.isNull())
                        {
                            image = &deferredImage;
                        }
                    }
                }

                if (PDFImageScaling::isDownscalingEnabled(painter->device(), data.imageType, features.testFlag(PDFRenderer::SmoothImages)))
                {
                    const QSize downscaledSize = PDFImageScaling::getDownscaledSize(image->size(), painter->deviceTransform());
                    if (!downscaledSize.isEmpty())
                    {
                        downscaledImage = scaledImageCache ? scaledImageCache->getScaledImage(*image, downscaledSize, data.imageType)
                                                           : PDFImageScaling::scaleDown(*image, downscaledSize, data.imageType);

                        if (!downscaledImage.isNull())
                        {
                            image = &downscaledImage;
                        }
                    }
                }

                QTransform imageTransform(1.0 / image->width(), 0, 0, 1.0 / image->height(), 0, 0);
                QTransform worldTransform = imageTransform * painter->worldTransform();

                // Jakub Melka: Because Qt uses opposite axis direction than PDF, then we must transform the y-axis
                // to the opposite (so the image is then unchanged)
                worldTransform.translate(0, image->height());
                worldTransform.scale(1, -1);

                painter->setWorldTransform(worldTransform);
                painter->drawImage(0, 0, *image);
                painter->restore();
                break;
            }

            case InstructionType::DrawMesh:
            {
                const MeshPaintData& data = m_meshes[instruction.dataIndex];

                if (isCullingEnabled && cullState.visibleRect.isNull())
                {
                    break;
                }

                painter->save();
                painter->setWorldTransform(QTransform(pagePointToDevicePointMatrix));
                data.mesh.paint(painter, data.alpha);
                painter->restore();
                break;
            }

            case InstructionType::Clip:
            {
                const ClipData& clipData = m_clips[instruction.dataIndex];
                const QPainterPath& clipPath = clipData.clipPath;
                const bool isAxisAligned = currentMatrix.type() <= QTransform::TxScale;

                // Plan sheets exported from CAD programs clip each object by the outline of
                // its viewport and the raster engine converts each clip path to the spans
                // of the clip region, which took most of the drawing time of such sheets.
                // When the paths of the graphic state lie inside of the clip farther than
                // two pixels (the antialiased edges of the clip and of the paths), the clip
                // does not change the drawing. Otherwise the clip cut around the paths
                // is set, if it is large enough, it has a much smaller region.
                const QPainterPath* clipPathToSet = &clipPath;
                if (clipData.contentMargin >= 0.0 || clipData.reducedClipMargin >= 0.0)
                {
                    const PDFReal scale = PDFPrecompiledPageHelper::getMinimalScale(currentMatrix);
                    const PDFReal requiredMargin = 2.0 + clipData.contentCosmeticPenWidth;
                    if (scale > 0.0 && clipData.contentMargin * scale >= requiredMargin)
                    {
                        // The state of the painter is still saved (it is cheap without a clip),
                        // so the render hints of the paths do not leak out of the graphic state
                        // (an image drawn without the antialiasing lies differently)
                        savePainterState();
                        break;
                    }
                    if (scale > 0.0 && clipData.reducedClipMargin >= 0.0 && clipData.reducedClipMargin * scale >= requiredMargin)
                    {
                        clipPathToSet = &clipData.reducedClipPath;
                    }
                }

                if (isCullingEnabled)
                {
                    if (cullState.visibleRect.isNull())
                    {
                        // Nothing is visible, so the clip does not matter
                        break;
                    }

                    if (!clipData.bounds.isNull())
                    {
                        const QRectF clipDeviceBounds = currentMatrix.mapRect(clipData.bounds);

                        if (clipData.isRectangle && isAxisAligned && clipDeviceBounds.contains(cullState.visibleRect))
                        {
                            // Clip contains whole visible area, it has no effect
                            break;
                        }

                        cullState.visibleRect = cullState.visibleRect.intersected(clipDeviceBounds.adjusted(-1.0, -1.0, 1.0, 1.0));
                        if (!cullState.visibleRect.isValid())
                        {
                            cullState.visibleRect = QRectF();
                        }
                    }
                }

                updatePainterMatrix();
                savePainterState();

                if (clipData.isRectangle && isAxisAligned)
                {
                    painter->setClipRect(clipData.bounds, Qt::IntersectClip);
                }
                else
                {
                    painter->setClipPath(context.isolatePaths ? PDFPrecompiledPageHelper::createIsolatedCopy(*clipPathToSet) : *clipPathToSet, Qt::IntersectClip);
                }
                break;
            }

            case InstructionType::SaveGraphicState:
            {
                cullStateStack.push_back(cullState);
                cullState.isPainterStateSaved = false;
                break;
            }

            case InstructionType::RestoreGraphicState:
            {
                if (!cullStateStack.empty())
                {
                    if (cullState.isPainterStateSaved)
                    {
                        painter->restore();
                    }

                    cullState = cullStateStack.back();
                    cullStateStack.pop_back();
                    isPainterMatrixDirty = true;
                }
                break;
            }

            case InstructionType::SetWorldMatrix:
            {
                cullState.matrix = QTransform(m_matrices[instruction.dataIndex] * pagePointToDevicePointMatrix);
                isPainterMatrixDirty = true;
                break;
            }

            case InstructionType::SetCompositionMode:
            {
                savePainterState();
                painter->setCompositionMode(m_compositionModes[instruction.dataIndex]);
                break;
            }

            default:
            {
                Q_ASSERT(false);
                break;
            }
        }
    }

    painter->restore();
}

void PDFPrecompiledPage::enumerateVectorPaths(const std::function<void(const QPainterPath&, const QTransform&)>& callback) const
{
    // The world matrix is a part of the graphic state, so it is restored together
    // with it, exactly as in the function draw
    std::stack<QTransform> worldMatrixStack;
    worldMatrixStack.push(QTransform());

    for (const Instruction& instruction : m_instructions)
    {
        switch (instruction.type)
        {
            case InstructionType::DrawPath:
            {
                const PathPaintData& data = m_paths[instruction.dataIndex];
                if (!data.isText && !data.isPoints && !data.path.isEmpty())
                {
                    callback(data.path, worldMatrixStack.top());
                }
                break;
            }

            case InstructionType::SaveGraphicState:
                worldMatrixStack.push(worldMatrixStack.top());
                break;

            case InstructionType::RestoreGraphicState:
                if (worldMatrixStack.size() > 1)
                {
                    worldMatrixStack.pop();
                }
                break;

            case InstructionType::SetWorldMatrix:
                worldMatrixStack.top() = m_matrices[instruction.dataIndex];
                break;

            default:
                break;
        }
    }
}

void PDFPrecompiledPage::redact(QPainterPath redactPath, const QTransform& matrix, QColor color)
{
    if (redactPath.isEmpty())
    {
        // Nothing to be redacted
        return;
    }

    std::stack<QTransform> worldMatrixStack;
    worldMatrixStack.push(matrix);

    if (color.isValid())
    {
        m_instructions.insert(m_instructions.begin(), Instruction(InstructionType::SaveGraphicState, 0));
    }

    // Process all instructions
    for (const Instruction& instruction : m_instructions)
    {
        switch (instruction.type)
        {
            case InstructionType::DrawPath:
            {
                QTransform currentMatrix = worldMatrixStack.top().inverted();
                QPainterPath mappedRedactPath = currentMatrix.map(redactPath);
                PathPaintData& path = m_paths[instruction.dataIndex];
                path.path = PDFPathBoolean::subtract(path.path, mappedRedactPath);
                path.updateBounds();
                break;
            }

            case InstructionType::DrawImage:
            {
                ImageData& data = m_images[instruction.dataIndex];

                if (data.deferredImage)
                {
                    // Redacted image is held at its full resolution
                    data.image = data.getFullResolutionImage();
                    data.deferredImage.reset();
                }

                QImage& image = data.image;

                if (image.isNull())
                {
                    break;
                }

                QTransform imageTransform(1.0 / image.width(), 0, 0, 1.0 / image.height(), 0, 0);
                QTransform worldTransform = imageTransform * QTransform(worldMatrixStack.top());

                // Jakub Melka: Because Qt uses opposite axis direction than PDF, then we must transform the y-axis
                // to the opposite (so the image is then unchanged)
                worldTransform.translate(0, image.height());
                worldTransform.scale(1, -1);

                QPainter painter(&image);
                painter.setWorldTransform(worldTransform.inverted());
                painter.drawPath(redactPath);
                painter.end();
                break;
            }

            case InstructionType::DrawMesh:
                // We do not redact mesh
                break;

            case InstructionType::Clip:
            {
                QTransform currentMatrix = worldMatrixStack.top().inverted();
                QPainterPath mappedRedactPath = currentMatrix.map(redactPath);
                m_clips[instruction.dataIndex].clipPath = PDFPathBoolean::subtract(m_clips[instruction.dataIndex].clipPath, mappedRedactPath);
                m_clips[instruction.dataIndex].updateBounds();
                break;
            }

            case InstructionType::SaveGraphicState:
                worldMatrixStack.push(worldMatrixStack.top());
                break;

            case InstructionType::RestoreGraphicState:
                worldMatrixStack.pop();
                break;

            case InstructionType::SetWorldMatrix:
                worldMatrixStack.top() = m_matrices[instruction.dataIndex];
                break;

            case InstructionType::SetCompositionMode:
                break;

            default:
            {
                Q_ASSERT(false);
                break;
            }
        }
    }

    if (color.isValid())
    {
        addRestoreGraphicState();
        addPath(Qt::NoPen, QBrush(color), matrix.map(redactPath), false);

        // Page is already optimized, lookups filled by addPath are not needed
        m_penLookup = std::unordered_map<size_t, QPen>();
        m_brushLookup = std::unordered_map<size_t, QBrush>();
    }
}

void PDFPrecompiledPage::addPath(QPen pen, QBrush brush, QPainterPath path, bool isText)
{
    PDFPrecompiledPageHelper::share(pen, m_penLookup, m_penDataCount);
    PDFPrecompiledPageHelper::share(brush, m_brushLookup, m_brushDataCount);

    m_instructions.emplace_back(InstructionType::DrawPath, m_paths.size());
    m_paths.emplace_back(qMove(pen), qMove(brush), qMove(path), isText);
}

void PDFPrecompiledPage::addPoints(QPen pen, QPainterPath path)
{
    addPath(qMove(pen), QBrush(Qt::NoBrush), qMove(path), false);
    m_paths.back().isPoints = true;
}

void PDFPrecompiledPage::addClip(QPainterPath path)
{
    const size_t clipIndex = m_clips.size();
    m_instructions.emplace_back(InstructionType::Clip, clipIndex);

    const size_t hash = PDFPrecompiledPageHelper::getHash(path);
    auto it = m_clipLookup.find(hash);
    if (it != m_clipLookup.end() && PDFPrecompiledPageHelper::isSame(m_clips[it->second].clipPath, path))
    {
        // Copy of the clip shares the data of the path, and its bounds are already computed
        ClipData clipData = m_clips[it->second];
        m_clips.emplace_back(qMove(clipData));
        return;
    }

    m_clipLookup[hash] = clipIndex;
    m_clips.emplace_back(qMove(path));
}

void PDFPrecompiledPage::addImage(QImage image)
{
    // Jakub Melka: determine the type of the image here, when the page is being compiled
    // on a worker thread, and not when the page is drawn - determining it can require
    // a scan of all the pixels of the image.
    const PDFImageScaling::ImageType imageType = PDFImageScaling::getImageType(image);

    m_instructions.emplace_back(InstructionType::DrawImage, m_images.size());
    m_images.emplace_back(qMove(image), imageType);
}

void PDFPrecompiledPage::addDeferredImage(PDFDeferredImagePointer image)
{
    ImageData data;
    data.deferredImage = qMove(image);

    m_instructions.emplace_back(InstructionType::DrawImage, m_images.size());
    m_images.emplace_back(qMove(data));
}

void PDFPrecompiledPage::prepareDeferredImages(QList<PDFRenderError>& errors, const PDFOperationControl* operationControl)
{
    std::vector<size_t> indices;
    for (size_t i = 0; i < m_images.size(); ++i)
    {
        if (m_images[i].deferredImage && m_images[i].image.isNull())
        {
            indices.push_back(i);
        }
    }

    if (indices.empty())
    {
        return;
    }

    QMutex errorsMutex;
    auto preparePreview = [&](size_t index)
    {
        if (PDFOperationControl::isOperationCancelled(operationControl))
        {
            return;
        }

        ImageData& data = m_images[index];

        try
        {
            PDFRenderErrorReporterDummy dummyReporter;
            data.image = data.deferredImage->decode(data.deferredImage->getPreviewScaleDenominator(), &dummyReporter, false);
            data.imageType = PDFImageScaling::getImageType(data.image);
        }
        catch (const PDFException& exception)
        {
            data.image = QImage();
            data.deferredImage.reset();

            QMutexLocker lock(&errorsMutex);
            errors.push_back(PDFRenderError(RenderErrorType::Error, exception.getMessage()));
        }
    };

    // Images are decoded in parallel - the decoding of a single image is sequential
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Content, indices.cbegin(), indices.cend(), preparePreview);

    for (size_t index : indices)
    {
        if (m_images[index].image.isNull())
        {
            // Cancelled or failed image is not drawn
            m_images[index].deferredImage.reset();
        }
    }
}

QImage PDFPrecompiledPage::ImageData::getFullResolutionImage() const
{
    if (deferredImage)
    {
        return deferredImage->getImage(1);
    }

    return image;
}

void PDFPrecompiledPage::addMesh(PDFMesh mesh, PDFReal alpha)
{
    m_instructions.emplace_back(InstructionType::DrawMesh, m_meshes.size());
    m_meshes.emplace_back(qMove(mesh), alpha);
}

void PDFPrecompiledPage::addSetWorldMatrix(const QTransform& matrix)
{
    m_instructions.emplace_back(InstructionType::SetWorldMatrix, m_matrices.size());
    m_matrices.push_back(matrix);
}

void PDFPrecompiledPage::addSetCompositionMode(QPainter::CompositionMode compositionMode)
{
    m_instructions.emplace_back(InstructionType::SetCompositionMode, m_compositionModes.size());
    m_compositionModes.push_back(compositionMode);
}

void PDFPrecompiledPage::removeImages()
{
    auto isImage = [](const Instruction& instruction)
    {
        return instruction.type == InstructionType::DrawImage || instruction.type == InstructionType::DrawMesh;
    };

    m_instructions.erase(std::remove_if(m_instructions.begin(), m_instructions.end(), isImage), m_instructions.end());
    m_images.clear();
    m_meshes.clear();
}

void PDFPrecompiledPage::removeText()
{
    auto isText = [this](const Instruction& instruction)
    {
        return instruction.type == InstructionType::DrawPath && m_paths[instruction.dataIndex].isText;
    };

    m_instructions.erase(std::remove_if(m_instructions.begin(), m_instructions.end(), isText), m_instructions.end());
}

void PDFPrecompiledPage::removeLargePaths(PDFReal maximalSize)
{
    auto isSmall = [maximalSize](const QRectF& rect)
    {
        return rect.width() <= maximalSize && rect.height() <= maximalSize;
    };

    // Paths are shared with the copies of the page, which can be drawn by other
    // threads, so the paths are only read (their elements) and new paths are created
    struct PathInfo
    {
        size_t instruction = 0;
        QTransform matrix;
        QRectF rect;
        QPointF firstPoint;
        QPointF lastPoint;
        size_t style = 0;
        size_t parent = 0;
    };

    std::vector<PathInfo> paths;
    std::map<std::tuple<QRgb, PDFReal, int, int, QRgb>, size_t> styles;
    std::vector<QTransform> matrixStack(1, QTransform());
    for (size_t i = 0; i < m_instructions.size(); ++i)
    {
        const Instruction& instruction = m_instructions[i];
        switch (instruction.type)
        {
            case InstructionType::SaveGraphicState:
                matrixStack.push_back(matrixStack.back());
                break;

            case InstructionType::RestoreGraphicState:
                if (matrixStack.size() > 1)
                {
                    matrixStack.pop_back();
                }
                break;

            case InstructionType::SetWorldMatrix:
                matrixStack.back() = m_matrices[instruction.dataIndex];
                break;

            case InstructionType::DrawPath:
            {
                const PathPaintData& pathData = m_paths[instruction.dataIndex];
                const int elementCount = pathData.path.elementCount();
                if (pathData.isText || pathData.bounds.isNull() || elementCount == 0)
                {
                    break;
                }

                PathInfo info;
                info.instruction = i;
                info.matrix = matrixStack.back();
                info.rect = info.matrix.mapRect(pathData.bounds);
                const QPainterPath::Element firstElement = pathData.path.elementAt(0);
                const QPainterPath::Element lastElement = pathData.path.elementAt(elementCount - 1);
                info.firstPoint = info.matrix.map(QPointF(firstElement.x, firstElement.y));
                info.lastPoint = info.matrix.map(QPointF(lastElement.x, lastElement.y));

                const bool isStroked = pathData.pen.style() != Qt::NoPen;
                const bool isFilled = pathData.brush.style() != Qt::NoBrush;
                const auto styleKey = std::make_tuple(isStroked ? pathData.pen.color().rgba() : QRgb(0),
                                                      isStroked ? pathData.pen.widthF() : 0.0,
                                                      isStroked ? int(pathData.pen.style()) : int(Qt::NoPen),
                                                      int(pathData.brush.style()),
                                                      isFilled ? pathData.brush.color().rgba() : QRgb(0));
                info.style = styles.emplace(styleKey, styles.size()).first->second;
                info.parent = paths.size();
                paths.push_back(info);
                break;
            }

            default:
                break;
        }
    }

    // Lines and curves are often drawn as chains of short paths (each segment
    // of a polyline or of a curve is a separate path, in any order and direction).
    // Paths of the same style, whose ends meet, are joined, and a chain larger
    // than the size is removed as a whole.
    auto findRoot = [&paths](size_t index)
    {
        while (paths[index].parent != index)
        {
            paths[index].parent = paths[paths[index].parent].parent;
            index = paths[index].parent;
        }
        return index;
    };

    constexpr PDFReal chainTolerance = 0.05;
    constexpr PDFReal cellSize = 2.0 * chainTolerance;
    std::unordered_map<quint64, std::vector<std::pair<size_t, QPointF>>> cells;
    auto getCellKey = [](size_t style, qint64 cellX, qint64 cellY)
    {
        constexpr qint64 offset = qint64(1) << 20;
        constexpr qint64 mask = (qint64(1) << 21) - 1;
        return (quint64(style) << 42) ^ (quint64((cellX + offset) & mask) << 21) ^ quint64((cellY + offset) & mask);
    };

    for (size_t i = 0; i < paths.size(); ++i)
    {
        if (!isSmall(paths[i].rect))
        {
            continue;
        }

        for (const QPointF& point : { paths[i].firstPoint, paths[i].lastPoint })
        {
            const qint64 cellX = qFloor(point.x() / cellSize);
            const qint64 cellY = qFloor(point.y() / cellSize);
            for (qint64 dy = -1; dy <= 1; ++dy)
            {
                for (qint64 dx = -1; dx <= 1; ++dx)
                {
                    auto it = cells.find(getCellKey(paths[i].style, cellX + dx, cellY + dy));
                    if (it == cells.cend())
                    {
                        continue;
                    }

                    for (const auto& endPoint : it->second)
                    {
                        if (std::abs(endPoint.second.x() - point.x()) <= chainTolerance && std::abs(endPoint.second.y() - point.y()) <= chainTolerance)
                        {
                            paths[findRoot(endPoint.first)].parent = findRoot(i);
                        }
                    }
                }
            }
            cells[getCellKey(paths[i].style, cellX, cellY)].emplace_back(i, point);
        }
    }

    std::vector<QRectF> chainRects(paths.size());
    std::vector<size_t> chainSizes(paths.size(), 0);
    for (size_t i = 0; i < paths.size(); ++i)
    {
        const size_t root = findRoot(i);
        chainRects[root] = chainRects[root].isNull() ? paths[i].rect : chainRects[root].united(paths[i].rect);
        ++chainSizes[root];
    }

    std::vector<bool> isRemoved(m_instructions.size(), false);
    for (size_t pathIndex = 0; pathIndex < paths.size(); ++pathIndex)
    {
        const PathInfo& info = paths[pathIndex];
        const size_t root = findRoot(pathIndex);
        if (isSmall(info.rect))
        {
            isRemoved[info.instruction] = chainSizes[root] > 1 && !isSmall(chainRects[root]);
            continue;
        }

        // Subpaths of a large path with their bounds in the page coordinates
        const Instruction& instruction = m_instructions[info.instruction];
        const PathPaintData& pathData = m_paths[instruction.dataIndex];
        const QTransform& matrix = info.matrix;
        const QPainterPath& path = pathData.path;
        std::vector<std::pair<int, int>> subpaths;
        std::vector<QRectF> subpathRects;
        const int elementCount = path.elementCount();
        for (int elementIndex = 0; elementIndex < elementCount; ++elementIndex)
        {
            const QPainterPath::Element element = path.elementAt(elementIndex);
            if (element.isMoveTo() || subpaths.empty())
            {
                subpaths.emplace_back(elementIndex, elementIndex + 1);
                subpathRects.emplace_back(matrix.map(QPointF(element.x, element.y)), QSizeF(0.0, 0.0));
            }
            else
            {
                subpaths.back().second = elementIndex + 1;
                const QPointF point = matrix.map(QPointF(element.x, element.y));
                QRectF& rect = subpathRects.back();
                rect.setLeft(qMin(rect.left(), point.x()));
                rect.setRight(qMax(rect.right(), point.x()));
                rect.setTop(qMin(rect.top(), point.y()));
                rect.setBottom(qMax(rect.bottom(), point.y()));
            }
        }

        const bool isFilled = pathData.brush.style() != Qt::NoBrush;
        std::vector<QRectF> removedRects;
        for (const QRectF& rect : subpathRects)
        {
            if (!isSmall(rect))
            {
                removedRects.push_back(rect);
            }
        }

        QPainterPath smallPath;
        smallPath.setFillRule(path.fillRule());
        for (size_t subpathIndex = 0; subpathIndex < subpaths.size(); ++subpathIndex)
        {
            const QRectF& rect = subpathRects[subpathIndex];
            if (!isSmall(rect) ||
                (isFilled && std::any_of(removedRects.cbegin(), removedRects.cend(), [&rect](const QRectF& removedRect) { return removedRect.contains(rect); })))
            {
                continue;
            }

            appendSubpath(smallPath, path, subpaths[subpathIndex].first, subpaths[subpathIndex].second);
        }

        if (smallPath.isEmpty())
        {
            isRemoved[info.instruction] = true;
        }
        else
        {
            PathPaintData smallPathData(pathData.pen, pathData.brush, std::move(smallPath), pathData.isText);
            smallPathData.isPoints = pathData.isPoints;
            m_paths[instruction.dataIndex] = std::move(smallPathData);
        }
    }

    size_t keptCount = 0;
    for (size_t i = 0; i < m_instructions.size(); ++i)
    {
        if (!isRemoved[i])
        {
            m_instructions[keptCount++] = m_instructions[i];
        }
    }
    m_instructions.resize(keptCount);
}

QPainterPath PDFPrecompiledPage::getSubpathsIntersecting(const QPainterPath& path, const QTransform& matrix, PDFReal margin, const std::vector<QRectF>& rectangles)
{
    const int elementCount = path.elementCount();
    QPainterPath keptPath;
    keptPath.setFillRule(path.fillRule());

    int subpathStart = 0;
    while (subpathStart < elementCount)
    {
        int subpathEnd = subpathStart + 1;
        while (subpathEnd < elementCount && !path.elementAt(subpathEnd).isMoveTo())
        {
            ++subpathEnd;
        }

        const QPainterPath::Element firstElement = path.elementAt(subpathStart);
        const QPointF firstPoint = matrix.map(QPointF(firstElement.x, firstElement.y));
        PDFReal left = firstPoint.x();
        PDFReal right = firstPoint.x();
        PDFReal top = firstPoint.y();
        PDFReal bottom = firstPoint.y();
        for (int elementIndex = subpathStart + 1; elementIndex < subpathEnd; ++elementIndex)
        {
            const QPainterPath::Element element = path.elementAt(elementIndex);
            const QPointF point = matrix.map(QPointF(element.x, element.y));
            left = qMin(left, point.x());
            right = qMax(right, point.x());
            top = qMin(top, point.y());
            bottom = qMax(bottom, point.y());
        }
        const QRectF subpathRect(QPointF(left - margin, top - margin), QPointF(right + margin, bottom + margin));

        if (std::any_of(rectangles.cbegin(), rectangles.cend(), [&subpathRect](const QRectF& rectangle) { return rectangle.intersects(subpathRect); }))
        {
            appendSubpath(keptPath, path, subpathStart, subpathEnd);
        }
        subpathStart = subpathEnd;
    }

    return keptPath;
}

void PDFPrecompiledPage::removePathsOutside(const std::vector<QRectF>& rectangles)
{
    // A path with many subpaths over the page (a traced photo, letters of a sheet
    // printed as one path, clipping paths of them) keeps only its subpaths in the rectangles
    constexpr int MinimalSplitElementCount = 64;
    constexpr int MaximalClipElementCount = 1024;

    auto isInside = [&rectangles](const QRectF& rect) { return std::any_of(rectangles.cbegin(), rectangles.cend(), [&rect](const QRectF& rectangle) { return rectangle.contains(rect); }); };
    auto isIntersecting = [&rectangles](const QRectF& rect) { return std::any_of(rectangles.cbegin(), rectangles.cend(), [&rect](const QRectF& rectangle) { return rectangle.intersects(rect); }); };

    std::vector<QTransform> matrixStack(1, QTransform());
    size_t keptCount = 0;
    for (size_t i = 0; i < m_instructions.size(); ++i)
    {
        const Instruction& instruction = m_instructions[i];
        bool isRemoved = false;
        switch (instruction.type)
        {
            case InstructionType::SaveGraphicState:
                matrixStack.push_back(matrixStack.back());
                break;

            case InstructionType::RestoreGraphicState:
                if (matrixStack.size() > 1)
                {
                    matrixStack.pop_back();
                }
                break;

            case InstructionType::SetWorldMatrix:
                matrixStack.back() = m_matrices[instruction.dataIndex];
                break;

            case InstructionType::DrawPath:
            {
                const PathPaintData& pathData = m_paths[instruction.dataIndex];
                if (pathData.isText || pathData.bounds.isNull())
                {
                    break;
                }

                // The width of the pen is added, so the strokes along the edges stay
                const PDFReal penWidth = pathData.pen.style() != Qt::NoPen ? pathData.pen.widthF() : 0.0;
                const QTransform& matrix = matrixStack.back();
                const QRectF rect = matrix.mapRect(pathData.bounds.adjusted(-penWidth, -penWidth, penWidth, penWidth));
                isRemoved = !isIntersecting(rect);
                if (!isRemoved && pathData.path.elementCount() >= MinimalSplitElementCount && !isInside(rect))
                {
                    QPainterPath keptPath = getSubpathsIntersecting(pathData.path, matrix, penWidth * qMax(1.0, std::sqrt(std::abs(matrix.determinant()))), rectangles);
                    if (keptPath.isEmpty())
                    {
                        isRemoved = true;
                    }
                    else if (keptPath.elementCount() < pathData.path.elementCount())
                    {
                        PathPaintData keptPathData(pathData.pen, pathData.brush, std::move(keptPath), pathData.isText);
                        keptPathData.isPoints = pathData.isPoints;
                        m_paths[instruction.dataIndex] = std::move(keptPathData);
                    }
                }
                break;
            }

            case InstructionType::Clip:
            {
                // The clipping region outside of the rectangles does not matter, the subpaths
                // outside of them do not change the region inside of them (any fill rule)
                ClipData& clipData = m_clips[instruction.dataIndex];
                if (clipData.clipPath.elementCount() >= MinimalSplitElementCount)
                {
                    const QTransform& matrix = matrixStack.back();
                    if (!isInside(matrix.mapRect(clipData.clipPath.boundingRect())))
                    {
                        QPainterPath keptPath = getSubpathsIntersecting(clipData.clipPath, matrix, 0.0, rectangles);
                        if (keptPath.isEmpty())
                        {
                            // Nothing is drawn in the rectangles through this clip
                            keptPath.addRect(QRectF());
                        }
                        else if (keptPath.elementCount() > MaximalClipElementCount)
                        {
                            // Clipping by a path of thousands of points takes long, its bounds
                            // are used (the part is drawn for an analysis, not for a display)
                            const QRectF bounds = keptPath.boundingRect();
                            keptPath = QPainterPath();
                            keptPath.addRect(bounds);
                        }
                        clipData = ClipData(std::move(keptPath));
                    }
                }
                break;
            }

            default:
                break;
        }

        if (!isRemoved)
        {
            m_instructions[keptCount++] = instruction;
        }
    }
    m_instructions.resize(keptCount);
}

void PDFPrecompiledPage::removePathsOfOtherColors(const QColor& color, int tolerance)
{
    auto isColorKept = [&color, tolerance](const QBrush& brush)
    {
        if (brush.style() != Qt::SolidPattern)
        {
            // Color of a pattern or of a gradient is not known
            return true;
        }

        const QColor brushColor = brush.color();
        return std::max({ std::abs(brushColor.red() - color.red()), std::abs(brushColor.green() - color.green()), std::abs(brushColor.blue() - color.blue()) }) <= tolerance;
    };

    auto isRemoved = [&](const Instruction& instruction)
    {
        if (instruction.type != InstructionType::DrawPath)
        {
            return false;
        }

        const PathPaintData& pathData = m_paths[instruction.dataIndex];
        const bool isStroked = pathData.pen.style() != Qt::NoPen;
        const bool isFilled = pathData.brush.style() != Qt::NoBrush;
        return !(isStroked && isColorKept(pathData.pen.brush())) && !(isFilled && isColorKept(pathData.brush));
    };

    m_instructions.erase(std::remove_if(m_instructions.begin(), m_instructions.end(), isRemoved), m_instructions.end());
}

PDFPrecompiledPage::VectorPaths PDFPrecompiledPage::getVectorPaths() const
{
    VectorPaths paths;
    std::vector<QTransform> matrixStack(1, QTransform());
    for (const Instruction& instruction : m_instructions)
    {
        switch (instruction.type)
        {
            case InstructionType::SaveGraphicState:
                matrixStack.push_back(matrixStack.back());
                break;

            case InstructionType::RestoreGraphicState:
                if (matrixStack.size() > 1)
                {
                    matrixStack.pop_back();
                }
                break;

            case InstructionType::SetWorldMatrix:
                matrixStack.back() = m_matrices[instruction.dataIndex];
                break;

            case InstructionType::DrawPath:
            {
                // The paths are shared with the copies of the page drawn by other
                // threads, so only their elements are read
                const PathPaintData& pathData = m_paths[instruction.dataIndex];
                if (pathData.isText || pathData.isPoints)
                {
                    break;
                }

                VectorShapeStyle style;
                if (pathData.pen.style() != Qt::NoPen)
                {
                    style.penColor = pathData.pen.color().rgba();
                    style.penWidth = pathData.pen.widthF();
                    style.penStyle = int(pathData.pen.style());
                }
                if (pathData.brush.style() != Qt::NoBrush)
                {
                    style.brushColor = pathData.brush.color().rgba();
                    style.brushStyle = int(pathData.brush.style());
                }

                const QTransform& matrix = matrixStack.back();
                const int elementCount = pathData.path.elementCount();
                size_t subpathIndex = 0;
                for (int begin = 0; begin < elementCount; ++subpathIndex)
                {
                    int end = begin + 1;
                    while (end < elementCount && !pathData.path.elementAt(end).isMoveTo())
                    {
                        ++end;
                    }

                    VectorPath path;
                    path.style = style;
                    path.subpath = std::make_pair(instruction.dataIndex, subpathIndex);
                    path.points.reserve(end - begin);
                    for (int i = begin; i < end; ++i)
                    {
                        const QPainterPath::Element element = pathData.path.elementAt(i);
                        path.points.push_back(matrix.map(QPointF(element.x, element.y)));
                    }
                    paths.push_back(std::move(path));
                    begin = end;
                }
                break;
            }

            default:
                break;
        }
    }
    return paths;
}

PDFPrecompiledPage::VectorShapes PDFPrecompiledPage::getVectorShapes(PDFReal maximalSize) const
{
    /// Subpath not larger than the maximal size
    struct Subpath
    {
        std::vector<QPointF> points;
        size_t style = 0;
        std::pair<size_t, size_t> subpath;
        size_t parent = 0;
    };

    auto getRect = [](const std::vector<QPointF>& points)
    {
        PDFReal left = points.front().x();
        PDFReal right = left;
        PDFReal top = points.front().y();
        PDFReal bottom = top;
        for (const QPointF& point : points)
        {
            left = qMin(left, point.x());
            right = qMax(right, point.x());
            top = qMin(top, point.y());
            bottom = qMax(bottom, point.y());
        }
        return QRectF(QPointF(left, top), QPointF(right, bottom));
    };
    auto isSmall = [maximalSize](const QRectF& rect) { return rect.width() <= maximalSize && rect.height() <= maximalSize; };

    std::vector<Subpath> subpaths;
    std::map<VectorShapeStyle, size_t> styleIndices;
    std::vector<VectorShapeStyle> styles;
    for (VectorPath& path : getVectorPaths())
    {
        const QRectF rect = getRect(path.points);
        if (path.points.size() < 2 || !isSmall(rect))
        {
            continue;
        }

        const auto [styleIt, isNewStyle] = styleIndices.emplace(path.style, styles.size());
        if (isNewStyle)
        {
            styles.push_back(path.style);
        }
        subpaths.push_back({ std::move(path.points), styleIt->second, path.subpath, subpaths.size() });
    }

    auto findRoot = [&subpaths](size_t index)
    {
        while (subpaths[index].parent != index)
        {
            subpaths[index].parent = subpaths[subpaths[index].parent].parent;
            index = subpaths[index].parent;
        }
        return index;
    };

    // Subpaths of the same style, whose ends meet, are joined
    constexpr PDFReal endTolerance = 0.05;
    constexpr PDFReal cellSize = 2.0 * endTolerance;
    std::unordered_map<quint64, std::vector<std::pair<size_t, QPointF>>> cells;
    auto getCellKey = [](size_t style, qint64 cellX, qint64 cellY)
    {
        constexpr qint64 offset = qint64(1) << 20;
        constexpr qint64 mask = (qint64(1) << 21) - 1;
        return (quint64(style) << 42) ^ (quint64((cellX + offset) & mask) << 21) ^ quint64((cellY + offset) & mask);
    };
    for (size_t i = 0; i < subpaths.size(); ++i)
    {
        for (const QPointF& point : { subpaths[i].points.front(), subpaths[i].points.back() })
        {
            const qint64 cellX = qint64(std::floor(point.x() / cellSize));
            const qint64 cellY = qint64(std::floor(point.y() / cellSize));
            for (qint64 y = cellY - 1; y <= cellY + 1; ++y)
            {
                for (qint64 x = cellX - 1; x <= cellX + 1; ++x)
                {
                    auto it = cells.find(getCellKey(subpaths[i].style, x, y));
                    if (it == cells.cend())
                    {
                        continue;
                    }

                    for (const auto& [index, end] : it->second)
                    {
                        if (subpaths[index].style == subpaths[i].style && std::abs(end.x() - point.x()) <= endTolerance && std::abs(end.y() - point.y()) <= endTolerance)
                        {
                            subpaths[findRoot(index)].parent = findRoot(i);
                        }
                    }
                }
            }
            cells[getCellKey(subpaths[i].style, cellX, cellY)].emplace_back(i, point);
        }
    }
    cells.clear();

    // Properties of the shape from its lines
    auto addSubpath = [](VectorShape& shape, const std::vector<QPointF>& points)
    {
        // The center is weighted by the length of the lines, so it does not depend on
        // the number of the points nor on the rotation
        for (size_t i = 1; i < points.size(); ++i)
        {
            const PDFReal length = QLineF(points[i - 1], points[i]).length();
            shape.center += (points[i - 1] + points[i]) * (0.5 * length);
            shape.length += length;
        }
        shape.points.insert(shape.points.end(), points.cbegin(), points.cend());
    };
    auto finishShape = [](VectorShape& shape)
    {
        shape.center = shape.length > 0.0 ? shape.center / shape.length : shape.points.front();

        QPointF farthestPoint = shape.center;
        for (const QPointF& point : shape.points)
        {
            const PDFReal distance = QLineF(shape.center, point).length();
            if (distance > shape.radius)
            {
                shape.radius = distance;
                farthestPoint = point;
            }
        }

        const QPointF direction = shape.radius > 0.0 ? (farthestPoint - shape.center) / shape.radius : QPointF(1.0, 0.0);
        shape.isLine = std::all_of(shape.points.cbegin(), shape.points.cend(), [&](const QPointF& point)
        {
            const QPointF difference = point - shape.center;
            return std::abs(difference.x() * direction.y() - difference.y() * direction.x()) <= 0.1 * shape.radius;
        });
    };

    VectorShapes shapes;
    std::vector<size_t> shapeIndices(subpaths.size(), std::numeric_limits<size_t>::max());
    for (size_t i = 0; i < subpaths.size(); ++i)
    {
        size_t& shapeIndex = shapeIndices[findRoot(i)];
        if (shapeIndex == std::numeric_limits<size_t>::max())
        {
            shapeIndex = shapes.size();
            shapes.emplace_back();
            shapes.back().style = styles[subpaths[i].style];
        }
        addSubpath(shapes[shapeIndex], subpaths[i].points);
        shapes[shapeIndex].subpaths.push_back(subpaths[i].subpath);
    }
    subpaths.clear();

    shapes.erase(std::remove_if(shapes.begin(), shapes.end(), [&](const VectorShape& shape) { return !isSmall(getRect(shape.points)); }), shapes.end());
    for (VectorShape& shape : shapes)
    {
        finishShape(shape);
    }

    // Two lines crossing in their centers are a cross. Lines are searched by their
    // centers in the order of the horizontal position.
    std::vector<size_t> lines;
    for (size_t i = 0; i < shapes.size(); ++i)
    {
        if (shapes[i].isLine && shapes[i].radius > 0.0)
        {
            lines.push_back(i);
        }
    }
    auto getDirection = [](const VectorShape& shape)
    {
        // The line can return to its first point
        QPointF direction;
        for (const QPointF& point : shape.points)
        {
            const QPointF difference = point - shape.center;
            if (QPointF::dotProduct(difference, difference) > QPointF::dotProduct(direction, direction))
            {
                direction = difference;
            }
        }
        return direction;
    };
    std::sort(lines.begin(), lines.end(), [&shapes](size_t l, size_t r) { return shapes[l].center.x() < shapes[r].center.x(); });

    std::vector<bool> isMerged(shapes.size(), false);
    for (size_t a = 0; a < lines.size(); ++a)
    {
        VectorShape& line = shapes[lines[a]];
        const PDFReal tolerance = 0.2 * line.radius;
        for (size_t b = a + 1; b < lines.size() && !isMerged[lines[a]]; ++b)
        {
            const VectorShape& other = shapes[lines[b]];
            if (other.center.x() - line.center.x() > tolerance)
            {
                break;
            }

            if (isMerged[lines[b]] || std::abs(other.center.y() - line.center.y()) > tolerance || other.style != line.style ||
                other.radius < 0.5 * line.radius || other.radius > 2.0 * line.radius)
            {
                continue;
            }

            const QPointF lineDirection = getDirection(line);
            const QPointF otherDirection = getDirection(other);
            const PDFReal lengths = line.radius * other.radius;
            if (lengths > 0.0 && std::abs(lineDirection.x() * otherDirection.y() - lineDirection.y() * otherDirection.x()) >= 0.5 * lengths)
            {
                VectorShape cross;
                cross.style = line.style;
                cross.isCross = true;
                cross.points = line.points;
                cross.points.insert(cross.points.end(), other.points.cbegin(), other.points.cend());
                cross.center = 0.5 * (line.center + other.center);
                cross.length = line.length + other.length;
                cross.radius = qMax(line.radius, other.radius);
                cross.subpaths = line.subpaths;
                cross.subpaths.insert(cross.subpaths.end(), other.subpaths.cbegin(), other.subpaths.cend());
                line = std::move(cross);
                isMerged[lines[b]] = true;
                break;
            }
        }
    }

    size_t keptCount = 0;
    for (size_t i = 0; i < shapes.size(); ++i)
    {
        if (!isMerged[i])
        {
            if (keptCount != i)
            {
                shapes[keptCount] = std::move(shapes[i]);
            }
            ++keptCount;
        }
    }
    shapes.resize(keptCount);
    return shapes;
}

void PDFPrecompiledPage::removeVectorShapes(const VectorShapes& shapes)
{
    std::map<size_t, std::set<size_t>> removedSubpaths;
    for (const VectorShape& shape : shapes)
    {
        for (const auto& [pathIndex, subpathIndex] : shape.subpaths)
        {
            removedSubpaths[pathIndex].insert(subpathIndex);
        }
    }

    // Paths are shared with the copies of the page, so new paths are created
    std::set<size_t> emptyPaths;
    for (const auto& [pathIndex, subpathIndices] : removedSubpaths)
    {
        const PathPaintData& pathData = m_paths[pathIndex];
        const int elementCount = pathData.path.elementCount();
        QPainterPath keptPath;
        keptPath.setFillRule(pathData.path.fillRule());
        size_t subpathIndex = 0;
        for (int begin = 0; begin < elementCount; ++subpathIndex)
        {
            int end = begin + 1;
            while (end < elementCount && !pathData.path.elementAt(end).isMoveTo())
            {
                ++end;
            }

            if (!subpathIndices.count(subpathIndex))
            {
                appendSubpath(keptPath, pathData.path, begin, end);
            }
            begin = end;
        }

        if (keptPath.isEmpty())
        {
            emptyPaths.insert(pathIndex);
        }
        else
        {
            PathPaintData keptPathData(pathData.pen, pathData.brush, std::move(keptPath), pathData.isText);
            keptPathData.isPoints = pathData.isPoints;
            m_paths[pathIndex] = std::move(keptPathData);
        }
    }

    auto isRemoved = [&emptyPaths](const Instruction& instruction) { return instruction.type == InstructionType::DrawPath && emptyPaths.count(instruction.dataIndex) > 0; };
    m_instructions.erase(std::remove_if(m_instructions.begin(), m_instructions.end(), isRemoved), m_instructions.end());
}

void PDFPrecompiledPage::appendSubpath(QPainterPath& target, const QPainterPath& path, int begin, int end)
{
    for (int i = begin; i < end; ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (i == begin)
        {
            target.moveTo(element.x, element.y);
        }
        else if (element.isCurveTo() && i + 2 < end)
        {
            const QPainterPath::Element control2 = path.elementAt(i + 1);
            const QPainterPath::Element endPoint = path.elementAt(i + 2);
            target.cubicTo(element.x, element.y, control2.x, control2.y, endPoint.x, endPoint.y);
            i += 2;
        }
        else
        {
            target.lineTo(element.x, element.y);
        }
    }
}

void PDFPrecompiledPage::computeClipContentMargins()
{
    // Clip of a graphic state clips the paths following it until the graphic state is
    // restored. Its margin is computed, when it clips only paths (no images, meshes and
    // no changes of the matrix, so the paths are in the coordinates of the clip).
    struct ClippedContent
    {
        size_t clipIndex = 0;
        size_t depth = 0;
        QRectF bounds;
        PDFReal cosmeticPenWidth = 0.0;
        bool hasBounds = false;
        bool isMeasurable = true;
    };

    std::vector<ClippedContent> contents;
    size_t depth = 0;

    auto setNotMeasurable = [&contents]()
    {
        for (ClippedContent& content : contents)
        {
            content.isMeasurable = false;
        }
    };

    auto finish = [this](const ClippedContent& content)
    {
        ClipData& clipData = m_clips[content.clipIndex];
        if (!content.isMeasurable)
        {
            return;
        }

        if (!content.hasBounds)
        {
            // Nothing is drawn through the clip
            clipData.contentMargin = std::numeric_limits<PDFReal>::max();
            clipData.contentCosmeticPenWidth = 0.0;
            return;
        }

        const PDFReal margin = PDFPrecompiledPageHelper::getDistanceInside(clipData.clipPath, content.bounds);
        clipData.contentCosmeticPenWidth = content.cosmeticPenWidth;
        clipData.contentMargin = margin;

        // Paths cross the outline of the clip or they are close to it, the clip is cut by
        // the bounds of the paths enlarged by a margin (2 % of the size of the clip), it is
        // used, when the margin is at least two pixels
        const PDFReal reducedMargin = 0.02 * std::max(clipData.bounds.width(), clipData.bounds.height());
        const QRectF reducedRectangle = content.bounds.adjusted(-reducedMargin, -reducedMargin, reducedMargin, reducedMargin);
        if (margin < reducedMargin && reducedMargin > 0.0 && !reducedRectangle.contains(clipData.bounds))
        {
            QPainterPath reducedClipPath = PDFPrecompiledPageHelper::getPolygonInRectangle(clipData.clipPath, reducedRectangle);
            if (!reducedClipPath.isEmpty())
            {
                clipData.reducedClipPath = std::move(reducedClipPath);
                clipData.reducedClipMargin = reducedMargin;
            }
        }
    };

    for (const Instruction& instruction : m_instructions)
    {
        switch (instruction.type)
        {
            case InstructionType::DrawPath:
            {
                const PathPaintData& data = m_paths[instruction.dataIndex];
                if (data.bounds.isNull())
                {
                    setNotMeasurable();
                    break;
                }

                for (ClippedContent& content : contents)
                {
                    content.bounds = content.hasBounds ? content.bounds.united(data.bounds) : data.bounds;
                    content.hasBounds = true;
                    if (data.isCosmeticPen)
                    {
                        content.cosmeticPenWidth = std::max(content.cosmeticPenWidth, data.cosmeticPenWidth);
                    }
                }
                break;
            }

            case InstructionType::DrawImage:
            case InstructionType::DrawMesh:
            case InstructionType::SetWorldMatrix:
                setNotMeasurable();
                break;

            case InstructionType::Clip:
            {
                // Clips of the page outside of the graphic states may be followed by
                // content added later (redaction), they are not measured
                if (depth > 0)
                {
                    ClippedContent content;
                    content.clipIndex = instruction.dataIndex;
                    content.depth = depth;
                    contents.push_back(content);
                }
                break;
            }

            case InstructionType::SaveGraphicState:
                ++depth;
                break;

            case InstructionType::RestoreGraphicState:
            {
                while (!contents.empty() && contents.back().depth == depth)
                {
                    finish(contents.back());
                    contents.pop_back();
                }
                depth = depth > 0 ? depth - 1 : 0;
                break;
            }

            case InstructionType::SetCompositionMode:
            case InstructionType::Invalid:
                break;
        }
    }
}

void PDFPrecompiledPage::optimize()
{
    computeClipContentMargins();

    // Pages are created, lookups of the shared data are no longer needed
    m_clipLookup = std::unordered_map<size_t, size_t>();
    m_penLookup = std::unordered_map<size_t, QPen>();
    m_brushLookup = std::unordered_map<size_t, QBrush>();

    m_instructions.shrink_to_fit();
    m_paths.shrink_to_fit();
    m_clips.shrink_to_fit();
    m_images.shrink_to_fit();
    m_meshes.shrink_to_fit();
    m_matrices.shrink_to_fit();
    m_compositionModes.shrink_to_fit();
}

void PDFPrecompiledPage::convertColors(const PDFColorConvertor& colorConvertor)
{
    // Jakub Melka: we must apply color convertor in following areas:
    //     - painter paths
    //     - images
    //     - meshes

    if (!colorConvertor.isActive())
    {
        return;
    }

    // A change of the color detaches the pen (and the brush) from the data shared with the
    // other paths, so the converted pens and brushes are shared again (see addPath).
    std::unordered_map<size_t, QPen> penLookup;
    std::unordered_map<size_t, QBrush> brushLookup;
    m_penDataCount = 0;
    m_brushDataCount = 0;

    for (PathPaintData& pathData : m_paths)
    {
        if (pathData.pen.style() != Qt::NoPen)
        {
            pathData.pen.setColor(colorConvertor.convert(pathData.pen.color(), false, pathData.isText));
        }
        if (pathData.brush.style() == Qt::SolidPattern)
        {
            pathData.brush.setColor(colorConvertor.convert(pathData.brush.color(), false, pathData.isText));
        }

        PDFPrecompiledPageHelper::share(pathData.pen, penLookup, m_penDataCount);
        PDFPrecompiledPageHelper::share(pathData.brush, brushLookup, m_brushDataCount);
    }

    for (ImageData& imageData : m_images)
    {
        if (imageData.deferredImage)
        {
            // Images decoded later are converted too
            imageData.deferredImage->setColorConvertor(colorConvertor);
        }

        imageData.image = colorConvertor.convert(imageData.image);

        // Jakub Melka: the conversion can both destroy the bitonal representation of the
        // image (the grayscale mode returns a 32 bit image) and create it (the bitonal
        // mode thresholds a gray scan into a monochromatic image), so the type of the
        // image must be determined again. It is still done just once, here, and not
        // each time the image is drawn.
        imageData.imageType = PDFImageScaling::getImageType(imageData.image);
    }

    for (MeshPaintData& meshPaintData : m_meshes)
    {
        meshPaintData.mesh.convertColors(colorConvertor);
    }

    m_paperColor = colorConvertor.convert(m_paperColor, true, false);
}

void PDFPrecompiledPage::finalize(qint64 compilingTimeNS, QList<PDFRenderError> errors)
{
    m_compilingTimeNS = compilingTimeNS;
    m_errors = qMove(errors);

    // Determine memory consumption
    m_memoryConsumptionEstimate = sizeof(*this);
    m_memoryConsumptionEstimate += sizeof(Instruction) * m_instructions.capacity();
    m_memoryConsumptionEstimate += sizeof(PathPaintData) * m_paths.capacity();
    m_memoryConsumptionEstimate += sizeof(ClipData) * m_clips.capacity();
    m_memoryConsumptionEstimate += sizeof(ImageData) * m_images.capacity();
    m_memoryConsumptionEstimate += sizeof(MeshPaintData) * m_meshes.capacity();
    m_memoryConsumptionEstimate += sizeof(QTransform) * m_matrices.capacity();
    m_memoryConsumptionEstimate += sizeof(QPainter::CompositionMode) * m_compositionModes.capacity();
    m_memoryConsumptionEstimate += sizeof(PDFRenderError) * m_errors.size();

    // Elements of a painter path are only a part of its memory - each path has its private
    // data and two memory allocations. Plan sheets have hundreds of thousands of small
    // paths (a single line is a path of two elements), so the estimate would be a third
    // lower than the real consumption and the cache of the compiled pages would take much
    // more memory than its limit. Pens and brushes have their private data too.
    auto calculateQPathMemoryConsumption = [](const QPainterPath& path) -> qint64
    {
        const int capacity = path.capacity();
        return capacity > 0 ? qint64(sizeof(QPainterPath::Element)) * capacity + PAINTER_PATH_DATA_SIZE : 0;
    };
    for (const PathPaintData& data : m_paths)
    {
        m_memoryConsumptionEstimate += calculateQPathMemoryConsumption(data.path);
    }
    // Equal clip paths share their data (see addClip), the data is counted once
    std::unordered_map<size_t, size_t> countedClips;
    for (size_t i = 0; i < m_clips.size(); ++i)
    {
        const QPainterPath& clipPath = m_clips[i].clipPath;
        const size_t hash = PDFPrecompiledPageHelper::getHash(clipPath);
        auto it = countedClips.find(hash);
        if (it == countedClips.end() || !PDFPrecompiledPageHelper::isSame(m_clips[it->second].clipPath, clipPath))
        {
            countedClips[hash] = i;
            m_memoryConsumptionEstimate += calculateQPathMemoryConsumption(clipPath);
        }
        m_memoryConsumptionEstimate += calculateQPathMemoryConsumption(m_clips[i].reducedClipPath);
    }
    m_memoryConsumptionEstimate += m_penDataCount * PEN_DATA_SIZE;
    m_memoryConsumptionEstimate += m_brushDataCount * BRUSH_DATA_SIZE;
    for (const ImageData& data : m_images)
    {
        m_memoryConsumptionEstimate += data.image.sizeInBytes();

        if (data.deferredImage)
        {
            m_memoryConsumptionEstimate += data.deferredImage->getMemoryConsumptionEstimate();
        }
    }
    for (const MeshPaintData& data : m_meshes)
    {
        m_memoryConsumptionEstimate += data.mesh.getMemoryConsumptionEstimate();
    }
}

PDFPrecompiledPage::GraphicPieceInfos PDFPrecompiledPage::calculateGraphicPieceInfos(QRectF mediaBox,
                                                                                     PDFReal epsilon) const
{
    GraphicPieceInfos infos;

    struct State
    {
        QTransform matrix;
    };
    std::stack<State> stateStack;
    stateStack.emplace();

    // Check, if epsilon is not too small
    if (qFuzzyIsNull(epsilon))
    {
        epsilon = 0.000001;
    }
    PDFReal factor = 1.0 / epsilon;

    QImage shadingTestImage;

    // Process all instructions
    for (const Instruction& instruction : m_instructions)
    {
        switch (instruction.type)
        {
            case InstructionType::DrawPath:
            {
                const PathPaintData& data = m_paths[instruction.dataIndex];

                GraphicPieceInfo info;
                QByteArray serializedPath;

                // Serialize data
                if (true)
                {
                    QDataStream stream(&serializedPath, QIODevice::WriteOnly);

                    stream << data.isText;
                    stream << data.pen;
                    stream << data.brush;

                    // Translate map to page coordinates
                    QPainterPath pagePath = stateStack.top().matrix.map(data.path);

                    info.type = data.isText ? GraphicPieceInfo::Type::Text : GraphicPieceInfo::Type::VectorGraphics;
                    info.boundingRect = pagePath.controlPointRect();
                    info.pagePath = pagePath;

                    const int elementCount = pagePath.elementCount();
                    for (int i = 0; i < elementCount; ++i)
                    {
                        QPainterPath::Element element = pagePath.elementAt(i);

                        PDFReal roundedX = qFloor(element.x * factor);
                        PDFReal roundedY = qFloor(element.y * factor);

                        stream << roundedX;
                        stream << roundedY;
                        stream << element.type;
                    }
                }

                QByteArray hash = QCryptographicHash::hash(serializedPath, QCryptographicHash::Sha512);
                Q_ASSERT(QCryptographicHash::hashLength(QCryptographicHash::Sha512) == 64);

                size_t size = qMin<size_t>(hash.length(), info.hash.size());
                std::copy(hash.data(), hash.data() + size, info.hash.data());

                infos.emplace_back(std::move(info));
                break;
            }

            case InstructionType::DrawImage:
            {
                const ImageData& data = m_images[instruction.dataIndex];
                const QImage image = data.getFullResolutionImage();

                GraphicPieceInfo info;
                QByteArray serializedPath;
                QByteArray serializedImage;

                // Serialize data
                if (true)
                {
                    QDataStream stream(&serializedPath, QIODevice::WriteOnly);
                    QDataStream streamImage(&serializedImage, QIODevice::WriteOnly);

                    // Jakub Melka: serialize image position
                    QTransform worldMatrix = stateStack.top().matrix;

                    QPainterPath pagePath;
                    pagePath.addRect(0, 0, 1, 1);
                    pagePath = worldMatrix.map(pagePath);

                    info.type = GraphicPieceInfo::Type::Image;
                    info.boundingRect = pagePath.controlPointRect();
                    info.pagePath = pagePath;

                    const int elementCount = pagePath.elementCount();
                    for (int i = 0; i < elementCount; ++i)
                    {
                        QPainterPath::Element element = pagePath.elementAt(i);

                        PDFReal roundedX = qRound(element.x * factor);
                        PDFReal roundedY = qRound(element.y * factor);

                        stream << roundedX;
                        stream << roundedY;
                        stream << element.type;
                    }

                    // serialize image data
                    stream.writeBytes(reinterpret_cast<const char*>(image.bits()), image.sizeInBytes());
                    streamImage.writeBytes(reinterpret_cast<const char*>(image.bits()), image.sizeInBytes());
                }

                QByteArray hash = QCryptographicHash::hash(serializedPath, QCryptographicHash::Sha512);
                Q_ASSERT(QCryptographicHash::hashLength(QCryptographicHash::Sha512) == 64);

                QByteArray imageHash = QCryptographicHash::hash(serializedImage, QCryptographicHash::Sha512);

                size_t size = qMin<size_t>(hash.length(), info.hash.size());
                std::copy(hash.data(), hash.data() + size, info.hash.data());

                size_t sizeImage = qMin<size_t>(imageHash.length(), info.imageHash.size());
                std::copy(imageHash.data(), imageHash.data() + sizeImage, info.imageHash.data());

                infos.emplace_back(std::move(info));
                break;
            }

            case InstructionType::DrawMesh:
            {
                const MeshPaintData& data = m_meshes[instruction.dataIndex];

                if (shadingTestImage.isNull())
                {
                    QSizeF mediaBoxSize = mediaBox.size();
                    mediaBoxSize = mediaBoxSize.scaled(256, 256, Qt::KeepAspectRatio);
                    QSize imageSize = mediaBoxSize.toSize();
                    shadingTestImage = QImage(imageSize, QImage::Format_ARGB32);
                }

                shadingTestImage.fill(Qt::transparent);

                QTransform pagePointToDevicePointMatrix;
                pagePointToDevicePointMatrix.scale(shadingTestImage.width() / mediaBox.width(), -shadingTestImage.height() / mediaBox.height());

                {
                    QPainter painter(&shadingTestImage);
                    painter.setWorldTransform(pagePointToDevicePointMatrix);
                    data.mesh.paint(&painter, data.alpha);
                }

                GraphicPieceInfo info;
                QByteArray serializedMesh;

                // Serialize data
                if (true)
                {
                    QDataStream stream(&serializedMesh, QIODevice::WriteOnly);

                    // serialize image data
                    stream.writeBytes(reinterpret_cast<const char*>(shadingTestImage.bits()), shadingTestImage.sizeInBytes());
                }

                QByteArray hash = QCryptographicHash::hash(serializedMesh, QCryptographicHash::Sha512);
                Q_ASSERT(QCryptographicHash::hashLength(QCryptographicHash::Sha512) == 64);

                size_t size = qMin<size_t>(hash.length(), info.hash.size());
                std::copy(hash.data(), hash.data() + size, info.hash.data());

                info.boundingRect = QRectF();
                info.type = GraphicPieceInfo::Type::Shading;
                infos.emplace_back(std::move(info));
                break;
            }

            case InstructionType::Clip:
            {
                // Do nothing, we are just collecting information
                break;
            }

            case InstructionType::SaveGraphicState:
            {
                stateStack.push(stateStack.top());
                break;
            }

            case InstructionType::RestoreGraphicState:
            {
                stateStack.pop();
                break;
            }

            case InstructionType::SetWorldMatrix:
            {
                stateStack.top().matrix = m_matrices[instruction.dataIndex];
                break;
            }

            case InstructionType::SetCompositionMode:
            {
                // Do nothing, we are just collecting information
                break;
            }

            default:
            {
                Q_ASSERT(false);
                break;
            }
        }
    }

    return infos;
}

}   // namespace pdf
