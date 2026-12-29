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

#include "pdfdrawspacecontroller.h"
#include "pdfrenderer.h"
#include "pdfpainter.h"
#include "pdfcompiler.h"
#include "pdfpagerastercache.h"
#include "pdfpagepreviewstore.h"
#include "pdfconstants.h"
#include "pdfcms.h"
#include "pdfannotation.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfpainterutils.h"
#include "pdfwidgetutils.h"

#include <QLayout>
#include <QEvent>
#include <QTimer>
#include <QPainter>
#include <QFontMetrics>
#include <QScreen>
#include <QGuiApplication>

#include <array>
#include <map>

#include "pdfdbgheap.h"

namespace pdf
{

PDFDrawSpaceController::PDFDrawSpaceController(QObject* parent) :
    QObject(parent),
    m_document(nullptr),
    m_optionalContentActivity(nullptr),
    m_pageLayoutMode(PageLayout::OneColumn),
    m_verticalSpacingMM(5.0),
    m_horizontalSpacingMM(1.0),
    m_pageRotation(PageRotation::None),
    m_fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT)
{

}

PDFDrawSpaceController::~PDFDrawSpaceController()
{

}

void PDFDrawSpaceController::setDocument(const PDFModifiedDocument& document)
{
    // Decoded ICC profiles belong to a single version of the document. They are removed
    // always, the pointer cannot tell, if the document is another version of the old one.
    m_iccProfileCache.setDocument(document);

    if (document != m_document)
    {
        m_document = document;
        m_fontCache.setDocument(document);
        m_optionalContentActivity = document.getOptionalContentActivity();

        // If document is not being reset, then recalculation is not needed,
        // pages should remain the same.
        if (document.hasReset())
        {
            recalculate();
        }
    }
}

void PDFDrawSpaceController::setPageLayout(PageLayout pageLayout)
{
    if (m_pageLayoutMode != pageLayout)
    {
        m_pageLayoutMode = pageLayout;
        recalculate();
    }
}

QRectF PDFDrawSpaceController::getBlockBoundingRectangle(size_t blockIndex) const
{
    if (blockIndex < m_blockItems.size())
    {
        return m_blockItems[blockIndex].blockRectMM;
    }

    return QRectF();
}

PDFDrawSpaceController::LayoutItems PDFDrawSpaceController::getLayoutItems(size_t blockIndex) const
{
    LayoutItems result;

    auto comparator = [](const LayoutItem& l, const LayoutItem& r)
    {
        return l.blockIndex < r.blockIndex;
    };
    Q_ASSERT(std::is_sorted(m_layoutItems.cbegin(), m_layoutItems.cend(), comparator));

    LayoutItem templateItem;
    templateItem.blockIndex = blockIndex;

    auto range = std::equal_range(m_layoutItems.cbegin(), m_layoutItems.cend(), templateItem, comparator);
    result.reserve(std::distance(range.first, range.second));
    std::copy(range.first, range.second, std::back_inserter(result));

    return result;
}

PDFDrawSpaceController::LayoutItem PDFDrawSpaceController::getLayoutItemForPage(PDFInteger pageIndex) const
{
    LayoutItem result;

    if (pageIndex >= 0 && pageIndex < static_cast<PDFInteger>(m_layoutItems.size()) && m_layoutItems[pageIndex].pageIndex == pageIndex)
    {
        result = m_layoutItems[pageIndex];
    }

    if (!result.isValid())
    {
        auto it = std::find_if(m_layoutItems.cbegin(), m_layoutItems.cend(), [pageIndex](const LayoutItem& item) { return item.pageIndex == pageIndex; });
        if (it != m_layoutItems.cend())
        {
            result = *it;
        }
    }

    return result;
}

QSizeF PDFDrawSpaceController::getReferenceBoundingBox() const
{
    QRectF rect;

    for (const LayoutItem& item : m_layoutItems)
    {
        QRectF pageRect = item.pageRectMM;
        pageRect.translate(0, -pageRect.top());
        rect = rect.united(pageRect);
    }

    if (rect.isValid())
    {
        rect.adjust(0, 0, m_horizontalSpacingMM, m_verticalSpacingMM);
    }

    return rect.size();
}

void PDFDrawSpaceController::setPageRotation(PageRotation pageRotation)
{
    if (m_pageRotation != pageRotation)
    {
        m_pageRotation = pageRotation;
        recalculate();
    }
}

void PDFDrawSpaceController::setCustomLayout(LayoutItems customLayoutItems)
{
    if (m_customLayoutItems != customLayoutItems)
    {
        m_customLayoutItems = std::move(customLayoutItems);

        if (m_pageLayoutMode == PageLayout::Custom)
        {
            // Recalculate only, if custom layout is active
            recalculate();
        }
    }
}

void PDFDrawSpaceController::recalculate()
{
    if (!m_document)
    {
        clear(true);
        return;
    }

    const PDFCatalog* catalog = m_document->getCatalog();
    size_t pageCount = catalog->getPageCount();

    // Clear the old draw space
    clear(false);

    static constexpr size_t INVALID_PAGE_INDEX = std::numeric_limits<size_t>::max();

    // Places the pages on the left/right sides. Pages can be nullptr, but not both of them.
    // Updates bounding rectangle.
    auto placePagesLeftRight = [this, catalog](PDFInteger blockIndex, size_t leftIndex, size_t rightIndex, PDFReal& yPos, QRectF& boundingRect)
    {
        PDFReal yPosAdvance = 0.0;

        if (leftIndex != INVALID_PAGE_INDEX)
        {
            QSizeF pageSize = PDFPage::getRotatedBox(catalog->getPage(leftIndex)->getRotatedMediaBoxMM(), m_pageRotation).size();
            PDFReal xPos = -pageSize.width() - m_horizontalSpacingMM * 0.5;
            QRectF rect(xPos, yPos, pageSize.width(), pageSize.height());
            m_layoutItems.emplace_back(blockIndex, leftIndex, -1, rect);
            yPosAdvance = qMax(yPosAdvance, pageSize.height());
            boundingRect = boundingRect.united(rect);
        }

        if (rightIndex != INVALID_PAGE_INDEX)
        {
            QSizeF pageSize = PDFPage::getRotatedBox(catalog->getPage(rightIndex)->getRotatedMediaBoxMM(), m_pageRotation).size();
            PDFReal xPos = m_horizontalSpacingMM * 0.5;
            QRectF rect(xPos, yPos, pageSize.width(), pageSize.height());
            m_layoutItems.emplace_back(blockIndex, rightIndex, -1, rect);
            yPosAdvance = qMax(yPosAdvance, pageSize.height());
            boundingRect = boundingRect.united(rect);
        }

        if (yPosAdvance > 0.0)
        {
            yPos += yPosAdvance + m_verticalSpacingMM;
        }
    };

    // Generates block with pages using page indices. If generateBlocks is true, then
    // for each pair of pages, single block is generated, otherwise block containing all
    // pages is generated.
    auto placePagesLeftRightByIndices = [this, &placePagesLeftRight](const std::vector<size_t>& indices, bool generateBlocks)
    {
        Q_ASSERT(indices.size() % 2 == 0);

        PDFReal yPos = 0.0;
        PDFInteger blockIndex = 0;
        QRectF boundingRectangle;

        size_t count = indices.size() / 2;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t leftPageIndex = indices[2 * i];
            const size_t rightPageIndex = indices[2 * i + 1];
            placePagesLeftRight(blockIndex, leftPageIndex, rightPageIndex, yPos, boundingRectangle);

            if (generateBlocks)
            {
                m_blockItems.emplace_back(boundingRectangle);

                // Clear the old data
                yPos = 0.0;
                ++blockIndex;
                boundingRectangle = QRectF();
            }
        }

        if (!generateBlocks)
        {
            // Generate single block for all layed out pages
            m_blockItems.emplace_back(boundingRectangle);
        }
    };

    switch (m_pageLayoutMode)
    {
        case PageLayout::SinglePage:
        {
            // Each block contains single page
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(pageCount);

            // Pages can have different size, so we center them around the center.
            // Block size will equal to the page size.

            for (size_t i = 0; i < pageCount; ++i)
            {
                QSizeF pageSize = PDFPage::getRotatedBox(catalog->getPage(i)->getRotatedMediaBoxMM(), m_pageRotation).size();
                QRectF rect(-pageSize.width() * 0.5, -pageSize.height() * 0.5, pageSize.width(), pageSize.height());
                m_layoutItems.emplace_back(i, i, -1, rect);
                m_blockItems.emplace_back(rect);
            }

            break;
        }

        case PageLayout::OneColumn:
        {
            // Single block, one column
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(1);

            PDFReal yPos = 0.0;
            QRectF boundingRectangle;

            for (size_t i = 0; i < pageCount; ++i)
            {
                // Top of current page is at yPos.
                QSizeF pageSize = PDFPage::getRotatedBox(catalog->getPage(i)->getRotatedMediaBoxMM(), m_pageRotation).size();
                QRectF rect(-pageSize.width() * 0.5, yPos, pageSize.width(), pageSize.height());
                m_layoutItems.emplace_back(0, i, -1, rect);
                yPos += pageSize.height() + m_verticalSpacingMM;
                boundingRectangle = boundingRectangle.united(rect);
            }

            // Insert the single block with union of bounding rectangles
            m_blockItems.emplace_back(boundingRectangle);

            break;
        }

        case PageLayout::TwoColumnLeft:
        {
            // Pages with number 1, 3, 5, ... are on the left, 2, 4, 6 are on the right.
            // Page indices are numbered from 0, so pages 0, 2, 4 will be on the left,
            // 1, 3, 5 will be on the right.
            // For purposes or paging, "left" pages will be on the left side of y axis (negative x axis),
            // the "right" pages will be on the right side of y axis (positive x axis).

            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(1);

            std::vector<size_t> pageIndices(pageCount, INVALID_PAGE_INDEX);
            std::iota(pageIndices.begin(), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, false);
            break;
        }

        case PageLayout::TwoColumnRight:
        {
            // Similar to previous case, but page sequence start on the right.

            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve(1);

            std::vector<size_t> pageIndices(pageCount + 1, INVALID_PAGE_INDEX);
            std::iota(std::next(pageIndices.begin()), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, false);
            break;
        }

        case PageLayout::TwoPagesLeft:
        {
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve((pageCount / 2) + (pageCount % 2));

            std::vector<size_t> pageIndices(pageCount, INVALID_PAGE_INDEX);
            std::iota(pageIndices.begin(), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, true);
            break;
        }

        case PageLayout::TwoPagesRight:
        {
            m_layoutItems.reserve(pageCount);
            m_blockItems.reserve((pageCount / 2) + (pageCount % 2));

            std::vector<size_t> pageIndices(pageCount + 1, INVALID_PAGE_INDEX);
            std::iota(std::next(pageIndices.begin()), pageIndices.end(), static_cast<size_t>(0));

            if (pageIndices.size() % 2 == 1)
            {
                pageIndices.push_back(INVALID_PAGE_INDEX);
            }

            placePagesLeftRightByIndices(pageIndices, true);
            break;
        }

        case PageLayout::Custom:
        {
            m_layoutItems = m_customLayoutItems;

            // We do not support page rotation for custom layout
            Q_ASSERT(m_pageRotation == PageRotation::None);

            // Assure, that layout items are sorted by block and page group
            auto comparator = [](const LayoutItem& l, const LayoutItem& r)
            {
                return std::tie(l.blockIndex, l.groupIndex) < std::tie(r.blockIndex, r.groupIndex);
            };
            std::stable_sort(m_layoutItems.begin(), m_layoutItems.end(), comparator);

            // Now, compute blocks
            if (!m_layoutItems.empty())
            {
                m_blockItems.reserve(m_layoutItems.back().blockIndex + 1);

                QRectF currentBoundingRect;
                PDFInteger blockIndex = -1;

                for (const LayoutItem& layoutItem : m_layoutItems)
                {
                    if (blockIndex != layoutItem.blockIndex)
                    {
                        blockIndex = layoutItem.blockIndex;

                        if (currentBoundingRect.isValid())
                        {
                            m_blockItems.push_back(LayoutBlock(currentBoundingRect));
                            currentBoundingRect = QRectF();
                        }
                    }

                    currentBoundingRect = currentBoundingRect.united(layoutItem.pageRectMM);
                }

                if (currentBoundingRect.isValid())
                {
                    m_blockItems.push_back(LayoutBlock(currentBoundingRect));
                    currentBoundingRect = QRectF();
                }
            }

            break;
        }

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }

    Q_EMIT drawSpaceChanged();
}

void PDFDrawSpaceController::clear(bool emitSignal)
{
    m_layoutItems.clear();
    m_blockItems.clear();

    if (emitSignal)
    {
        Q_EMIT drawSpaceChanged();
    }
}

PDFDrawWidgetProxy::PDFDrawWidgetProxy(QObject* parent) :
    QObject(parent),
    m_updateDisabled(false),
    m_currentBlock(INVALID_BLOCK_INDEX),
    m_pixelPerMM(PDF_DEFAULT_DPMM),
    m_zoom(1.0),
    m_zoomMode(ZoomMode::Custom),
    m_pixelToDeviceSpaceUnit(0.0),
    m_deviceSpaceUnitToPixel(0.0),
    m_verticalOffset(0),
    m_horizontalOffset(0),
    m_controller(nullptr),
    m_widget(nullptr),
    m_verticalScrollbar(nullptr),
    m_horizontalScrollbar(nullptr),
    m_features(PDFRenderer::getDefaultFeatures()),
    m_compiler(new PDFAsynchronousPageCompiler(this)),
    m_textLayoutCompiler(new PDFAsynchronousTextLayoutCompiler(this)),
    m_rasterizer(new PDFRasterizer(this)),
    m_pageRasterCache(new PDFAsynchronousPageRasterCache(this)),
    m_pagePreviewStore(new PDFPagePreviewStore(this)),
    m_progress(nullptr),
    m_cacheClearTimer(new QTimer(this)),
    m_hiddenViewTimer(new QTimer(this)),
    m_backgroundWorkResumeTimer(new QTimer(this)),
    m_rendererEngine(RendererEngine::Blend2D_MultiThread)
{
    // Thumbnails are drawn by QPainter, see updateRenderer
    m_rasterizer->reset(RendererEngine::QPainter);

    m_controller = new PDFDrawSpaceController(this);
    connect(m_controller, &PDFDrawSpaceController::drawSpaceChanged, this, &PDFDrawWidgetProxy::update);
    connect(m_controller, &PDFDrawSpaceController::repaintNeeded, this, &PDFDrawWidgetProxy::repaintNeeded);
    connect(m_controller, &PDFDrawSpaceController::pageImageChanged, this, &PDFDrawWidgetProxy::pageImageChanged);
    connect(m_compiler, &PDFAsynchronousPageCompiler::renderingError, this, &PDFDrawWidgetProxy::renderingError);
    connect(m_compiler, &PDFAsynchronousPageCompiler::pageImageChanged, this, &PDFDrawWidgetProxy::pageImageChanged);
    connect(m_pageRasterCache, &PDFAsynchronousPageRasterCache::imageReady, this, &PDFDrawWidgetProxy::repaintNeeded);
    connect(m_pagePreviewStore, &PDFPagePreviewStore::previewReady, this, &PDFDrawWidgetProxy::onPagePreviewReady);

    m_backgroundWorkResumeTimer->setSingleShot(true);
    m_backgroundWorkResumeTimer->setInterval(BACKGROUND_WORK_RESUME_TIMEOUT);
    connect(m_backgroundWorkResumeTimer, &QTimer::timeout, this, [this]() { setBackgroundWorkPaused(false); });
    connect(m_pageRasterCache, &PDFAsynchronousPageRasterCache::pageRasterized, m_pagePreviewStore, &PDFPagePreviewStore::addPageImage);
    connect(m_textLayoutCompiler, &PDFAsynchronousTextLayoutCompiler::textLayoutChanged, this, &PDFDrawWidgetProxy::onTextLayoutChanged);
    connect(m_cacheClearTimer, &QTimer::timeout, this, &PDFDrawWidgetProxy::performPageCacheClear);

    m_hiddenViewTimer->setSingleShot(true);
    m_hiddenViewTimer->setInterval(HIDDEN_VIEW_RELEASE_TIMEOUT);
    connect(m_hiddenViewTimer, &QTimer::timeout, this, &PDFDrawWidgetProxy::releasePagesOfHiddenView);
}

PDFDrawWidgetProxy::~PDFDrawWidgetProxy()
{

}

void PDFDrawWidgetProxy::setDocument(const PDFModifiedDocument& document, std::vector<PDFSignatureVerificationResult> signatureVerificationResult)
{
    if (getDocument() != document)
    {
        m_cacheClearTimer->stop();
        m_scaledImageCache.clear();
        m_compiler->stop(document.hasReset() || document.hasPageContentsChanged());

        if (document.hasReset())
        {
            m_pageRasterCache->clear();
            m_isPagePreviewDiskCacheUsable = true;
        }
        else if (document.hasPageContentsChanged())
        {
            m_isPagePreviewDiskCacheUsable = false;
        }

        m_pagePreviewStore->stop(document.hasReset() || document.hasPageContentsChanged());
        m_pagePreviewStore->setDocumentPointer(document);

        m_textLayoutCompiler->stop(document.hasReset() || document.hasPageContentsChanged());
        m_controller->setDocument(document);

        if (PDFOptionalContentActivity* optionalContentActivity = document.getOptionalContentActivity())
        {
            connect(optionalContentActivity, &PDFOptionalContentActivity::optionalContentGroupStateChanged, this, &PDFDrawWidgetProxy::onOptionalContentGroupStateChanged, Qt::UniqueConnection);
        }

        m_compiler->start();
        m_textLayoutCompiler->start();
        m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);

        if (document)
        {
            m_cacheClearTimer->start(CACHE_CLEAR_TIMEOUT);
        }
    }

    m_signatureVerificationResult = std::move(signatureVerificationResult);
}

void PDFDrawWidgetProxy::init(PDFWidget* widget)
{
    m_widget = widget;
    m_widget->installEventFilter(this);
    m_horizontalScrollbar = widget->getHorizontalScrollbar();
    m_verticalScrollbar = widget->getVerticalScrollbar();

    connect(m_horizontalScrollbar, &QScrollBar::valueChanged, this, &PDFDrawWidgetProxy::onHorizontalScrollbarValueChanged);
    connect(m_verticalScrollbar, &QScrollBar::valueChanged, this, &PDFDrawWidgetProxy::onVerticalScrollbarValueChanged);
    connect(this, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFDrawWidgetProxy::updateCompilerActivePages);
    connect(this, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFDrawWidgetProxy::repaintNeeded);
    connect(getCMSManager(), &PDFCMSManager::colorManagementSystemChanged, this, &PDFDrawWidgetProxy::onColorManagementSystemChanged);

    // We must update the draw space - widget has been set
    update();
}

void PDFDrawWidgetProxy::update()
{
    if (m_updateDisabled)
    {
        return;
    }
    PDFBoolGuard guard(m_updateDisabled);

    Q_ASSERT(m_widget);
    Q_ASSERT(m_horizontalScrollbar);
    Q_ASSERT(m_verticalScrollbar);

    QWidget* widget = m_widget->getDrawWidget()->getWidget();

    // First, we must calculate pixel per mm ratio to obtain DPMM (device pixel per mm),
    // we also assume, that zoom is correctly set.
    m_pixelPerMM = getPixelPerMM();

    // Switch to the first block, if we haven't selected any, otherwise fix active
    // block item (select first block available). This must be done before the zoom
    // is calculated - the zoom modes reserve the space of the scrollbars of the
    // current block.
    if (m_controller->getBlockCount() > 0)
    {
        if (m_currentBlock == INVALID_BLOCK_INDEX)
        {
            m_currentBlock = 0;
        }
        else
        {
            m_currentBlock = qBound<PDFInteger>(0, m_currentBlock, m_controller->getBlockCount() - 1);
        }
    }
    else
    {
        m_currentBlock = INVALID_BLOCK_INDEX;
    }

    if (m_zoomMode != ZoomMode::Custom)
    {
        m_zoom = qBound(MIN_ZOOM, getZoomForMode(m_zoomMode), MAX_ZOOM);
    }

    Q_ASSERT(m_zoom > 0.0);
    Q_ASSERT(m_pixelPerMM > 0.0);

    const PDFReal oldDeviceSpaceUnitToPixel = m_deviceSpaceUnitToPixel;
    m_deviceSpaceUnitToPixel = m_pixelPerMM * m_zoom;
    m_pixelToDeviceSpaceUnit = 1.0 / m_deviceSpaceUnitToPixel;

    if (oldDeviceSpaceUnitToPixel > 0.0 && oldDeviceSpaceUnitToPixel != m_deviceSpaceUnitToPixel)
    {
        // The offsets are in pixels. When the zoom follows the size of the widget (or the
        // resolution of the screen changes), the same place must stay at the top of the view,
        // otherwise a panel opened next to the drawing moves the view to another sheet.
        const PDFReal ratio = m_deviceSpaceUnitToPixel / oldDeviceSpaceUnitToPixel;
        m_horizontalOffset = qRound64(m_horizontalOffset * ratio);
        m_verticalOffset = qRound64(m_verticalOffset * ratio);
    }

    m_layout.clear();

    // Then, create pixel size layout of the pages using the draw space controller
    QRectF rectangle = m_controller->getBlockBoundingRectangle(m_currentBlock);
    if (rectangle.isValid())
    {
        // We must have a valid block
        PDFDrawSpaceController::LayoutItems items = m_controller->getLayoutItems(m_currentBlock);

        m_layout.items.reserve(items.size());
        for (const PDFDrawSpaceController::LayoutItem& item : items)
        {
            m_layout.items.emplace_back(item.pageIndex, item.groupIndex, fromDeviceSpace(item.pageRectMM).toRect());
        }

        m_layout.blockRect = fromDeviceSpace(rectangle).toRect();
    }

    QSize blockSize = m_layout.blockRect.size();
    QSize widgetSize = widget->size();

    // Horizontal scrollbar
    const int horizontalDifference = blockSize.width() - widgetSize.width();
    if (horizontalDifference > 0)
    {
        m_horizontalScrollbar->setVisible(true);
        m_horizontalScrollbar->setMinimum(0);
        m_horizontalScrollbar->setMaximum(horizontalDifference);
        if (!m_layout.items.empty())
        {
            const LayoutItem& item = m_layout.items.front();
            const int pageStep = qMax(item.pageRect.width(), 1);
            const int singleStep = qMax(pageStep / 10, 1);
            m_horizontalScrollbar->setPageStep(pageStep);
            m_horizontalScrollbar->setSingleStep(singleStep);
        }
        else
        {
            const int pageStep = qMax(widgetSize.width(), 1);
            const int singleStep = qMax(pageStep / 10, 1);
            m_horizontalScrollbar->setPageStep(pageStep);
            m_horizontalScrollbar->setSingleStep(singleStep);
        }

        m_horizontalOffsetRange = Range<PDFInteger>(-horizontalDifference, 0);
        m_horizontalOffset = m_horizontalOffsetRange.bound(m_horizontalOffset);
        m_horizontalScrollbar->setValue(-m_horizontalOffset);
    }
    else
    {
        // We do not need the horizontal scrollbar, because block can be draw onto widget entirely.
        // We set the offset to the half of available empty space.
        m_horizontalScrollbar->setVisible(false);
        m_horizontalOffset = -horizontalDifference / 2;
        m_horizontalOffsetRange = Range<PDFInteger>(m_horizontalOffset);
    }

    // Vertical scrollbar - has two meanings, in block mode, it switches between blocks,
    // in continuous mode, it controls the vertical offset.
    if (isBlockMode())
    {
        size_t blockCount = m_controller->getBlockCount();
        if (blockCount > 0)
        {
            Q_ASSERT(m_currentBlock != INVALID_BLOCK_INDEX);

            m_verticalScrollbar->setVisible(blockCount > 1);
            m_verticalScrollbar->setMinimum(0);
            m_verticalScrollbar->setMaximum(static_cast<int>(blockCount - 1));
            m_verticalScrollbar->setValue(static_cast<int>(m_currentBlock));
            m_verticalScrollbar->setSingleStep(1);
            m_verticalScrollbar->setPageStep(1);
        }
        else
        {
            Q_ASSERT(m_currentBlock == INVALID_BLOCK_INDEX);
            m_verticalScrollbar->setVisible(false);
        }

        // We must fix case, when we can display everything on the widget (we have
        // enough space). Then we will center the page on the widget.
        const int verticalDifference = blockSize.height() - widgetSize.height();
        if (verticalDifference < 0)
        {
            m_verticalOffset = -verticalDifference / 2;
            m_verticalOffsetRange = Range<PDFInteger>(m_verticalOffset);
        }
        else
        {
            m_verticalOffsetRange = Range<PDFInteger>(-verticalDifference, 0);
            m_verticalOffset = m_verticalOffsetRange.bound(m_verticalOffset);
        }
    }
    else
    {
        const int verticalDifference = blockSize.height() - widgetSize.height();
        if (verticalDifference > 0)
        {
            m_verticalScrollbar->setVisible(true);
            m_verticalScrollbar->setMinimum(0);
            m_verticalScrollbar->setMaximum(verticalDifference);

            // We must also calculate single step/page step. Because pages can have different size,
            // we use first page to compute page step.
            if (!m_layout.items.empty())
            {
                const LayoutItem& item = m_layout.items.front();

                const int pageStep = qMax(item.pageRect.height(), 1);
                const int singleStep = qMax(pageStep / 10, 1);

                m_verticalScrollbar->setPageStep(pageStep);
                m_verticalScrollbar->setSingleStep(singleStep);
            }

            m_verticalOffsetRange = Range<PDFInteger>(-verticalDifference, 0);
            m_verticalOffset = m_verticalOffsetRange.bound(m_verticalOffset);
            m_verticalScrollbar->setValue(-m_verticalOffset);
        }
        else
        {
            m_verticalScrollbar->setVisible(false);
            m_verticalOffset = -verticalDifference / 2;
            m_verticalOffsetRange = Range<PDFInteger>(m_verticalOffset);
        }
    }

    Q_EMIT drawSpaceChanged();
}

QTransform PDFDrawWidgetProxy::createPagePointToDevicePointMatrix(const PDFPage* page, const QRectF& rectangle) const
{
    QTransform matrix;

    // We want to create transformation from unrotated rectangle
    // to rotated page rectangle.

    QRectF unrotatedRectangle = rectangle;
    switch (m_controller->getPageRotation())
    {
        case PageRotation::None:
            break;

        case PageRotation::Rotate180:
        {
            matrix.translate(rectangle.left(), rectangle.top() + rectangle.bottom());
            matrix.scale(1.0, -1.0);
            matrix.translate(rectangle.width(), 0);
            matrix.scale(-1.0, 1.0);
            matrix.translate(-rectangle.left(), 0);
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.topLeft()).y(), rectangle.bottom()));
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.bottomLeft()).y(), rectangle.top()));
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.topLeft()).x(), rectangle.right()));
            Q_ASSERT(qFuzzyCompare(matrix.map(rectangle.bottomRight()).x(), rectangle.left()));
            break;
        }

        case PageRotation::Rotate90:
        {
            unrotatedRectangle = rectangle.transposed();
            matrix.translate(rectangle.left(), rectangle.top());
            matrix.rotate(90);
            matrix.translate(-rectangle.left(), -rectangle.top());
            matrix.translate(0, -unrotatedRectangle.height());
            break;
        }

        case PageRotation::Rotate270:
        {
            unrotatedRectangle = rectangle.transposed();
            matrix.translate(rectangle.left(), rectangle.top());
            matrix.rotate(90);
            matrix.translate(-rectangle.left(), -rectangle.top());
            matrix.translate(0, -unrotatedRectangle.height());
            matrix.translate(0.0, unrotatedRectangle.top() + unrotatedRectangle.bottom());
            matrix.scale(1.0, -1.0);
            matrix.translate(unrotatedRectangle.left() + unrotatedRectangle.right(), 0.0);
            matrix.scale(-1.0, 1.0);
            break;
        }

        default:
            break;
    }

    return PDFRenderer::createPagePointToDevicePointMatrix(page, unrotatedRectangle) * matrix;
}

void PDFDrawWidgetProxy::draw(QPainter* painter, QRect rect)
{
    // Jakub Melka: the whole repaint is a single drawing pass of the cache of the
    // downscaled images. The pass must wrap this function and not drawPages - the
    // magnifier tool draws the pages a second time, at a different zoom, from
    // drawPostRendering below, and the images downscaled for both of the zooms
    // must survive the same frame.
    PDFScaledImageCache::DrawingPassGuard scaledImageCacheGuard(&m_scaledImageCache);

    drawPages(painter, rect, m_features);

    // Jakub Melka: we must iterate over a copy of the draw interfaces. A draw
    // interface can activate or deactivate a tool while it is drawing (which
    // registers or unregisters a draw interface), and that would invalidate
    // the iterators of the set we are iterating over.
    for (IDocumentDrawInterface* drawInterface : getDrawInterfaces())
    {
        painter->save();
        drawInterface->drawPostRendering(painter, rect);
        painter->restore();
    }
}

std::vector<IDocumentDrawInterface*> PDFDrawWidgetProxy::getDrawInterfaces() const
{
    std::vector<IDocumentDrawInterface*> drawInterfaces(m_drawInterfaces.cbegin(), m_drawInterfaces.cend());
    std::stable_sort(drawInterfaces.begin(), drawInterfaces.end(), [](const IDocumentDrawInterface* left, const IDocumentDrawInterface* right) { return left->getDrawPriority() < right->getDrawPriority(); });
    return drawInterfaces;
}

QColor PDFDrawWidgetProxy::getPaperColor()
{
    QColor paperColor = getCMSManager()->getCurrentCMS()->getPaperColor();
    PDFColorConvertor colorConvertor = getCMSManager()->getColorConvertor();
    PDFRenderer::applyFeaturesToColorConvertor(getFeatures(), colorConvertor);

    paperColor = colorConvertor.convert(paperColor, true, false);
    return paperColor;
}

void PDFDrawWidgetProxy::drawPages(QPainter* painter, QRect rect, PDFRenderer::Features features)
{
    const bool darkScheme = PDFWidgetUtils::isDarkTheme();
    QColor backgroundColor = darkScheme ? QColor(34, 34, 34) : QColor(Qt::lightGray);

    painter->fillRect(rect, backgroundColor);
    QTransform baseMatrix = painter->worldTransform();

    // Use current paper color (it can be a bit different from white)
    QColor paperColor = getPaperColor();

    // Color management system
    PDFCMSPointer cms = getCMSManager()->getCurrentCMS();
    PDFColorConvertor convertor = cms->getColorConvertor();
    PDFRenderer::applyFeaturesToColorConvertor(features, convertor);

    // Pages drawn from the cache of the rasterized pages, other images are released
    std::vector<PDFInteger> rasterCachePages;

    // Is it the painter of the page view? Then rough images of the pages are
    // drawn, until the pages are compiled and rasterized.
    const bool isPageViewPainter = PDFAsynchronousPageRasterCache::isPainterSupported(painter);
    std::vector<PDFInteger> drawnPages;
    bool isWaitingForPages = false;

    // Iterate trough pages and display them on the painter device
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(rect))
        {
            GroupInfo groupInfo = getGroupInfo(item.groupIndex);

            // Clear the page space by paper color
            if (groupInfo.drawPaper)
            {
                painter->fillRect(placedRect, paperColor);
            }

            const PDFPrecompiledPage* compiledPage = m_compiler->getCompiledPage(item.pageIndex, PDFAsynchronousPageCompiler::CompileMode::Viewport);
            const bool isCompiledPageValid = compiledPage && compiledPage->isValid();
            const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(item.pageIndex);

            // Jakub Melka: the draw interfaces are asked to draw the page even when the
            // page has not been compiled yet. They draw their own graphics - previews of
            // the created elements, edited page content, annotations - which do not depend
            // on the compiled page, so they must not disappear while the page is compiled.
            if (page)
            {
                QElapsedTimer timer;
                timer.start();

                QTransform matrix = QTransform(createPagePointToDevicePointMatrix(page, placedRect)) * baseMatrix;
                PDFTextLayoutGetter layoutGetter = m_textLayoutCompiler->getTextLayoutLazy(item.pageIndex);

                bool isPageContentDrawSuppressed = false;
                for (IDocumentDrawInterface* drawInterface : getDrawInterfaces())
                {
                    isPageContentDrawSuppressed = isPageContentDrawSuppressed || drawInterface->isPageContentDrawSuppressed();
                }

                bool isContentDrawn = false;
                if (!isPageContentDrawSuppressed && (isCompiledPageValid || !compiledPage))
                {
                    // The cache of the rasterized pages is used also when the compiled page is not
                    // available (it has been removed from the cache of the compiler, or the document
                    // is being updated) - an already finished image of the page is still valid and
                    // it is much better than the rough preview of the page.
                    if (drawPageFromRasterCache(painter, item.pageIndex, page, placedRect, rect, baseMatrix, features, groupInfo, paperColor, &isContentDrawn))
                    {
                        rasterCachePages.push_back(item.pageIndex);
                    }
                    else if (isCompiledPageValid)
                    {
                        compiledPage->draw(painter, page->getCropBox(), matrix, features, groupInfo.transparency, &m_scaledImageCache);
                        isContentDrawn = true;
                    }
                }

                drawnPages.push_back(item.pageIndex);
                isWaitingForPages = isWaitingForPages || !compiledPage;

                if (!isContentDrawn && !isPageContentDrawSuppressed && isPageViewPainter &&
                    groupInfo.drawPaper && qFuzzyCompare(groupInfo.transparency, 1.0))
                {
                    // Page is not compiled or rasterized yet, draw its rough image
                    drawPagePreview(painter, item.pageIndex, placedRect, matrix);
                }

                // Draw text blocks/text lines, if it is enabled
                if (features.testFlag(PDFRenderer::DebugTextBlocks))
                {
                    m_textLayoutCompiler->makeTextLayout();
                    const PDFTextLayout& layout = layoutGetter;
                    const PDFTextBlocks& textBlocks = layout.getTextBlocks();

                    painter->save();
                    painter->setFont(m_widget->font());
                    painter->setPen(Qt::red);
                    painter->setBrush(QColor(255, 0, 0, 128));

                    QFontMetricsF fontMetrics(painter->font(), painter->device());
                    int blockIndex = 1;
                    for (const PDFTextBlock& block : textBlocks)
                    {
                        QString blockNumber = QString::number(blockIndex++);

                        painter->drawPath(matrix.map(block.getBoundingBox().toPath()));
                        painter->drawText(matrix.map(block.getTopLeft()) - QPointF(fontMetrics.horizontalAdvance(blockNumber), 0), blockNumber, Qt::TextSingleLine, 0);
                    }

                    painter->restore();
                }
                if (features.testFlag(PDFRenderer::DebugTextLines))
                {
                    m_textLayoutCompiler->makeTextLayout();
                    const PDFTextLayout& layout = layoutGetter;
                    const PDFTextBlocks& textBlocks = layout.getTextBlocks();

                    painter->save();
                    painter->setFont(m_widget->font());
                    painter->setPen(Qt::green);
                    painter->setBrush(QColor(0, 255, 0, 128));

                    QFontMetricsF fontMetrics(painter->font(), painter->device());
                    int lineIndex = 1;
                    for (const PDFTextBlock& block : textBlocks)
                    {
                        for (const PDFTextLine& line : block.getLines())
                        {
                            QString lineNumber = QString::number(lineIndex++);

                            painter->drawPath(matrix.map(line.getBoundingBox().toPath()));
                            painter->drawText(matrix.map(line.getTopLeft()) - QPointF(fontMetrics.horizontalAdvance(lineNumber), 0), lineNumber, Qt::TextSingleLine, 0);
                        }
                    }

                    painter->restore();
                }

                QList<PDFRenderError> drawInterfaceErrors;
                if (!features.testFlag(PDFRenderer::DenyExtraGraphics))
                {
                    for (IDocumentDrawInterface* drawInterface : getDrawInterfaces())
                    {
                        painter->save();
                        drawInterface->drawPage(painter, item.pageIndex, compiledPage, layoutGetter, matrix, convertor, drawInterfaceErrors);
                        painter->restore();
                    }
                }

                const qint64 drawTimeNS = timer.nsecsElapsed();

                // Draw rendering times
                if (isCompiledPageValid && features.testFlag(PDFRenderer::DisplayTimes))
                {
                    QFont font = m_widget->font();
                    font.setPointSize(12);

                    auto formatDrawTime = [](qint64 nanoseconds)
                    {
                        PDFReal miliseconds = nanoseconds / 1000000.0;
                        return QString::number(miliseconds, 'f', 3);
                    };

                    QFontMetrics fontMetrics(font);
                    const int lineSpacing = fontMetrics.lineSpacing();

                    painter->save();
                    painter->setPen(Qt::red);
                    painter->setFont(font);
                    painter->translate(placedRect.topLeft());
                    painter->translate(placedRect.width() / 20.0, placedRect.height() / 20.0); // Offset

                    painter->setBackground(QBrush(Qt::white));
                    painter->setBackgroundMode(Qt::OpaqueMode);
                    painter->drawText(0, 0, PDFTranslationContext::tr("Compile time:    %1 [ms]").arg(formatDrawTime(compiledPage->getCompilingTimeNS())));
                    painter->translate(0, lineSpacing);
                    painter->drawText(0, 0, PDFTranslationContext::tr("Draw time:       %1 [ms]").arg(formatDrawTime(drawTimeNS)));

                    painter->restore();
                }

                QList<PDFRenderError> errors = isCompiledPageValid ? compiledPage->getErrors() : QList<PDFRenderError>();
                if (!errors.empty() || !drawInterfaceErrors.empty())
                {
                    if (!drawInterfaceErrors.isEmpty())
                    {
                        errors.append(drawInterfaceErrors);
                    }
                    Q_EMIT renderingError(item.pageIndex, qMove(errors));
                }
            }
        }
    }

    if (isPageViewPainter)
    {

        std::sort(rasterCachePages.begin(), rasterCachePages.end());
        m_pageRasterCache->retainPages(rasterCachePages);

        std::sort(drawnPages.begin(), drawnPages.end());
        m_drawnPages = std::move(drawnPages);

        if (!m_drawnPages.empty())
        {
            m_pagePreviewStore->setCurrentPage(m_drawnPages.front());
        }

        // Other pages are not compiled and previews are not created, while the displayed
        // pages are compiled or rasterized - the displayed pages get the whole processor.
        setBackgroundWorkPaused(isWaitingForPages || m_pageRasterCache->hasPendingRequests());
    }
}

void PDFDrawWidgetProxy::setBackgroundWorkPaused(bool paused)
{
    m_compiler->setDisplayedPages(m_drawnPages, paused);
    m_pagePreviewStore->setPaused(paused);

    if (paused)
    {
        // Safety net - the background work is paused until the page view is painted again
        m_backgroundWorkResumeTimer->start();
    }
    else
    {
        m_backgroundWorkResumeTimer->stop();
    }
}

bool PDFDrawWidgetProxy::drawPagePreview(QPainter* painter, PDFInteger pageIndex, const QRect& placedRect, const QTransform& matrix)
{
    const PDFPagePreviewStore::Preview preview = m_pagePreviewStore->getPreview(pageIndex);
    if (!preview.isValid())
    {
        return false;
    }

    bool isInvertible = false;
    const QTransform imageToPage = preview.pageToImage.inverted(&isInvertible);
    if (!isInvertible)
    {
        return false;
    }

    painter->save();
    painter->setClipRect(placedRect, Qt::IntersectClip);
    painter->setWorldTransform(imageToPage * matrix);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->drawImage(QPointF(0.0, 0.0), preview.image);
    painter->restore();
    return true;
}

void PDFDrawWidgetProxy::onPagePreviewReady(PDFInteger pageIndex)
{
    if (std::binary_search(m_drawnPages.cbegin(), m_drawnPages.cend(), pageIndex))
    {
        Q_EMIT repaintNeeded();
    }
}

bool PDFDrawWidgetProxy::drawPageFromRasterCache(QPainter* painter,
                                                 PDFInteger pageIndex,
                                                 const PDFPage* page,
                                                 const QRect& placedRect,
                                                 const QRect& rect,
                                                 const QTransform& baseMatrix,
                                                 PDFRenderer::Features features,
                                                 const GroupInfo& groupInfo,
                                                 const QColor& paperColor,
                                                 bool* isContentDrawn)
{
    // The cache draws an opaque image of the page on the paper, so it can't be used
    // for transparent pages or pages without paper. It can't be used also for other
    // painters, than the painter of the page view (for example a magnifier, a printer).
    // The cache can be switched off by an environment variable, to compare it with the direct drawing
    static const bool isRasterCacheDisabled = qEnvironmentVariableIsSet("PDF4QT_DISABLE_PAGE_RASTER_CACHE");

    if (isRasterCacheDisabled || !groupInfo.drawPaper || !qFuzzyCompare(groupInfo.transparency, 1.0) ||
        baseMatrix.type() > QTransform::TxTranslate ||
        features.testFlag(PDFRenderer::DisplayTimes))
    {
        return false;
    }

    QTransform savedWorldTransform = painter->worldTransform();
    painter->setWorldTransform(QTransform());
    const bool isSupported = PDFAsynchronousPageRasterCache::isPainterSupported(painter);
    painter->setWorldTransform(savedWorldTransform);

    if (!isSupported)
    {
        return false;
    }

    PDFAsynchronousPageRasterCache::PageDrawParameters parameters;
    parameters.pageIndex = pageIndex;
    parameters.page = m_compiler->getCompiledPageShared(pageIndex, PDFAsynchronousPageCompiler::CompileMode::None);
    parameters.contentGeneration = m_compiler->getCacheGeneration();

    if (!parameters.page && !m_pageRasterCache->containsPage(pageIndex))
    {
        // Page is not compiled and the cache has nothing to draw
        return false;
    }

    parameters.cropBox = page->getCropBox();
    parameters.pageSize = placedRect.size();
    parameters.pageToLocal = PDFAsynchronousPageRasterCache::createUniformScaleMatrix(createPagePointToDevicePointMatrix(page, QRectF(QPointF(0.0, 0.0), QSizeF(placedRect.size()))), placedRect.size());
    parameters.pageTopLeft = baseMatrix.map(QPointF(placedRect.topLeft()));
    parameters.visibleRegion = placedRect.intersected(rect).translated(-placedRect.topLeft());
    parameters.devicePixelRatio = painter->device()->devicePixelRatioF();
    parameters.features = features;
    parameters.paperColor = paperColor;

    painter->save();
    painter->setWorldTransform(QTransform());
    *isContentDrawn = m_pageRasterCache->drawPage(painter, parameters);
    painter->restore();

    // Page is handled by the cache even when nothing has been drawn yet - the image
    // is being rasterized in the background and the page view is repainted, when it
    // is ready. Meanwhile, only the paper is visible (or a preview of the page).
    return true;
}

QImage PDFDrawWidgetProxy::drawThumbnailImage(PDFInteger pageIndex, int pixelSize) const
{
    QImage image;
    if (!m_controller->getDocument())
    {
        // No thumbnail - return empty image
        return image;
    }

    if (const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(pageIndex))
    {
        QRectF pageRect = page->getRotatedMediaBox();
        QSizeF pageSize = pageRect.size();
        pageSize.scale(pixelSize, pixelSize, Qt::KeepAspectRatio);
        QSize imageSize = pageSize.toSize();

        if (imageSize.isValid())
        {
            // Jakub Melka: thumbnails are independent on the displayed area, so their
            // compilation must not be cancelled by scrolling of the main draw widget.
            const PDFPrecompiledPage* compiledPage = m_compiler->getCompiledPage(pageIndex, PDFAsynchronousPageCompiler::CompileMode::Persistent);
            if (compiledPage && compiledPage->isValid())
            {
                // Rasterize the image.
                PDFCMSPointer cms = getCMSManager()->getCurrentCMS();
                // Zero width lines of dense drawings would make a dark blob of the small image
                const PDFRenderer::Features features = m_features | PDFRenderer::ThinLineCoverage;
                image = m_rasterizer->render(pageIndex, page, compiledPage, imageSize, features, m_widget->getAnnotationManager(), cms.data(), PageRotation::None);
            }

            if (image.isNull())
            {
                image = QImage(imageSize, QImage::Format_RGBA8888_Premultiplied);
                image.fill(Qt::white);
            }
        }
    }

    return image;
}

std::vector<PDFInteger> PDFDrawWidgetProxy::getPagesIntersectingRect(QRect rect) const
{
    std::vector<PDFInteger> pages;

    // We assume, that no more, than 32 pages will be displayed in the rectangle
    pages.reserve(32);

    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(rect))
        {
            pages.push_back(item.pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());

    return pages;
}

PDFInteger PDFDrawWidgetProxy::getMostVisiblePage(QRect rect) const
{
    PDFInteger pageIndex = -1;
    qint64 largestArea = 0;

    for (const LayoutItem& item : m_layout.items)
    {
        const QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        const QRect visibleRect = placedRect.intersected(rect);
        const qint64 area = visibleRect.isEmpty() ? 0 : qint64(visibleRect.width()) * qint64(visibleRect.height());
        if (area > largestArea || (area > 0 && area == largestArea && item.pageIndex < pageIndex))
        {
            pageIndex = item.pageIndex;
            largestArea = area;
        }
    }

    return pageIndex;
}

std::vector<PDFInteger> PDFDrawWidgetProxy::getActivePages() const
{
    std::vector<PDFInteger> activePages = getPagesIntersectingRect(m_widget->rect());

    // Consider page prefetching - at least two pages after last current
    // pages are treated as active.
    if (!activePages.empty())
    {
        if (const PDFDocument* document = getDocument())
        {
            const PDFInteger pageIndex = activePages.back();
            const PDFInteger pageCount = document->getCatalog()->getPageCount();
            const PDFInteger pageEnd = qMin(pageCount, pageIndex + 3);
            for (PDFInteger i = pageIndex + 1; i < pageEnd; ++i)
            {
                activePages.push_back(i);
            }

            // The page before the first current page is active too (see prefetchPages)
            const PDFInteger firstPageIndex = activePages.front();
            if (firstPageIndex > 0)
            {
                activePages.insert(activePages.begin(), firstPageIndex - 1);
            }
        }
    }

    return activePages;
}

PDFInteger PDFDrawWidgetProxy::getPageUnderPoint(QPoint point, QPointF* pagePoint) const
{
    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        const QRect pageRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        QRect placedRect = pageRect;
        placedRect.adjust(0, 0, 1, 1);
        if (placedRect.contains(point))
        {
            if (pagePoint)
            {
                // The page point must not be rounded to whole points and it must be
                // computed by the same matrix, by which the page is drawn (see
                // getSnapshot), otherwise the measurements are imprecise
                const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(item.pageIndex);
                QTransform matrix = createPagePointToDevicePointMatrix(page, pageRect).inverted();
                *pagePoint = matrix.map(QPointF(point));
            }

            return item.pageIndex;
        }
    }

    return -1;
}

PDFWidgetSnapshot PDFDrawWidgetProxy::getSnapshot() const
{
    PDFWidgetSnapshot snapshot;

    // Get the viewport
    QRect viewport = getWidget()->rect();

    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(viewport))
        {
            const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(item.pageIndex);

            PDFWidgetSnapshot::SnapshotItem snapshotItem;
            snapshotItem.rect = placedRect;
            snapshotItem.pageIndex = item.pageIndex;
            snapshotItem.compiledPage = m_compiler->getCompiledPage(item.pageIndex, PDFAsynchronousPageCompiler::CompileMode::None);
            snapshotItem.pageToDeviceMatrix = createPagePointToDevicePointMatrix(page, placedRect);
            snapshot.items.emplace_back(qMove(snapshotItem));
        }
    }

    return snapshot;
}

void PDFDrawWidgetProxy::setGroupTransparency(PDFInteger groupIndex, bool drawPaper, PDFReal transparency)
{
    GroupInfo groupInfo;
    groupInfo.drawPaper = drawPaper;
    groupInfo.transparency = transparency;

    if (groupInfo == GroupInfo())
    {
        m_groupInfos.erase(groupIndex);
    }
    else
    {
        m_groupInfos[groupIndex] = std::move(groupInfo);
    }
}

QRect PDFDrawWidgetProxy::getPagesIntersectingRectBoundingBox(QRect rect) const
{
    QRect resultRect;

    // Iterate trough pages, place them and test, if they intersects with rectangle
    for (const LayoutItem& item : m_layout.items)
    {
        // The offsets m_horizontalOffset and m_verticalOffset are offsets to the
        // topleft point of the block. But block maybe doesn't start at (0, 0),
        // so we must also use translation from the block beginning.
        QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        if (placedRect.intersects(rect))
        {
            resultRect = resultRect.united(placedRect);
        }
    }

    return resultRect;
}

void PDFDrawWidgetProxy::performOperation(Operation operation)
{
    switch (operation)
    {
        case NavigateDocumentStart:
        case NavigateDocumentEnd:
        {
            const PDFDocument* document = m_controller->getDocument();
            const PDFInteger pageCount = document ? PDFInteger(document->getCatalog()->getPageCount()) : 0;
            if (pageCount == 0)
            {
                break;
            }

            // Previous View returns to the place shown now
            beginViewJump();

            const bool isStart = operation == NavigateDocumentStart;
            if (m_zoomMode != ZoomMode::Custom)
            {
                // The sheets can have different sizes, the zoom fits the displayed one
                goToPage(isStart ? 0 : pageCount - 1);
            }

            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(isStart ? 0 : m_verticalScrollbar->maximum());
            }

            endViewJump();
            break;
        }

        case NavigateNextPage:
        {
            if (scrollByStep(ScrollStep::PageDown))
            {
                // Zoomed document of one page in a layout showing single pages
                break;
            }

            scrollToNeighbourPage(true);
            break;
        }

        case NavigatePreviousPage:
        {
            if (scrollByStep(ScrollStep::PageUp))
            {
                break;
            }

            scrollToNeighbourPage(false);
            break;
        }

        case NavigateNextStep:
        {
            if (isBlockMode())
            {
                // The scrollbar switches the pages, the zoomed page is scrolled first
                scrollByStep(ScrollStep::Down);
                break;
            }

            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->value() + m_verticalScrollbar->singleStep());
            }
            break;
        }

        case NavigatePreviousStep:
        {
            if (isBlockMode())
            {
                scrollByStep(ScrollStep::Up);
                break;
            }

            if (m_verticalScrollbar->isVisible())
            {
                m_verticalScrollbar->setValue(m_verticalScrollbar->value() - m_verticalScrollbar->singleStep());
            }
            break;
        }

        case ZoomIn:
        {
            zoom(m_zoom * ZOOM_STEP);
            break;
        }

        case ZoomOut:
        {
            zoom(m_zoom / ZOOM_STEP);
            break;
        }

        case ZoomFit:
        {
            applyZoomMode(ZoomMode::Fit);
            break;
        }

        case ZoomFitWidth:
        {
            applyZoomMode(ZoomMode::FitWidth);
            break;
        }

        case ZoomFitHeight:
        {
            applyZoomMode(ZoomMode::FitHeight);
            break;
        }

        case RotateRight:
        case RotateLeft:
        {
            // Pages have another height after the rotation, so the same offset
            // would display another page of the continuous layout
            const ViewState viewState = getViewState();
            const PageRotation rotation = m_controller->getPageRotation();
            m_controller->setPageRotation(operation == RotateRight ? getPageRotationRotatedRight(rotation) : getPageRotationRotatedLeft(rotation));
            setViewState(viewState);
            break;
        }

        default:
        {
            Q_ASSERT(false);
            break;
        }
    }
}

void PDFDrawWidgetProxy::scrollToNeighbourPage(bool next)
{
    if (!m_verticalScrollbar->isVisible())
    {
        return;
    }

    const int direction = next ? 1 : -1;
    int value = m_verticalScrollbar->value() + direction * m_verticalScrollbar->pageStep();

    if (!isBlockMode())
    {
        // Rows of the pages - top and height, pages of two columns share the row
        std::map<int, int> rows;
        for (const LayoutItem& item : m_layout.items)
        {
            int& height = rows[item.pageRect.top() - m_layout.blockRect.top()];
            height = qMax(height, item.pageRect.height());
        }

        // The displayed row is the last one, which starts above the top of the view
        auto it = rows.upper_bound(m_verticalScrollbar->value());
        const bool isFirst = it == rows.begin();
        const bool isNeighbourAvailable = !isFirst && (next ? it != rows.end() : std::prev(it) != rows.begin());
        if (isNeighbourAvailable)
        {
            auto current = std::prev(it);
            auto neighbour = next ? it : std::prev(current);
            const PDFReal position = PDFReal(m_verticalScrollbar->value() - current->first) / qMax(current->second, 1);
            value = neighbour->first + qRound(position * neighbour->second);
        }
    }

    m_verticalScrollbar->setValue(value);
}

bool PDFDrawWidgetProxy::scrollByStep(ScrollStep step)
{
    const QWidget* viewport = m_widget->getDrawWidget() ? m_widget->getDrawWidget()->getWidget() : nullptr;
    if (!viewport)
    {
        return false;
    }

    const QSize viewSize = viewport->size();
    const int stepHorizontal = qMax(viewSize.width() / 10, 1);
    const int stepVertical = qMax(viewSize.height() / 10, 1);
    const int pageVertical = qMax(viewSize.height() * 9 / 10, 1);

    QPoint offset;
    bool canSwitchBlock = false;
    switch (step)
    {
        case ScrollStep::Left:
            offset = QPoint(stepHorizontal, 0);
            break;

        case ScrollStep::Right:
            offset = QPoint(-stepHorizontal, 0);
            break;

        case ScrollStep::Up:
            offset = QPoint(0, stepVertical);
            canSwitchBlock = isBlockMode();
            break;

        case ScrollStep::Down:
            offset = QPoint(0, -stepVertical);
            canSwitchBlock = isBlockMode();
            break;

        case ScrollStep::PageUp:
        case ScrollStep::PageDown:
        {
            if (!isBlockMode() || m_controller->getBlockCount() > 1)
            {
                return false;
            }

            offset = QPoint(0, step == ScrollStep::PageUp ? pageVertical : -pageVertical);
            break;
        }
    }

    if (!scrollByPixels(offset).isNull())
    {
        return true;
    }

    if (canSwitchBlock && !m_verticalScrollbar->isHidden())
    {
        // The page can't be scrolled more, we move to another block
        const bool up = offset.y() > 0;
        const int newValue = m_verticalScrollbar->value() + (up ? -1 : 1);

        if (newValue >= m_verticalScrollbar->minimum() && newValue <= m_verticalScrollbar->maximum())
        {
            m_verticalScrollbar->setValue(newValue);

            // End of the previous page, start of the next page
            constexpr int FAR_OFFSET = 1 << 30;
            scrollByPixels(QPoint(0, up ? -FAR_OFFSET : FAR_OFFSET));
            return true;
        }
    }

    return false;
}

QPoint PDFDrawWidgetProxy::scrollByPixels(QPoint offset)
{
    PDFInteger oldHorizontalOffset = m_horizontalOffset;
    PDFInteger oldVerticalOffset = m_verticalOffset;

    setHorizontalOffset(m_horizontalOffset + offset.x());
    setVerticalOffset(m_verticalOffset + offset.y());

    return QPoint(m_horizontalOffset - oldHorizontalOffset, m_verticalOffset - oldVerticalOffset);
}

void PDFDrawWidgetProxy::zoom(PDFReal zoom, std::optional<QPointF> widgetPosition)
{
    m_zoomMode = ZoomMode::Custom;

    if (!widgetPosition.has_value())
    {
        // A zoom without a position (zoom buttons, zoom slider, typed zoom, shortcuts)
        // keeps the center of the view at its place. Keeping the top left corner moved
        // the place the user was looking at out of the view.
        const QWidget* viewport = m_widget->getDrawWidget() ? m_widget->getDrawWidget()->getWidget() : nullptr;
        if (viewport && !viewport->size().isEmpty())
        {
            widgetPosition = QRectF(viewport->rect()).center();
        }
    }

    zoomImpl(zoom, widgetPosition);
}

void PDFDrawWidgetProxy::zoomImpl(PDFReal zoom, std::optional<QPointF> widgetPosition)
{
    const PDFReal clampedZoom = qBound(MIN_ZOOM, zoom, MAX_ZOOM);
    if (m_zoom != clampedZoom)
    {
        if (widgetPosition.has_value())
        {
            QPointF point = widgetPosition.value();

            const PDFReal posX = (m_horizontalOffset - point.x()) * m_pixelToDeviceSpaceUnit;
            const PDFReal posY = (m_verticalOffset - point.y()) * m_pixelToDeviceSpaceUnit;

            m_zoom = clampedZoom;

            update();

            const PDFReal hp = posX / m_pixelToDeviceSpaceUnit + point.x();
            const PDFReal vp = posY / m_pixelToDeviceSpaceUnit + point.y();

            setHorizontalOffset(hp);
            setVerticalOffset(vp);
        }
        else
        {
            const PDFReal oldHorizontalOffsetMM = m_horizontalOffset * m_pixelToDeviceSpaceUnit;
            const PDFReal oldVerticalOffsetMM = m_verticalOffset * m_pixelToDeviceSpaceUnit;

            m_zoom = clampedZoom;

            update();

            // Try to restore offsets, so we are in the same place
            setHorizontalOffset(oldHorizontalOffsetMM * m_deviceSpaceUnitToPixel);
            setVerticalOffset(oldVerticalOffsetMM * m_deviceSpaceUnitToPixel);
        }
    }
}

PDFReal PDFDrawWidgetProxy::getZoomHint(ZoomHint hint) const
{
    return getZoomHintForPage(hint, -1);
}

QScreen* PDFDrawWidgetProxy::getCurrentScreen() const
{
    if (m_widget)
    {
        if (QScreen* screen = m_widget->screen())
        {
            return screen;
        }
    }

    return QGuiApplication::primaryScreen();
}

PDFReal PDFDrawWidgetProxy::getPixelPerMM() const
{
    QScreen* screen = getCurrentScreen();

    if (!screen)
    {
        return PDF_DEFAULT_DPMM;
    }

    const QSizeF physicalSize = screen->physicalSize();
    const QSizeF pixelSize = screen->size();

    if (!(physicalSize.width() > 0.0) || !(pixelSize.width() > 0.0))
    {
        // Screen does not report a usable physical size (this happens on Windows,
        // when the monitor does not provide a valid EDID)
        return PDF_DEFAULT_DPMM;
    }

    PDFReal pixelPerMM = pixelSize.width() / physicalSize.width();

    // Are we using logical pixels instead of physical ones?
    if (m_features.testFlag(PDFRenderer::LogicalSizeZooming))
    {
        const qreal ldpi = screen->logicalDotsPerInch();
        const qreal pdpi = screen->physicalDotsPerInch();

        if (pdpi > 0.0)
        {
            const qreal ratioLogicalToPhysical = ldpi / pdpi;
            pixelPerMM *= ratioLogicalToPhysical;
        }
    }

    return (pixelPerMM > 0.0) ? pixelPerMM : PDF_DEFAULT_DPMM;
}

QSizeF PDFDrawWidgetProxy::getViewportSize(bool verticalScrollbar, bool horizontalScrollbar) const
{
    if (!m_widget)
    {
        return QSizeF();
    }

    // Draw widget and both scrollbars are placed in a grid layout without any margins
    // or spacing, so the whole widget area is available for the pages, decreased by the
    // scrollbars which are visible.
    QSizeF size = m_widget->size();

    if (verticalScrollbar && m_verticalScrollbar)
    {
        size.rwidth() -= m_verticalScrollbar->sizeHint().width();
    }

    if (horizontalScrollbar && m_horizontalScrollbar)
    {
        size.rheight() -= m_horizontalScrollbar->sizeHint().height();
    }

    return size;
}

PDFReal PDFDrawWidgetProxy::getZoomToFitSize(ZoomHint hint, QSizeF referenceSizeMM) const
{
    if (!m_widget || !referenceSizeMM.isValid() ||
        qFuzzyIsNull(referenceSizeMM.width()) || qFuzzyIsNull(referenceSizeMM.height()))
    {
        // Return default 100% zoom
        return 1.0;
    }

    const PDFReal pixelPerMM = getPixelPerMM();
    const QSizeF blockSizeMM = m_controller->getBlockBoundingRectangle(m_currentBlock).size();

    // Scrollbars take the space away from the viewport and the zoom depends on the viewport
    // size. We must not derive the prediction from the scrollbars which are visible right now -
    // a scrollbar appearing would lower the zoom, the lower zoom would hide the scrollbar again
    // and the layout would oscillate. We start without the scrollbars instead and we only add
    // them, we never remove them. This converges in at most three steps and in the worst case
    // the space of both scrollbars is reserved (so nothing is clipped).
    bool isVerticalScrollbarVisible = isBlockMode() && m_controller->getBlockCount() > 1;
    bool isHorizontalScrollbarVisible = false;

    PDFReal zoom = 1.0;

    for (int i = 0; i < 3; ++i)
    {
        const QSizeF viewportSize = getViewportSize(isVerticalScrollbarVisible, isHorizontalScrollbarVisible);

        const PDFReal availableWidth = qMax(viewportSize.width() - FIT_MARGIN_PIXELS, FIT_MARGIN_PIXELS);
        const PDFReal availableHeight = qMax(viewportSize.height() - FIT_MARGIN_PIXELS, FIT_MARGIN_PIXELS);

        const PDFReal widthHint = availableWidth / (referenceSizeMM.width() * pixelPerMM);
        const PDFReal heightHint = availableHeight / (referenceSizeMM.height() * pixelPerMM);

        switch (hint)
        {
            case ZoomHint::Fit:
                zoom = qMin(widthHint, heightHint);
                break;

            case ZoomHint::FitWidth:
                zoom = widthHint;
                break;

            case ZoomHint::FitHeight:
                zoom = heightHint;
                break;

            default:
                Q_ASSERT(false);
                break;
        }

        if (!blockSizeMM.isValid())
        {
            break;
        }

        // Which scrollbars will be shown by the update for this zoom? In the block mode,
        // the vertical scrollbar switches the blocks, so it does not depend on the zoom.
        const PDFReal blockWidth = blockSizeMM.width() * zoom * pixelPerMM;
        const PDFReal blockHeight = blockSizeMM.height() * zoom * pixelPerMM;

        const bool needsVerticalScrollbar = isVerticalScrollbarVisible ||
                                            (!isBlockMode() && blockHeight > viewportSize.height());
        const bool needsHorizontalScrollbar = isHorizontalScrollbarVisible ||
                                              (blockWidth > viewportSize.width());

        if (needsVerticalScrollbar == isVerticalScrollbarVisible &&
            needsHorizontalScrollbar == isHorizontalScrollbarVisible)
        {
            break;
        }

        isVerticalScrollbarVisible = needsVerticalScrollbar;
        isHorizontalScrollbarVisible = needsHorizontalScrollbar;
    }

    return zoom;
}

PDFReal PDFDrawWidgetProxy::getZoomHintForPage(ZoomHint hint, PDFInteger pageIndex) const
{
    pageIndex = getPreferredPageForZoom(pageIndex);

    QSizeF referenceSize;
    if (pageIndex >= 0)
    {
        PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);
        if (layoutItem.isValid())
        {
            referenceSize = layoutItem.pageRectMM.size();
        }
    }

    if (!referenceSize.isValid())
    {
        referenceSize = m_controller->getReferenceBoundingBox();
    }

    return getZoomToFitSize(hint, referenceSize);
}

/// The view jumps to another place while the object lives (see PDFDrawWidgetProxy::beginViewJump)
class PDFDrawWidgetProxyViewJump
{
public:
    explicit PDFDrawWidgetProxyViewJump(PDFDrawWidgetProxy* proxy) : m_proxy(proxy) { m_proxy->beginViewJump(); }
    ~PDFDrawWidgetProxyViewJump() { m_proxy->endViewJump(); }

    PDFDrawWidgetProxyViewJump(const PDFDrawWidgetProxyViewJump&) = delete;
    PDFDrawWidgetProxyViewJump& operator=(const PDFDrawWidgetProxyViewJump&) = delete;

private:
    PDFDrawWidgetProxy* m_proxy;
};

void PDFDrawWidgetProxy::beginViewJump()
{
    if (m_viewJumpDepth++ == 0)
    {
        Q_EMIT viewJumpStarted();
    }
}

void PDFDrawWidgetProxy::endViewJump()
{
    Q_ASSERT(m_viewJumpDepth > 0);
    if (--m_viewJumpDepth == 0)
    {
        Q_EMIT viewJumpFinished();
    }
}

PDFDrawWidgetProxy::ViewState PDFDrawWidgetProxy::getViewState() const
{
    ViewState state;

    const PDFDocument* document = m_controller->getDocument();
    if (!document || !m_widget || m_layout.items.empty())
    {
        return state;
    }

    // The page in the center of the view, or the page nearest to it (the center
    // can lie in the space between the pages or next to a narrow page)
    const QRect viewRectangle = m_widget->getDrawWidget()->getWidget()->rect();
    const QPoint center = viewRectangle.center();

    const LayoutItem* centerItem = nullptr;
    QRect centerRect;
    qint64 centerDistance = std::numeric_limits<qint64>::max();
    for (const LayoutItem& item : m_layout.items)
    {
        const QRect placedRect = item.pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        const qint64 dx = qMax(qMax(placedRect.left() - center.x(), center.x() - placedRect.right()), 0);
        const qint64 dy = qMax(qMax(placedRect.top() - center.y(), center.y() - placedRect.bottom()), 0);
        const qint64 distance = dx * dx + dy * dy;
        if (distance < centerDistance)
        {
            centerDistance = distance;
            centerItem = &item;
            centerRect = placedRect;
        }
    }

    const PDFPage* page = centerItem ? document->getCatalog()->getPage(centerItem->pageIndex) : nullptr;
    if (!page)
    {
        return state;
    }

    const QTransform matrix = createPagePointToDevicePointMatrix(page, centerRect);
    state.pageIndex = centerItem->pageIndex;
    state.pagePoint = matrix.inverted().map(QPointF(center));
    state.zoom = m_zoom;
    state.zoomMode = int(m_zoomMode);
    return state;
}

PDFDrawWidgetProxy::ViewPosition PDFDrawWidgetProxy::getViewPosition() const
{
    return ViewPosition{ m_horizontalOffset, m_verticalOffset, m_currentBlock, m_zoom, int(m_zoomMode) };
}

void PDFDrawWidgetProxy::setViewState(const ViewState& state)
{
    const PDFDocument* document = m_controller->getDocument();
    if (!state.isValid() || !document || !m_widget || size_t(state.pageIndex) >= document->getCatalog()->getPageCount())
    {
        return;
    }

    const PDFPage* page = document->getCatalog()->getPage(state.pageIndex);
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(state.pageIndex);
    if (!page || !layoutItem.isValid())
    {
        return;
    }

    if (isBlockMode() && size_t(layoutItem.blockIndex) != m_currentBlock)
    {
        setBlockIndex(layoutItem.blockIndex);
    }

    const ZoomMode zoomMode = (state.zoomMode >= int(ZoomMode::Custom) && state.zoomMode <= int(ZoomMode::FitHeight)) ? ZoomMode(state.zoomMode) : ZoomMode::Custom;
    if (zoomMode != ZoomMode::Custom)
    {
        applyZoomMode(zoomMode, state.pageIndex);
    }
    else
    {
        m_zoomMode = ZoomMode::Custom;
        zoomImpl(state.zoom);
    }

    // The zoom shows or hides the scroll bars, which changes the size of the view;
    // the place is centered in the view as it will be displayed
    if (QLayout* widgetLayout = m_widget->layout())
    {
        widgetLayout->activate();
    }

    layoutItem = m_controller->getLayoutItemForPage(state.pageIndex);
    const QRectF pageRect = fromDeviceSpace(layoutItem.pageRectMM);
    const QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
    const QTransform matrix = createPagePointToDevicePointMatrix(page, placedRect);
    const QPointF point = matrix.map(state.pagePoint);
    const QRect viewRectangle = m_widget->getDrawWidget()->getWidget()->rect();
    scrollByPixels((QPointF(viewRectangle.center()) - point).toPoint());
}

void PDFDrawWidgetProxy::goToPage(PDFInteger pageIndex)
{
    PDFDrawWidgetProxyViewJump viewJump(this);

    if (m_zoomMode != ZoomMode::Custom)
    {
        applyZoomMode(m_zoomMode, pageIndex);
    }

    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);

    if (layoutItem.isValid())
    {
        // We have found our page, navigate onto it
        if (isBlockMode())
        {
            setBlockIndex(layoutItem.blockIndex);
        }
        else
        {
            QRect rect = fromDeviceSpace(layoutItem.pageRectMM).toRect();
            setVerticalOffset(-rect.top() - m_layout.blockRect.top());
        }
    }
}

void PDFDrawWidgetProxy::goToPageAndEnsureVisible(PDFInteger pageIndex, QRectF ensureVisibleRect)
{
    PDFDrawWidgetProxyViewJump viewJump(this);

    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);

    if (layoutItem.isValid())
    {
        // We have found our page, navigate onto it
        if (isBlockMode())
        {
            setBlockIndex(layoutItem.blockIndex);
        }

        QRectF pageRect = fromDeviceSpace(layoutItem.pageRectMM);
        QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());

        const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(layoutItem.pageIndex);
        QTransform matrix = QTransform(createPagePointToDevicePointMatrix(page, placedRect));

        QRect wishedRect = matrix.mapRect(ensureVisibleRect).toRect();
        QRect displayedRect = getWidget()->getDrawWidget()->getWidget()->rect();
        QPoint topRectPoint = wishedRect.topLeft();

        if (!displayedRect.contains(topRectPoint))
        {
            QPoint center = displayedRect.center();
            QPoint p1(center.x(), topRectPoint.y());

            if (!displayedRect.contains(p1))
            {
                scrollByPixels(-QPoint(0, p1.y() - displayedRect.top()));
            }

            QPoint p2(topRectPoint.x(), center.y());
            if (!displayedRect.contains(p2))
            {
                scrollByPixels(-QPoint(p2.x() - displayedRect.x(), 0));
            }
        }
    }
}

void PDFDrawWidgetProxy::zoomToPageRectangle(PDFInteger pageIndex, const QRectF& rectangle)
{
    const PDFDocument* document = m_controller->getDocument();
    const bool isPageValid = document && pageIndex >= 0 && size_t(pageIndex) < document->getCatalog()->getPageCount();
    const PDFPage* page = isPageValid ? document->getCatalog()->getPage(pageIndex) : nullptr;
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);
    if (!page || !m_widget || !layoutItem.isValid() || !rectangle.isValid())
    {
        return;
    }

    PDFDrawWidgetProxyViewJump viewJump(this);

    if (isBlockMode() && size_t(layoutItem.blockIndex) != m_currentBlock)
    {
        setBlockIndex(layoutItem.blockIndex);
    }

    auto getPageToWidgetMatrix = [&, this]()
    {
        const PDFDrawSpaceController::LayoutItem item = m_controller->getLayoutItemForPage(pageIndex);
        const QRectF pageRect = fromDeviceSpace(item.pageRectMM);
        const QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        return QTransform(createPagePointToDevicePointMatrix(page, placedRect));
    };

    const QRectF normalizedRectangle = rectangle.normalized();
    const QRectF widgetRectangle = getPageToWidgetMatrix().mapRect(normalizedRectangle);
    const QRect viewRectangle = m_widget->getDrawWidget()->getWidget()->rect();
    if (widgetRectangle.width() < 1.0 || widgetRectangle.height() < 1.0 || viewRectangle.isEmpty())
    {
        return;
    }

    // A small margin around the rectangle
    const PDFReal factor = 0.97 * qMin(viewRectangle.width() / widgetRectangle.width(), viewRectangle.height() / widgetRectangle.height());
    zoom(m_zoom * factor, widgetRectangle.center());

    // The zoom shows or hides the scroll bars, which changes the size of the view;
    // the rectangle is centered in the view as it will be displayed
    if (QLayout* widgetLayout = m_widget->layout())
    {
        widgetLayout->activate();
    }

    const QPointF center = getPageToWidgetMatrix().map(normalizedRectangle.center());
    scrollByPixels((QPointF(m_widget->getDrawWidget()->getWidget()->rect().center()) - center).toPoint());
}

void PDFDrawWidgetProxy::setPageLayout(PageLayout pageLayout)
{
    if (getPageLayout() != pageLayout)
    {
        std::optional<PDFInteger> pageIndex;

        if (m_widget)
        {
            std::vector<PDFInteger> currentPages = m_widget->getDrawWidget()->getCurrentPages();
            if (!currentPages.empty())
            {
                pageIndex = currentPages.front();
            }
        }

        m_controller->setPageLayout(pageLayout);

        if (pageIndex.has_value())
        {
            goToPage(*pageIndex);
        }

        Q_EMIT pageLayoutChanged();
    }
}

void PDFDrawWidgetProxy::setCustomPageLayout(PDFDrawSpaceController::LayoutItems layoutItems)
{
    if (m_controller->getCustomLayout() != layoutItems)
    {
        m_controller->setCustomLayout(std::move(layoutItems));
        Q_EMIT pageLayoutChanged();
    }
}

QRectF PDFDrawWidgetProxy::fromDeviceSpace(const QRectF& rect) const
{
    Q_ASSERT(rect.isValid());

    return QRectF(rect.left() * m_deviceSpaceUnitToPixel,
                  rect.top() * m_deviceSpaceUnitToPixel,
                  rect.width() * m_deviceSpaceUnitToPixel,
                  rect.height() * m_deviceSpaceUnitToPixel);
}

PDFInteger PDFDrawWidgetProxy::getPreferredPageForZoom(PDFInteger preferredPageIndex) const
{
    if (preferredPageIndex >= 0)
    {
        return preferredPageIndex;
    }

    if (m_widget)
    {
        const bool blockMode = isBlockMode();
        for (const PDFInteger pageIndex : m_widget->getDrawWidget()->getCurrentPages())
        {
            // When the block is being changed, the displayed pages are still the old ones
            if (!blockMode || size_t(m_controller->getLayoutItemForPage(pageIndex).blockIndex) == m_currentBlock)
            {
                return pageIndex;
            }
        }

        if (blockMode)
        {
            const PDFDrawSpaceController::LayoutItems items = m_controller->getLayoutItems(m_currentBlock);
            if (!items.empty())
            {
                return items.front().pageIndex;
            }
        }
    }

    if (const PDFDocument* document = m_controller->getDocument())
    {
        if (document->getCatalog()->getPageCount() > 0)
        {
            return 0;
        }
    }

    return -1;
}

PDFReal PDFDrawWidgetProxy::getZoomForMode(ZoomMode mode, PDFInteger preferredPageIndex) const
{
    switch (mode)
    {
        case ZoomMode::Fit:
            return getZoomHintForPage(ZoomHint::Fit, preferredPageIndex);

        case ZoomMode::FitWidth:
            return getZoomHintForPage(ZoomHint::FitWidth, preferredPageIndex);

        case ZoomMode::FitHeight:
            return getZoomHintForPage(ZoomHint::FitHeight, preferredPageIndex);

        case ZoomMode::Custom:
            break;
    }

    return m_zoom;
}

void PDFDrawWidgetProxy::applyZoomMode(ZoomMode mode, PDFInteger preferredPageIndex)
{
    m_zoomMode = mode;
    zoomImpl(getZoomForMode(mode, preferredPageIndex));
}

std::optional<PDFInteger> PDFDrawWidgetProxy::getDestinationPageIndex(const PDFDestination& destination) const
{
    if (const PDFDocument* document = m_controller->getDocument())
    {
        if (destination.getPageReference() != PDFObjectReference())
        {
            const size_t pageIndex = document->getCatalog()->getPageIndexFromPageReference(destination.getPageReference());
            if (pageIndex != PDFCatalog::INVALID_PAGE_INDEX)
            {
                return PDFInteger(pageIndex);
            }
        }

        const PDFInteger pageIndex = destination.getPageIndex();
        if (pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount()))
        {
            return pageIndex;
        }
    }

    return std::nullopt;
}

void PDFDrawWidgetProxy::alignViewToPagePoint(PDFInteger pageIndex, std::optional<PDFReal> left, std::optional<PDFReal> top)
{
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);
    if (!layoutItem.isValid())
    {
        return;
    }

    const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(layoutItem.pageIndex);
    if (!page)
    {
        return;
    }

    QRectF pageRect = fromDeviceSpace(layoutItem.pageRectMM);
    QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
    QTransform matrix = QTransform(createPagePointToDevicePointMatrix(page, placedRect));

    QPoint delta;
    if (top.has_value())
    {
        QPointF targetPoint = matrix.map(QPointF(left.value_or(page->getMediaBox().left()), top.value()));
        delta.ry() = qRound(-targetPoint.y());
    }

    if (left.has_value())
    {
        QPointF targetPoint = matrix.map(QPointF(left.value(), top.value_or(page->getMediaBox().top())));
        delta.rx() = qRound(-targetPoint.x());
    }

    if (!delta.isNull())
    {
        scrollByPixels(delta);
    }
}

void PDFDrawWidgetProxy::fitToDestinationRectangle(PDFInteger pageIndex, const QRectF& rectangle)
{
    PDFDrawSpaceController::LayoutItem layoutItem = m_controller->getLayoutItemForPage(pageIndex);
    const PDFPage* page = m_controller->getDocument()->getCatalog()->getPage(pageIndex);

    // Rectangle of a destination has its top above its bottom (y axis of the page
    // goes up), so it must be normalized before it is checked.
    const QRectF normalizedRectangle = rectangle.normalized();
    if (!layoutItem.isValid() || !page || !normalizedRectangle.isValid())
    {
        goToPage(pageIndex);
        return;
    }

    QSizeF destinationSizeMM = page->getRectMM(normalizedRectangle).size();
    const PageRotation rotation = page->getPageRotation();
    if (rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270)
    {
        destinationSizeMM.transpose();
    }

    if (destinationSizeMM.isValid() && !qFuzzyIsNull(destinationSizeMM.width()) && !qFuzzyIsNull(destinationSizeMM.height()))
    {
        m_zoomMode = ZoomMode::Custom;
        zoomImpl(getZoomToFitSize(ZoomHint::Fit, destinationSizeMM));
    }

    goToPage(pageIndex);

    // Rectangle is placed to the center of the view
    layoutItem = m_controller->getLayoutItemForPage(pageIndex);
    if (m_widget && layoutItem.isValid())
    {
        QRectF pageRect = fromDeviceSpace(layoutItem.pageRectMM);
        QRectF placedRect = pageRect.translated(m_horizontalOffset - m_layout.blockRect.left(), m_verticalOffset - m_layout.blockRect.top());
        QTransform matrix = QTransform(createPagePointToDevicePointMatrix(page, placedRect));
        const QPointF rectangleCenter = matrix.map(normalizedRectangle.center());
        const QPointF viewCenter = QRectF(m_widget->getDrawWidget()->getWidget()->rect()).center();
        const QPoint delta = (viewCenter - rectangleCenter).toPoint();

        if (!delta.isNull())
        {
            scrollByPixels(delta);
        }
    }
    else
    {
        alignViewToPagePoint(pageIndex, normalizedRectangle.left(), normalizedRectangle.bottom());
    }
}

void PDFDrawWidgetProxy::goToDestination(const PDFDestination& destination)
{
    if (!destination.isValid())
    {
        return;
    }

    const std::optional<PDFInteger> destinationPageIndex = getDestinationPageIndex(destination);
    if (!destinationPageIndex.has_value())
    {
        return;
    }

    const PDFInteger pageIndex = *destinationPageIndex;
    PDFDrawWidgetProxyViewJump viewJump(this);

    switch (destination.getDestinationType())
    {
        case DestinationType::XYZ:
        {
            std::optional<PDFReal> left = destination.hasLeft() ? std::optional<PDFReal>(destination.getLeft()) : std::nullopt;
            std::optional<PDFReal> top = destination.hasTop() ? std::optional<PDFReal>(destination.getTop()) : std::nullopt;

            if ((!left.has_value() || !top.has_value()) && m_widget)
            {
                const QWidget* viewport = m_widget->getDrawWidget()->getWidget();
                const QRect rect = viewport->rect();
                const std::array<QPoint, 4> probePoints =
                {
                    rect.topLeft(),
                    QPoint(rect.center().x(), rect.top()),
                    QPoint(rect.left(), rect.center().y()),
                    rect.center()
                };

                for (const QPoint& probePoint : probePoints)
                {
                    QPointF pagePoint;
                    if (getPageUnderPoint(probePoint, &pagePoint) != -1)
                    {
                        if (!left.has_value())
                        {
                            left = pagePoint.x();
                        }
                        if (!top.has_value())
                        {
                            top = pagePoint.y();
                        }
                        break;
                    }
                }
            }

            if (destination.hasZoom() && destination.getZoom() > 0.0)
            {
                m_zoomMode = ZoomMode::Custom;
                zoomImpl(destination.getZoom());
            }
            else if (m_zoomMode != ZoomMode::Custom)
            {
                applyZoomMode(m_zoomMode, pageIndex);
            }

            goToPage(pageIndex);
            alignViewToPagePoint(pageIndex, left, top);
            break;
        }

        case DestinationType::Fit:
        case DestinationType::FitB:
        {
            applyZoomMode(ZoomMode::Fit, pageIndex);
            goToPage(pageIndex);
            break;
        }

        case DestinationType::FitH:
        case DestinationType::FitBH:
        {
            applyZoomMode(ZoomMode::FitWidth, pageIndex);
            goToPage(pageIndex);
            if (destination.hasTop())
            {
                alignViewToPagePoint(pageIndex, std::nullopt, destination.getTop());
            }
            break;
        }

        case DestinationType::FitV:
        case DestinationType::FitBV:
        {
            applyZoomMode(ZoomMode::FitHeight, pageIndex);
            goToPage(pageIndex);
            if (destination.hasLeft())
            {
                alignViewToPagePoint(pageIndex, destination.getLeft(), std::nullopt);
            }
            break;
        }

        case DestinationType::FitR:
        {
            if (destination.hasLeft() && destination.hasTop() && destination.hasRight() && destination.hasBottom())
            {
                fitToDestinationRectangle(pageIndex, QRectF(QPointF(destination.getLeft(), destination.getTop()),
                                                            QPointF(destination.getRight(), destination.getBottom())));
            }
            else
            {
                goToPage(pageIndex);
            }
            break;
        }

        case DestinationType::Named:
        case DestinationType::Invalid:
        {
            break;
        }
    }
}

void PDFDrawWidgetProxy::performPageCacheClear()
{
    std::vector<PDFInteger> activePage = getActivePages();
    m_compiler->smartClearCache(CACHE_PAGE_EXPIRATION_TIMEOUT, activePage);
}

void PDFDrawWidgetProxy::releasePagesOfHiddenView()
{
    if (m_widget && !m_widget->isVisible())
    {
        m_isHiddenViewReleased = true;
        m_scaledImageCache.clear();
        m_compiler->releasePages();
    }
}

void PDFDrawWidgetProxy::setHiddenViewReleaseTimeout(int timeout)
{
    m_hiddenViewTimer->setInterval(timeout);
}

bool PDFDrawWidgetProxy::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_widget)
    {
        switch (event->type())
        {
            case QEvent::Hide:
                m_hiddenViewTimer->start();
                break;

            case QEvent::Show:
                m_hiddenViewTimer->stop();
                if (m_isHiddenViewReleased)
                {
                    // Pages released, while the view was hidden, are compiled again
                    m_isHiddenViewReleased = false;
                    updateCompilerActivePages();
                }
                break;

            default:
                break;
        }
    }

    return QObject::eventFilter(watched, event);
}

void PDFDrawWidgetProxy::updateCompilerActivePages()
{
    if (m_widget)
    {
        m_compiler->setActivePages(getActivePages());
    }
}

void PDFDrawWidgetProxy::onTextLayoutChanged()
{
    Q_EMIT repaintNeeded();
    Q_EMIT textLayoutChanged();
}

bool PDFDrawWidgetProxy::isBlockMode() const
{
    switch (m_controller->getPageLayout())
    {
        case PageLayout::OneColumn:
        case PageLayout::TwoColumnLeft:
        case PageLayout::TwoColumnRight:
            return false;

        case PageLayout::SinglePage:
        case PageLayout::TwoPagesLeft:
        case PageLayout::TwoPagesRight:
            return true;

        case PageLayout::Custom:
            return m_controller->getBlockCount() > 1;
    }

    Q_ASSERT(false);
    return false;
}

void PDFDrawWidgetProxy::updateRenderer(RendererEngine rendererEngine)
{
    m_rendererEngine = rendererEngine;

    // The rasterizer draws only the thumbnails. Blend2D draws the lines thinner than a tenth
    // of a pixel one pixel wide (the thinnest lines of the main view), which turns dense
    // drawings into dark blobs in the thumbnails. The thumbnails are small, so QPainter,
    // which leaves the thin lines to the antialiasing, is fast enough.
    m_rasterizer->reset(RendererEngine::QPainter);
}

void PDFDrawWidgetProxy::prefetchPages(PDFInteger pageIndex)
{
    // Determine number of pages, which should be prefetched. In case of two or more pages,
    // we need to prefetch more pages (for example, two for two columns/two pages display mode).
    int prefetchCount = 0;
    switch (m_controller->getPageLayout())
    {
        case PageLayout::OneColumn:
        case PageLayout::SinglePage:
            prefetchCount = 1;
            break;

        case PageLayout::TwoPagesLeft:
        case PageLayout::TwoPagesRight:
        case PageLayout::TwoColumnLeft:
        case PageLayout::TwoColumnRight:
            prefetchCount = 2;
            break;

        case PageLayout::Custom:
            prefetchCount = 0;
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    if (const PDFDocument* document = getDocument())
    {
        const PDFInteger pageCount = document->getCatalog()->getPageCount();
        const PDFInteger pageEnd = qMin(pageCount, pageIndex + prefetchCount + 1);
        for (PDFInteger i = pageIndex + 1; i < pageEnd; ++i)
        {
            m_compiler->getCompiledPage(i, PDFAsynchronousPageCompiler::CompileMode::Prefetch);
        }

        // Pages before the current pages are prefetched too, plan sheets are often
        // compared with the previous sheet. Index of the page is the last current page.
        const PDFInteger firstCurrentPage = pageIndex - (prefetchCount - 1);
        for (PDFInteger i = qMax(PDFInteger(0), firstCurrentPage - prefetchCount); i < firstCurrentPage; ++i)
        {
            m_compiler->getCompiledPage(i, PDFAsynchronousPageCompiler::CompileMode::Prefetch);
        }
    }
}

void PDFDrawWidgetProxy::onHorizontalScrollbarValueChanged(int value)
{
    if (!m_updateDisabled && !m_horizontalScrollbar->isHidden())
    {
        setHorizontalOffset(-value);
    }
}

void PDFDrawWidgetProxy::onVerticalScrollbarValueChanged(int value)
{
    if (!m_updateDisabled && !m_verticalScrollbar->isHidden())
    {
        if (isBlockMode())
        {
            setBlockIndex(value);
        }
        else
        {
            setVerticalOffset(-value);
        }
    }
}

void PDFDrawWidgetProxy::setHorizontalOffset(int value)
{
    const PDFInteger horizontalOffset = m_horizontalOffsetRange.bound(value);

    if (m_horizontalOffset != horizontalOffset)
    {
        m_horizontalOffset = horizontalOffset;
        updateHorizontalScrollbarFromOffset();
        Q_EMIT drawSpaceChanged();
    }
}

void PDFDrawWidgetProxy::setVerticalOffset(int value)
{
    const PDFInteger verticalOffset = m_verticalOffsetRange.bound(value);

    if (m_verticalOffset != verticalOffset)
    {
        m_verticalOffset = verticalOffset;
        updateVerticalScrollbarFromOffset();
        Q_EMIT drawSpaceChanged();
    }
}

void PDFDrawWidgetProxy::setBlockIndex(int index)
{
    if (m_currentBlock != index)
    {
        m_currentBlock = static_cast<size_t>(index);
        update();
    }
}

void PDFDrawWidgetProxy::updateHorizontalScrollbarFromOffset()
{
    if (!m_horizontalScrollbar->isHidden())
    {
        PDFBoolGuard guard(m_updateDisabled);
        m_horizontalScrollbar->setValue(-m_horizontalOffset);
    }
}

void PDFDrawWidgetProxy::updateVerticalScrollbarFromOffset()
{
    if (!m_verticalScrollbar->isHidden() && !isBlockMode())
    {
        PDFBoolGuard guard(m_updateDisabled);
        m_verticalScrollbar->setValue(-m_verticalOffset);
    }
}

PDFDrawWidgetProxy::GroupInfo PDFDrawWidgetProxy::getGroupInfo(int groupIndex) const
{
    auto it = m_groupInfos.find(groupIndex);
    if (it != m_groupInfos.cend())
    {
        return it->second;
    }

    return GroupInfo();
}

PDFWidgetAnnotationManager* PDFDrawWidgetProxy::getAnnotationManager() const
{
    return m_widget->getAnnotationManager();
}

PDFRenderer::Features PDFDrawWidgetProxy::getFeatures() const
{
    return m_features;
}

const PDFCMSManager* PDFDrawWidgetProxy::getCMSManager() const
{
    return m_widget->getCMSManager();
}

void PDFDrawWidgetProxy::setFeatures(PDFRenderer::Features features)
{
    if (m_features != features)
    {
        m_compiler->stop(true);
        m_textLayoutCompiler->stop(true);
        m_pagePreviewStore->stop(true);
        m_features = features;
        m_compiler->start();
        m_textLayoutCompiler->start();
        m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::setPreferredMeshResolutionRatio(PDFReal ratio)
{
    if (m_meshQualitySettings.preferredMeshResolutionRatio != ratio)
    {
        m_compiler->stop(true);
        m_pagePreviewStore->stop(true);
        m_meshQualitySettings.preferredMeshResolutionRatio = ratio;
        m_compiler->start();
        m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::setMinimalMeshResolutionRatio(PDFReal ratio)
{
    if (m_meshQualitySettings.minimalMeshResolutionRatio != ratio)
    {
        m_compiler->stop(true);
        m_pagePreviewStore->stop(true);
        m_meshQualitySettings.minimalMeshResolutionRatio = ratio;
        m_compiler->start();
        m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::setColorTolerance(PDFReal colorTolerance)
{
    if (m_meshQualitySettings.tolerance != colorTolerance)
    {
        m_compiler->stop(true);
        m_pagePreviewStore->stop(true);
        m_meshQualitySettings.tolerance = colorTolerance;
        m_compiler->start();
        m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);
        Q_EMIT pageImageChanged(true, { });
    }
}

void PDFDrawWidgetProxy::onColorManagementSystemChanged()
{
    m_compiler->reset();
    m_pagePreviewStore->stop(true);
    m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);
    Q_EMIT pageImageChanged(true, { });
}

void PDFDrawWidgetProxy::onOptionalContentGroupStateChanged()
{
    m_compiler->reset();

    // Previews on the disk are created for the default state of the optional content
    m_isPagePreviewDiskCacheUsable = false;
    m_pagePreviewStore->stop(true);
    m_pagePreviewStore->start(m_isPagePreviewDiskCacheUsable);
    m_textLayoutCompiler->reset();
    Q_EMIT pageImageChanged(true, { });
}

void IDocumentDrawInterface::drawPage(QPainter* painter,
                                      PDFInteger pageIndex,
                                      const PDFPrecompiledPage* compiledPage,
                                      PDFTextLayoutGetter& layoutGetter,
                                      const QTransform& pagePointToDevicePointMatrix,
                                      const pdf::PDFColorConvertor& convertor,
                                      QList<PDFRenderError>& errors) const
{
    Q_UNUSED(painter);
    Q_UNUSED(pageIndex);
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(pagePointToDevicePointMatrix);
    Q_UNUSED(convertor);
    Q_UNUSED(errors);
}

void IDocumentDrawInterface::drawPostRendering(QPainter* painter, QRect rect) const
{
    Q_UNUSED(painter);
    Q_UNUSED(rect);
}

bool IDocumentDrawInterface::isPageContentDrawSuppressed() const
{
    return false;
}

int IDocumentDrawInterface::getDrawPriority() const
{
    return 0;
}

}   // namespace pdf
