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

#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfexecutionpolicy.h"
#include "pdfpagepreviewstore.h"
#include "pdfpagerastercache.h"
#include "pdfprogress.h"
#include "pdfrenderer.h"
#include "pdfpainter.h"
#include "pdffont.h"
#include "pdfconstants.h"
#include "pdfoptionalcontent.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QBuffer>
#include <QElapsedTimer>
#include <QPainter>
#include <QLayout>
#include <QRandomGenerator>
#include <QScrollBar>

class DrawSpaceTest : public QObject
{
    Q_OBJECT

private slots:
    void fitWidthFillsViewportWidth();
    void fitHeightFillsViewportHeight();
    void fitPageFillsViewport();
    void fitIsIndependentOfLogicalSizeZooming();
    void fitDoesNotOscillate();
    void rasterCacheMatrixHasUniformScale();
    void rasterCacheDrawsImageWithoutCompiledPage();
    void rasterCacheKeepsSharpTaskWhileScrolling();
    void heavyPageBecomesSharpAfterZoomAndScroll();
    void displayedPageDoesNotWaitForPausedPreviews();
    void compiledPageSharesEqualClipsAndPens();
    void clipsOfViewportsAreSetOnlyWhenNeeded();
    void documentDoesNotHoldSourceData();
    void thinLinesOfThumbnailsAreLight();
    void textLayoutIsCancelledByDocumentChange();
    void zoomBoxFitsAndCentersRectangle();
    void zoomBoxToolZoomsByDrag();
    void zoomKeepsCenterOfView();
    void arrowKeysScrollZoomedSheet();
    void mostVisiblePage();
    void compiledPagesOfAllViewsShareLimit();
    void hiddenViewReleasesCompiledPages();
};

struct DrawSpaceFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFProgress progress{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};

    explicit DrawSpaceFixture(pdf::PDFDocument doc, pdf::PageLayout pageLayout, QSize size) :
        document(std::move(doc))
    {
        widget.resize(size);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});
        widget.getDrawWidgetProxy()->setPageLayout(pageLayout);
        settle();
    }

    ~DrawSpaceFixture()
    {
        widget.setDocument(pdf::PDFModifiedDocument(), {});
    }

    /// The widget is never shown, so the grid layout must be activated by hand.
    /// Showing or hiding a scrollbar resizes the draw widget, which recalculates
    /// the draw space again - a few rounds are needed before the sizes settle.
    void settle()
    {
        for (int i = 0; i < 4; ++i)
        {
            widget.layout()->activate();
            widget.getDrawWidgetProxy()->update();
        }
    }

    void performOperation(pdf::PDFDrawWidgetProxy::Operation operation)
    {
        widget.getDrawWidgetProxy()->performOperation(operation);
        settle();
    }

    /// Returns the area which is really available for the pages, i.e. the widget
    /// decreased by the scrollbars which are visible.
    QSize getAvailableSize() const
    {
        QSize size = widget.size();

        if (!widget.getVerticalScrollbar()->isHidden())
        {
            size.rwidth() -= widget.getVerticalScrollbar()->sizeHint().width();
        }

        if (!widget.getHorizontalScrollbar()->isHidden())
        {
            size.rheight() -= widget.getHorizontalScrollbar()->sizeHint().height();
        }

        return size;
    }

    /// Returns the size of the first page in pixels, as it is displayed now
    QSizeF getPageSizeInPixels() const
    {
        const pdf::PDFDrawWidgetProxy* proxy = widget.getDrawWidgetProxy();
        const QSizeF pageSizeMM = document.getCatalog()->getPage(0)->getRotatedMediaBoxMM().size();

        return QSizeF(proxy->transformDeviceSpaceToPixel(pageSizeMM.width()),
                      proxy->transformDeviceSpaceToPixel(pageSizeMM.height()));
    }
};

static pdf::PDFDocument createDocument(int pageCount)
{
    pdf::PDFDocumentBuilder builder;

    for (int i = 0; i < pageCount; ++i)
    {
        // A4 portrait, in the default user space units (1/72 inch)
        builder.appendPage(QRectF(0, 0, 595, 842));
    }

    return builder.build();
}

// The fit must use the whole available area. A tolerance of a few pixels covers
// the margin which keeps the rounding of the page rectangles from making a
// scrollbar appear.
static constexpr qreal FIT_TOLERANCE = 3.0;

#define QVERIFY_FITS(actual, available) \
    do { \
        QVERIFY2((actual) <= (available), \
                 qPrintable(QString("%1 does not fit into %2").arg(actual).arg(available))); \
        QVERIFY2((actual) >= (available) - FIT_TOLERANCE, \
                 qPrintable(QString("%1 wastes too much of %2").arg(actual).arg(available))); \
    } while (false)

void DrawSpaceTest::fitWidthFillsViewportWidth()
{
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::OneColumn, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);

    QVERIFY_FITS(fixture.getPageSizeInPixels().width(), fixture.getAvailableSize().width());
}

void DrawSpaceTest::fitHeightFillsViewportHeight()
{
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::OneColumn, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitHeight);

    QVERIFY_FITS(fixture.getPageSizeInPixels().height(), fixture.getAvailableSize().height());
}

void DrawSpaceTest::fitPageFillsViewport()
{
    // Single page layout uses the vertical scrollbar to switch the pages, so its
    // space must be reserved by the fit even though nothing overflows vertically.
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::SinglePage, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);

    const QSizeF pageSize = fixture.getPageSizeInPixels();
    const QSize availableSize = fixture.getAvailableSize();

    QVERIFY(pageSize.width() <= availableSize.width());
    QVERIFY(pageSize.height() <= availableSize.height());

    // The page is higher than wide, so the height is the limiting dimension
    QVERIFY_FITS(pageSize.height(), availableSize.height());

    // No page of the document may be clipped horizontally
    QVERIFY(fixture.widget.getHorizontalScrollbar()->isHidden());
}

void DrawSpaceTest::fitIsIndependentOfLogicalSizeZooming()
{
    // The zoom hint and the page layout must derive the pixel per millimeter ratio
    // from the same place. When they do not (issue #391 - the layout used the primary
    // screen, while the hint used the screen of the widget), the fitted page does not
    // fill the viewport. Logical size zooming changes that ratio, so it detects the
    // two sources of truth without a second monitor.
    for (bool logicalSizeZooming : { false, true })
    {
        DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::OneColumn, QSize(800, 600));

        pdf::PDFRenderer::Features features = fixture.widget.getDrawWidgetProxy()->getFeatures();
        features.setFlag(pdf::PDFRenderer::LogicalSizeZooming, logicalSizeZooming);
        fixture.widget.getDrawWidgetProxy()->setFeatures(features);
        fixture.settle();

        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);

        QVERIFY_FITS(fixture.getPageSizeInPixels().width(), fixture.getAvailableSize().width());
    }
}

void DrawSpaceTest::fitDoesNotOscillate()
{
    // The fit reserves the space of the scrollbars which will become visible. The
    // reservation must not be derived from the scrollbars which are visible right
    // now - the zoom would keep switching between the two states forever.
    DrawSpaceFixture fixture(createDocument(3), pdf::PageLayout::SinglePage, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);

    const pdf::PDFReal zoom = fixture.widget.getDrawWidgetProxy()->getZoom();

    for (int i = 0; i < 5; ++i)
    {
        fixture.widget.layout()->activate();
        fixture.widget.getDrawWidgetProxy()->update();
        QCOMPARE(fixture.widget.getDrawWidgetProxy()->getZoom(), zoom);
    }
}

void DrawSpaceTest::rasterCacheMatrixHasUniformScale()
{
    using Cache = pdf::PDFAsynchronousPageRasterCache;

    // Page of 2592 x 1728 points placed into 1618 x 1079 pixels - the size is rounded
    // to whole pixels, so the scales differ a little. They are unified and the page is
    // shrunk around the center of the placed page by less than a pixel.
    const QSize pageSize(1618, 1079);
    const QTransform matrix(1618.0 / 2592.0, 0.0, 0.0, -1079.0 / 1728.0, 0.0, 1079.0);
    const QTransform uniform = Cache::createUniformScaleMatrix(matrix, pageSize);

    QCOMPARE(uniform.type(), QTransform::TxScale);
    QCOMPARE(uniform.m11(), -uniform.m22());
    QCOMPARE(uniform.m11(), qMin(matrix.m11(), -matrix.m22()));

    const QRectF placedPage(QPointF(0.0, 0.0), QSizeF(pageSize));
    const QRectF mappedPage = uniform.mapRect(QRectF(0.0, 0.0, 2592.0, 1728.0));
    QVERIFY(placedPage.adjusted(-1.0e-6, -1.0e-6, 1.0e-6, 1.0e-6).contains(mappedPage));
    QVERIFY(placedPage.width() - mappedPage.width() < 1.0);
    QVERIFY(placedPage.height() - mappedPage.height() < 1.0);
    QVERIFY(qAbs(mappedPage.center().x() - placedPage.center().x()) < 1.0e-6);
    QVERIFY(qAbs(mappedPage.center().y() - placedPage.center().y()) < 1.0e-6);

    // Page rotated by a quarter turn
    const QSize rotatedPageSize(1079, 1618);
    const QTransform rotatedMatrix(0.0, 1618.0 / 2592.0, 1079.0 / 1728.0, 0.0, 0.0, 0.0);
    const QTransform rotatedUniform = Cache::createUniformScaleMatrix(rotatedMatrix, rotatedPageSize);

    QCOMPARE(rotatedUniform.m11(), 0.0);
    QCOMPARE(rotatedUniform.m22(), 0.0);
    QCOMPARE(rotatedUniform.m12(), rotatedUniform.m21());
    QCOMPARE(rotatedUniform.m12(), qMin(rotatedMatrix.m12(), rotatedMatrix.m21()));

    const QRectF rotatedPlacedPage(QPointF(0.0, 0.0), QSizeF(rotatedPageSize));
    const QRectF rotatedMappedPage = rotatedUniform.mapRect(QRectF(0.0, 0.0, 2592.0, 1728.0));
    QVERIFY(rotatedPlacedPage.adjusted(-1.0e-6, -1.0e-6, 1.0e-6, 1.0e-6).contains(rotatedMappedPage));
    QVERIFY(rotatedPlacedPage.height() - rotatedMappedPage.height() < 1.0);

    // Uniform matrix, really different scales and a general rotation are kept
    const QTransform alreadyUniform(0.5, 0.0, 0.0, -0.5, 0.0, 864.0);
    QCOMPARE(Cache::createUniformScaleMatrix(alreadyUniform, QSize(1296, 864)), alreadyUniform);

    const QTransform stretched(0.5, 0.0, 0.0, -0.75, 0.0, 1296.0);
    QCOMPARE(Cache::createUniformScaleMatrix(stretched, QSize(1296, 1296)), stretched);

    QTransform rotated;
    rotated.rotate(30.0);
    QCOMPARE(Cache::createUniformScaleMatrix(rotated, QSize(1000, 1000)), rotated);
}

/// Synthetic heavy plan sheet and helpers of the tests of the sharp page images
class HeavyPageTestHelper
{
public:
    HeavyPageTestHelper() = delete;

    /// Creates a document of three Architect D sheets (2592 x 1728 points). The middle
    /// sheet is heavy, similar to a lighting plan with photos: large images with soft
    /// masks in the upper part, page transparency group, vector schedule at the bottom.
    /// The other sheets are light - they are prefetched, when the heavy sheet is displayed.
    static pdf::PDFDocument createDocument()
    {
        QByteArray file = "%PDF-1.7\n";
        std::vector<qint64> offsets;
        QRandomGenerator random(20261120);

        auto addObject = [&](const QByteArray& dictionary, const QByteArray& streamData)
        {
            offsets.push_back(file.size());
            file += QByteArray::number(qint64(offsets.size())) + " 0 obj\n" + dictionary;
            if (!streamData.isNull())
            {
                file += "\nstream\n" + streamData + "\nendstream";
            }
            file += "\nendobj\n";
            return qint64(offsets.size());
        };

        // Image of random cells of 3 x 3 pixels - any rescaled preview differs from it a lot
        auto createImageData = [&](int width, int height, int components)
        {
            QByteArray data(width * height * components, Qt::Uninitialized);
            std::vector<quint8> cells(((width + 2) / 3) * components);
            for (int y = 0; y < height; ++y)
            {
                if (y % 3 == 0)
                {
                    for (quint8& value : cells)
                    {
                        value = quint8(random.bounded(256));
                    }
                }

                for (int x = 0; x < width; ++x)
                {
                    for (int c = 0; c < components; ++c)
                    {
                        data[(y * width + x) * components + c] = char(cells[(x / 3) * components + c]);
                    }
                }
            }
            return data;
        };

        auto addImage = [&](int width, int height)
        {
            QByteArray maskData(width * height, Qt::Uninitialized);
            for (int y = 0; y < height; ++y)
            {
                for (int x = 0; x < width; ++x)
                {
                    maskData[y * width + x] = char(160 + (95 * x) / width);
                }
            }

            const QByteArray size = "/Width " + QByteArray::number(width) + " /Height " + QByteArray::number(height);
            const qint64 mask = addObject("<< /Type /XObject /Subtype /Image " + size + " /ColorSpace /DeviceGray /BitsPerComponent 8 /Length " + QByteArray::number(maskData.size()) + " >>", maskData);
            const QByteArray imageData = createImageData(width, height, 3);
            return addObject("<< /Type /XObject /Subtype /Image " + size + " /ColorSpace /DeviceRGB /BitsPerComponent 8 /SMask " + QByteArray::number(mask) + " 0 R /Length " + QByteArray::number(imageData.size()) + " >>", imageData);
        };

        auto addPage = [&](const QByteArray& content, const std::vector<qint64>& images)
        {
            QByteArray xobjects;
            for (size_t i = 0; i < images.size(); ++i)
            {
                xobjects += "/Im" + QByteArray::number(qint64(i)) + " " + QByteArray::number(images[i]) + " 0 R ";
            }

            const qint64 contents = addObject("<< /Length " + QByteArray::number(content.size()) + " >>", content);
            return addObject("<< /Type /Page /Parent 1 0 R /MediaBox [0 0 2592 1728] /Group << /S /Transparency /CS /DeviceRGB >> /Resources << /XObject << " + xobjects + ">> >> /Contents " + QByteArray::number(contents) + " 0 R >>", QByteArray());
        };

        // Object 1 is the page tree, it is written at the end
        offsets.push_back(0);

        // Vector schedule - grid of thin lines at the bottom of the sheet
        QByteArray schedule = "q 0 0 0 RG 0.5 w\n";
        for (int row = 0; row <= 20; ++row)
        {
            schedule += "100 " + QByteArray::number(60 + row * 16) + " m 2492 " + QByteArray::number(60 + row * 16) + " l\n";
        }
        for (int column = 0; column <= 24; ++column)
        {
            schedule += QByteArray::number(100 + column * 99.6, 'f', 1) + " 60 m " + QByteArray::number(100 + column * 99.6, 'f', 1) + " 380 l\n";
        }
        schedule += "S Q\n";

        // Heavy sheet - strips of images over the whole width of the sheet
        std::vector<qint64> heavyImages;
        QByteArray heavyContent;
        for (int i = 0; i < 6; ++i)
        {
            heavyImages.push_back(addImage(1728, 160));
            heavyContent += "q 2592 0 0 200 0 " + QByteArray::number(1500 - i * 200) + " cm /Im" + QByteArray::number(i) + " Do Q\n";
        }
        heavyContent += schedule;

        std::vector<qint64> lightImages = { addImage(120, 120) };
        const QByteArray lightContent = "q 600 0 0 600 996 800 cm /Im0 Do Q\n" + schedule;

        const qint64 page0 = addPage(lightContent, lightImages);
        const qint64 page1 = addPage(heavyContent, heavyImages);
        const qint64 page2 = addPage(lightContent, lightImages);

        offsets[0] = file.size();
        file += "1 0 obj\n<< /Type /Pages /Count 3 /Kids [" + QByteArray::number(page0) + " 0 R " + QByteArray::number(page1) + " 0 R " + QByteArray::number(page2) + " 0 R] >>\nendobj\n";
        const qint64 catalog = addObject("<< /Type /Catalog /Pages 1 0 R >>", QByteArray());

        const qint64 xrefOffset = file.size();
        file += "xref\n0 " + QByteArray::number(qint64(offsets.size() + 1)) + "\n0000000000 65535 f \n";
        for (qint64 offset : offsets)
        {
            file += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        }
        file += "trailer\n<< /Size " + QByteArray::number(qint64(offsets.size() + 1)) + " /Root " + QByteArray::number(catalog) + " 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";

        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        pdf::PDFDocument document = reader.readFromBuffer(file);
        Q_ASSERT(reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK);
        return document;
    }

    /// Mean absolute difference of the color channels of two images of the same size
    static double getMeanDifference(const QImage& left, const QImage& right)
    {
        Q_ASSERT(left.size() == right.size());

        const QImage leftImage = left.convertToFormat(QImage::Format_RGB32);
        const QImage rightImage = right.convertToFormat(QImage::Format_RGB32);

        qint64 sum = 0;
        for (int y = 0; y < leftImage.height(); ++y)
        {
            const QRgb* leftLine = reinterpret_cast<const QRgb*>(leftImage.constScanLine(y));
            const QRgb* rightLine = reinterpret_cast<const QRgb*>(rightImage.constScanLine(y));
            for (int x = 0; x < leftImage.width(); ++x)
            {
                sum += qAbs(qRed(leftLine[x]) - qRed(rightLine[x])) +
                       qAbs(qGreen(leftLine[x]) - qGreen(rightLine[x])) +
                       qAbs(qBlue(leftLine[x]) - qBlue(rightLine[x]));
            }
        }

        return double(sum) / double(3LL * leftImage.width() * leftImage.height());
    }

    /// Processes events until the condition holds, returns false on a timeout
    template<typename Condition>
    static bool waitFor(Condition condition, int timeout = 30000)
    {
        QElapsedTimer timer;
        timer.start();

        while (!condition())
        {
            if (timer.elapsed() > timeout)
            {
                return false;
            }

            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }

        return true;
    }
};

/// Page view over the synthetic heavy sheet. The page view is painted into an image,
/// with the painter of the page view (raster cache path), as the draw widget does it.
struct HeavyPageFixture
{
    static constexpr pdf::PDFInteger HEAVY_PAGE = 1;

    DrawSpaceFixture fixture;
    pdf::PDFDrawWidgetProxy* proxy;
    pdf::PDFAsynchronousPageCompiler* compiler;
    pdf::PDFAsynchronousPageRasterCache* rasterCache;

    HeavyPageFixture() :
        fixture(HeavyPageTestHelper::createDocument(), pdf::PageLayout::SinglePage, QSize(1000, 800)),
        proxy(fixture.widget.getDrawWidgetProxy()),
        compiler(proxy->getCompiler()),
        rasterCache(proxy->getPageRasterCache())
    {

    }

    QRect getViewRect() const { return fixture.widget.getDrawWidget()->getWidget()->rect(); }

    /// Paints the page view as the draw widget does
    QImage paint()
    {
        QImage image(getViewRect().size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::gray);
        QPainter painter(&image);
        proxy->draw(&painter, getViewRect());
        painter.end();
        return image;
    }

    /// Paints the page view directly from the compiled pages, without the raster
    /// cache (as a magnifier does it) - this is the sharp reference image.
    QImage paintReference()
    {
        QImage image(getViewRect().size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::gray);
        QPainter painter(&image);
        painter.setWorldTransform(QTransform::fromScale(1.0, 1.0 + 1.0e-9));
        proxy->draw(&painter, getViewRect());
        painter.end();
        return image;
    }

    /// Prefetches the neighbouring pages, as the main window does after
    /// each change of the visible area.
    void prefetch()
    {
        std::vector<pdf::PDFInteger> currentPages = proxy->getPagesIntersectingRect(getViewRect());
        if (!currentPages.empty())
        {
            proxy->prefetchPages(currentPages.back());
        }
    }

    /// Paints the page view and prefetches the neighbouring pages again and again, whenever
    /// the page view asks for a repaint (a page has been compiled, an image has been
    /// rasterized), as the draw widget and the main window do it, until all the work is
    /// done. Returns the last painted image, or a null image, if the work never ends.
    QImage paintUntilIdle()
    {
        bool isDirty = true;
        QMetaObject::Connection repaintConnection = QObject::connect(proxy, &pdf::PDFDrawWidgetProxy::repaintNeeded, [&isDirty]() { isDirty = true; });
        QMetaObject::Connection pageConnection = QObject::connect(proxy, &pdf::PDFDrawWidgetProxy::pageImageChanged, [&isDirty]() { isDirty = true; });

        QImage image;
        QElapsedTimer timer;
        timer.start();

        while (true)
        {
            if (timer.elapsed() > 60000)
            {
                image = QImage();
                break;
            }

            if (isDirty)
            {
                isDirty = false;
                image = paint();
                prefetch();
            }

            if (!compiler->hasPendingTasks() && !rasterCache->hasPendingRequests())
            {
                // Results of the work are delivered by queued signals
                QCoreApplication::processEvents();
                if (!isDirty)
                {
                    break;
                }
            }

            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        }

        QObject::disconnect(repaintConnection);
        QObject::disconnect(pageConnection);
        return image;
    }
};

void DrawSpaceTest::heavyPageBecomesSharpAfterZoomAndScroll()
{
    using DrawResult = pdf::PDFAsynchronousPageRasterCache::DrawResult;
    using CompileMode = pdf::PDFAsynchronousPageCompiler::CompileMode;

    HeavyPageFixture heavy;
    heavy.fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
    heavy.proxy->goToPage(HeavyPageFixture::HEAVY_PAGE);
    heavy.fixture.settle();
    QCOMPARE(heavy.proxy->getPagesIntersectingRect(heavy.getViewRect()), std::vector<pdf::PDFInteger>{ HeavyPageFixture::HEAVY_PAGE });

    // Measure the compiled pages - the cache of the compiler is then made smaller than
    // the heavy page, but larger than the light pages, as with the 512 MB cache and a
    // real sheet with hundreds of megabytes of images.
    QVERIFY(!heavy.paintUntilIdle().isNull());
    QVERIFY(HeavyPageTestHelper::waitFor([&heavy]()
    {
        heavy.compiler->getCompiledPage(0, CompileMode::Persistent);
        heavy.compiler->getCompiledPage(HeavyPageFixture::HEAVY_PAGE, CompileMode::Persistent);
        return !heavy.compiler->hasPendingTasks() &&
               heavy.compiler->getCompiledPage(0, CompileMode::None) &&
               heavy.compiler->getCompiledPage(HeavyPageFixture::HEAVY_PAGE, CompileMode::None);
    }));

    const qint64 heavyCost = heavy.compiler->getCompiledPage(HeavyPageFixture::HEAVY_PAGE, CompileMode::None)->getMemoryConsumptionEstimate();
    const qint64 lightCost = heavy.compiler->getCompiledPage(0, CompileMode::None)->getMemoryConsumptionEstimate();
    const qint64 cacheLimit = heavyCost * 3 / 4;
    QVERIFY2(lightCost < cacheLimit / 2, qPrintable(QString("heavy %1, light %2").arg(heavyCost).arg(lightCost)));

    heavy.compiler->setCacheLimit(cacheLimit);
    heavy.compiler->reset();
    heavy.rasterCache->clear();

    // Initial zoom - the sharp image is drawn
    QImage image = heavy.paintUntilIdle();
    QVERIFY(!image.isNull());
    QCOMPARE(heavy.rasterCache->getLastDrawResult(HeavyPageFixture::HEAVY_PAGE), DrawResult::Exact);

    auto verifySharp = [&heavy](const QImage& painted, const QImage& preview, const char* step)
    {
        const QImage reference = heavy.paintReference();
        const double sharpDifference = HeavyPageTestHelper::getMeanDifference(painted, reference);
        const double previewDifference = preview.isNull() ? 0.0 : HeavyPageTestHelper::getMeanDifference(preview, reference);
        const QString message = QString("%1: difference of the painted image %2, of the preview %3").arg(step).arg(sharpDifference).arg(previewDifference);
        QVERIFY2(heavy.rasterCache->getLastDrawResult(HeavyPageFixture::HEAVY_PAGE) == DrawResult::Exact, qPrintable(message));
        QVERIFY2(preview.isNull() || sharpDifference * 4.0 < previewDifference, qPrintable(message));
        QVERIFY2(sharpDifference < 3.0, qPrintable(message));

        // Heavy page stays compiled, prefetch of the neighbouring pages never removes it
        QVERIFY2(heavy.compiler->getCompiledPage(HeavyPageFixture::HEAVY_PAGE, CompileMode::None), qPrintable(message));
    };

    // Zoom to 113 % - the first painting is the scaled preview of the previous zoom,
    // then the sharp image replaces it and stays there, also after the prefetch.
    heavy.proxy->zoom(1.13);
    heavy.fixture.settle();
    const QImage zoomPreview = heavy.paint();
    QCOMPARE(heavy.rasterCache->getLastDrawResult(HeavyPageFixture::HEAVY_PAGE), DrawResult::Preview);

    image = heavy.paintUntilIdle();
    QVERIFY(!image.isNull());
    verifySharp(image, zoomPreview, "zoom");

    // Neighbouring pages have been compiled, but they were not kept, because they
    // don't fit into the cache together with the heavy page. They are not compiled again.
    QVERIFY(!heavy.compiler->getCompiledPage(0, CompileMode::None));
    QVERIFY(!heavy.compiler->getCompiledPage(2, CompileMode::None));
    heavy.prefetch();
    QVERIFY(!heavy.compiler->hasPendingTasks());

    // Scroll - the image of the whole page is reused, it is never replaced by a preview
    for (const QPoint offset : { QPoint(0, -300), QPoint(-400, 0), QPoint(250, 120) })
    {
        const QPoint scrolled = heavy.proxy->scrollByPixels(offset);
        QVERIFY(scrolled != QPoint());
        heavy.paint();
        QCOMPARE(heavy.rasterCache->getLastDrawResult(HeavyPageFixture::HEAVY_PAGE), DrawResult::Exact);

        image = heavy.paintUntilIdle();
        QVERIFY(!image.isNull());
        verifySharp(image, QImage(), "scroll");
    }
}

void DrawSpaceTest::rasterCacheDrawsImageWithoutCompiledPage()
{
    using Cache = pdf::PDFAsynchronousPageRasterCache;

    HeavyPageFixture heavy;
    QVERIFY(HeavyPageTestHelper::waitFor([&heavy]() { heavy.compiler->getCompiledPage(0, pdf::PDFAsynchronousPageCompiler::CompileMode::Persistent); return !heavy.compiler->hasPendingTasks(); }));
    QCoreApplication::processEvents();

    Cache cache(nullptr);
    Cache::PageDrawParameters parameters;
    parameters.pageIndex = 0;
    parameters.page = heavy.compiler->getCompiledPageShared(0, pdf::PDFAsynchronousPageCompiler::CompileMode::None);
    QVERIFY(parameters.page);
    parameters.contentGeneration = heavy.compiler->getCacheGeneration();
    parameters.cropBox = QRectF(0, 0, 2592, 1728);
    parameters.pageSize = QSize(1296, 864);
    parameters.pageToLocal = QTransform(0.5, 0.0, 0.0, -0.5, 0.0, 864.0);
    parameters.visibleRegion = QRect(0, 0, 1296, 600);
    parameters.paperColor = Qt::white;

    QImage image(1296, 864, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);

    QSignalSpy spy(&cache, &Cache::imageReady);
    QVERIFY(!cache.drawPage(&painter, parameters));
    QVERIFY(cache.hasPendingRequests());
    QVERIFY(spy.wait(30000));

    // Compiled page has been removed from the cache of the compiler - the
    // image of the same generation is still exact and it is drawn.
    parameters.page.reset();
    QVERIFY(cache.drawPage(&painter, parameters));
    QCOMPARE(cache.getLastDrawResult(0), Cache::DrawResult::Exact);
    QVERIFY(!cache.hasPendingRequests());

    // Other zoom without the compiled page - the image is drawn as a preview,
    // nothing can be rasterized until the page is compiled again.
    Cache::PageDrawParameters zoomed = parameters;
    zoomed.pageToLocal = QTransform(0.565, 0.0, 0.0, -0.565, 0.0, 976.32);
    zoomed.pageSize = QSize(1464, 976);
    QVERIFY(cache.drawPage(&painter, zoomed));
    QCOMPARE(cache.getLastDrawResult(0), Cache::DrawResult::Preview);
    QVERIFY(!cache.hasPendingRequests());

    // Content of other generation is only a preview
    Cache::PageDrawParameters changed = parameters;
    changed.contentGeneration = parameters.contentGeneration + 1;
    QVERIFY(cache.drawPage(&painter, changed));
    QCOMPARE(cache.getLastDrawResult(0), Cache::DrawResult::Preview);

    painter.end();
}

void DrawSpaceTest::rasterCacheKeepsSharpTaskWhileScrolling()
{
    using Cache = pdf::PDFAsynchronousPageRasterCache;

    HeavyPageFixture heavy;
    QVERIFY(HeavyPageTestHelper::waitFor([&heavy]() { heavy.compiler->getCompiledPage(0, pdf::PDFAsynchronousPageCompiler::CompileMode::Persistent); return !heavy.compiler->hasPendingTasks(); }));
    QCoreApplication::processEvents();

    // Page larger than the limit of the image of a whole page - only
    // the neighbourhood of the visible area is rasterized.
    const QSize pageSize(9072, 6048);
    QVERIFY(qint64(pageSize.width()) * pageSize.height() > Cache::MAXIMAL_FULL_PAGE_PIXELS);

    Cache cache(nullptr);
    Cache::PageDrawParameters parameters;
    parameters.pageIndex = 0;
    parameters.page = heavy.compiler->getCompiledPageShared(0, pdf::PDFAsynchronousPageCompiler::CompileMode::None);
    QVERIFY(parameters.page);
    parameters.contentGeneration = heavy.compiler->getCacheGeneration();
    parameters.cropBox = QRectF(0, 0, 2592, 1728);
    parameters.pageSize = pageSize;
    parameters.pageToLocal = QTransform(3.5, 0.0, 0.0, -3.5, 0.0, 6048.0);
    parameters.visibleRegion = QRect(3000, 2000, 1000, 800);
    parameters.paperColor = Qt::white;

    QImage image(1000, 800, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);

    QSignalSpy spy(&cache, &Cache::imageReady);
    cache.drawPage(&painter, parameters);
    QVERIFY(cache.hasPendingRequests());

    // Scroll during the rasterization - the visible area still intersects the
    // rasterized area, so the sharp image of the current zoom is not cancelled.
    Cache::PageDrawParameters scrolledParameters = parameters;
    scrolledParameters.visibleRegion.translate(700, 300);
    cache.drawPage(&painter, scrolledParameters);

    QVERIFY(spy.wait(30000));

    // Image of the first request is finished - it covers the area of the first request
    QVERIFY(cache.drawPage(&painter, parameters));
    QCOMPARE(cache.getLastDrawResult(0), Cache::DrawResult::Exact);

    // Scrolled area is only partially covered, the rest is requested now
    QVERIFY(cache.drawPage(&painter, scrolledParameters));
    QCOMPARE(cache.getLastDrawResult(0), Cache::DrawResult::Preview);
    QVERIFY(cache.hasPendingRequests());
    QVERIFY(spy.wait(30000));
    QVERIFY(cache.drawPage(&painter, scrolledParameters));
    QCOMPARE(cache.getLastDrawResult(0), Cache::DrawResult::Exact);

    painter.end();
}

/// Helper functions of the test of the paused page previews
class PausedPreviewTestHelper
{
public:
    PausedPreviewTestHelper() = delete;

    static constexpr int IMAGE_SIZE = 1400;
    static constexpr int IMAGE_COUNT = 40;

    /// Creates a document of a single sheet, on which an image is drawn several times. The image
    /// has a decode array, so its rows are converted by the generic (slow) path, in the threads
    /// of the thread pool of the execution policy - the page is processed mostly there.
    static pdf::PDFDocument createDocument()
    {
        QByteArray imageData(IMAGE_SIZE * IMAGE_SIZE * 3, Qt::Uninitialized);
        for (int i = 0; i < imageData.size(); ++i)
        {
            imageData[i] = char(200 + (i % 7) * 8);
        }

        QByteArray content;
        for (int i = 0; i < IMAGE_COUNT; ++i)
        {
            content += "q 300 0 0 300 " + QByteArray::number(60 + (i % 8) * 310) + " " + QByteArray::number(80 + (i / 8) * 310) + " cm /Im0 Do Q\n";
        }

        const std::vector<QByteArray> objects =
        {
            "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
            "<< /Type /Catalog /Pages 1 0 R >>",
            "<< /Type /Page /Parent 1 0 R /MediaBox [0 0 2592 1728] /Resources << /XObject << /Im0 5 0 R >> >> /Contents 4 0 R >>",
            "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream",
            "<< /Type /XObject /Subtype /Image /Width " + QByteArray::number(IMAGE_SIZE) + " /Height " + QByteArray::number(IMAGE_SIZE) +
            " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Decode [1 0 1 0 1 0] /Length " + QByteArray::number(imageData.size()) + " >>\nstream\n" + imageData + "\nendstream"
        };

        QByteArray file = "%PDF-1.7\n";
        std::vector<qint64> offsets;
        for (size_t i = 0; i < objects.size(); ++i)
        {
            offsets.push_back(file.size());
            file += QByteArray::number(qint64(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }

        const qint64 xrefOffset = file.size();
        file += "xref\n0 " + QByteArray::number(qint64(offsets.size() + 1)) + "\n0000000000 65535 f \n";
        for (qint64 offset : offsets)
        {
            file += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        }
        file += "trailer\n<< /Size " + QByteArray::number(qint64(offsets.size() + 1)) + " /Root 2 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";

        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        pdf::PDFDocument document = reader.readFromBuffer(file);
        Q_ASSERT(reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK);
        return document;
    }

    /// Returns true, if the images of the sheet (they are dark) are painted in the image
    static bool hasPageContent(const QImage& image)
    {
        int darkPixels = 0;
        for (int y = 0; y < image.height(); y += 2)
        {
            const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            for (int x = 0; x < image.width(); x += 2)
            {
                if (qRed(line[x]) < 80 && qGreen(line[x]) < 80 && qBlue(line[x]) < 80)
                {
                    ++darkPixels;
                }
            }
        }

        return darkPixels > 500;
    }
};

void DrawSpaceTest::displayedPageDoesNotWaitForPausedPreviews()
{
    // The previews of the pages are created in the background, and they are paused, while the
    // page view waits for the displayed pages. Rows of the images are converted in the threads
    // of the thread pool shared with the compiler of the displayed pages. If the pause blocked
    // these threads, the displayed page would appear only after the safety timeout of the
    // pause (BACKGROUND_WORK_RESUME_TIMEOUT, 10 seconds) - this was the slow opening of the
    // lighting plans with large images.
    if (!pdf::PDFPagePreviewStore::isEnabled())
    {
        QSKIP("Page previews are disabled.");
    }

    using Policy = pdf::PDFExecutionPolicy;
    auto strategyGuard = qScopeGuard([]() { Policy::setStrategy(Policy::Strategy::PageMultithreaded); });
    Policy::setStrategy(Policy::Strategy::AlwaysMultithreaded);

    // Previews are created only for a document with the shared ownership
    pdf::PDFDocumentPointer document(new pdf::PDFDocument(PausedPreviewTestHelper::createDocument()));

    pdf::PDFCMSManager cms(nullptr);
    pdf::PDFProgress progress(nullptr);
    pdf::PDFWidget widget(&cms, pdf::RendererEngine::QPainter, nullptr);
    widget.resize(1000, 800);

    pdf::PDFDrawWidgetProxy* proxy = widget.getDrawWidgetProxy();
    proxy->setProgress(&progress);
    widget.setDocument(pdf::PDFModifiedDocument(document, nullptr), {});
    proxy->setPageLayout(pdf::PageLayout::SinglePage);
    for (int i = 0; i < 4; ++i)
    {
        widget.layout()->activate();
        proxy->update();
    }
    proxy->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);

    const QRect viewRect = widget.getDrawWidget()->getWidget()->rect();
    auto paint = [&]()
    {
        QImage image(viewRect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::gray);
        QPainter painter(&image);
        proxy->draw(&painter, viewRect);
        painter.end();
        return image;
    };

    // Let the worker of the previews start with the sheet, then the page view asks for it
    QTest::qWait(300);

    QElapsedTimer timer;
    timer.start();

    const bool isDisplayed = HeavyPageTestHelper::waitFor([&]() { return PausedPreviewTestHelper::hasPageContent(paint()); }, 20000);
    const qint64 elapsed = timer.elapsed();

    widget.setDocument(pdf::PDFModifiedDocument(), {});

    QVERIFY(isDisplayed);
    QVERIFY2(elapsed < 7000, qPrintable(QString("The displayed page was painted after %1 ms.").arg(elapsed)));
}

class CompiledPageMemoryTestHelper
{
public:
    CompiledPageMemoryTestHelper() = delete;

    static constexpr int OBJECT_COUNT = 2000;

    /// Creates a single page document (400 x 400 points), whose content is drawn as
    /// a plan sheet exported from a CAD program: each object is enclosed in its own
    /// graphic state, sets its pen and is clipped by the rectangle of the viewport
    /// (100, 100) - (300, 300). Each line starts inside of the viewport and ends
    /// outside of it. If \p equalClips is false, the clip rectangles and the widths
    /// of the lines differ slightly.
    static QByteArray createFile(bool equalClips)
    {
        QByteArray content;
        for (int i = 0; i < OBJECT_COUNT; ++i)
        {
            const double offset = equalClips ? 0.0 : i * 0.0001;
            const int x = 110 + (i * 7) % 180;
            const int y = 110 + (i * 13) % 180;
            content += QString("q %1 %1 200 200 re W n 1 0 0 RG %6 w %2 %3 m %4 %5 l S Q\n").arg(100.0 + offset, 0, 'f', 4).arg(x).arg(y).arg(x + 150).arg(y + 150).arg(2.0 + offset, 0, 'f', 4).toLatin1();
        }

        return createFileWithContent(content);
    }

    /// Creates a single page document (400 x 400 points) with the content stream
    static QByteArray createFileWithContent(const QByteArray& content)
    {
        QByteArray file = "%PDF-1.7\n";
        std::vector<qint64> offsets;
        auto addObject = [&](const QByteArray& object)
        {
            offsets.push_back(file.size());
            file += QByteArray::number(qint64(offsets.size())) + " 0 obj\n" + object + "\nendobj\n";
        };

        addObject("<< /Type /Catalog /Pages 2 0 R >>");
        addObject("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        addObject("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 400 400] /Contents 4 0 R /Resources << >> >>");
        addObject("<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");

        const qint64 xrefOffset = file.size();
        file += "xref\n0 " + QByteArray::number(qint64(offsets.size() + 1)) + "\n0000000000 65535 f \n";
        for (qint64 offset : offsets)
        {
            file += QString("%1 00000 n \n").arg(offset, 10, 10, QChar('0')).toLatin1();
        }
        file += "trailer\n<< /Size " + QByteArray::number(qint64(offsets.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";
        return file;
    }

    static pdf::PDFDocument readDocument(const QByteArray& file)
    {
        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        pdf::PDFDocument document = reader.readFromBuffer(file);
        return document;
    }

    static void compile(const pdf::PDFDocument* document, pdf::PDFPrecompiledPage* page)
    {
        pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(document), nullptr));
        pdf::PDFOptionalContentActivity optionalContentActivity(document, pdf::OCUsage::View, nullptr);
        pdf::PDFCMSManager cmsManager(nullptr);
        cmsManager.setDocument(document);
        pdf::PDFCMSPointer cms = cmsManager.getCurrentCMS();
        pdf::PDFRenderer renderer(document, &fontCache, nullptr, cms.data(), &optionalContentActivity, pdf::PDFRenderer::getDefaultFeatures(), pdf::PDFMeshQualitySettings());
        renderer.compile(page, 0);
    }
};

void DrawSpaceTest::compiledPageSharesEqualClipsAndPens()
{
    const pdf::PDFDocument equalDocument = CompiledPageMemoryTestHelper::readDocument(CompiledPageMemoryTestHelper::createFile(true));
    const pdf::PDFDocument differentDocument = CompiledPageMemoryTestHelper::readDocument(CompiledPageMemoryTestHelper::createFile(false));
    QVERIFY(equalDocument.getCatalog()->getPageCount() == 1);
    QVERIFY(differentDocument.getCatalog()->getPageCount() == 1);

    pdf::PDFPrecompiledPage equalPage;
    pdf::PDFPrecompiledPage differentPage;
    CompiledPageMemoryTestHelper::compile(&equalDocument, &equalPage);
    CompiledPageMemoryTestHelper::compile(&differentDocument, &differentPage);
    QVERIFY(equalPage.getErrors().isEmpty());
    QVERIFY(differentPage.getErrors().isEmpty());

    // Clip paths, which differ, have their own data (elements and the private data of
    // the path, more than 200 bytes each), and so do the pens of different widths (more
    // than 100 bytes each). Equal clip paths and equal pens share a single one.
    const qint64 savedMemory = differentPage.getMemoryConsumptionEstimate() - equalPage.getMemoryConsumptionEstimate();
    QVERIFY2(savedMemory > qint64(CompiledPageMemoryTestHelper::OBJECT_COUNT - 1) * 300,
             qPrintable(QString("equal %1 B, different %2 B").arg(equalPage.getMemoryConsumptionEstimate()).arg(differentPage.getMemoryConsumptionEstimate())));

    // Shared clips still clip: lines end outside of the viewport, no ink may be outside of it
    QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        const pdf::PDFPage* page = equalDocument.getCatalog()->getPage(0);
        equalPage.draw(&painter, page->getCropBox(), pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(0, 0, 400, 400)), pdf::PDFRenderer::getDefaultFeatures(), 1.0);
    }

    int inkInside = 0;
    int inkOutside = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            if (qGreen(image.pixel(x, y)) < 128)
            {
                // Viewport (100, 100) - (300, 300) in page points, y axis is flipped, 1 pixel of antialiasing
                const bool isInside = x >= 99 && x <= 301 && y >= 99 && y <= 301;
                (isInside ? inkInside : inkOutside)++;
            }
        }
    }

    QVERIFY(inkInside > 1000);
    QCOMPARE(inkOutside, 0);
}

void DrawSpaceTest::clipsOfViewportsAreSetOnlyWhenNeeded()
{
    // Plan sheet exported from a CAD program: each object is in its own graphic state
    // clipped by the outline of its viewport, which is not a rectangle (L shape). Objects
    // lie deep inside of the viewport (the clip is not set), near its outline (closer
    // than two pixels in a thumbnail) and across the outline (the clip is cut around the
    // object). Images after the objects are drawn by the painter, whose state must not be
    // changed by the objects. The compiled page must look as the page drawn directly.
    QByteArray content;
    const QByteArray viewport = "100 100 m 300 100 l 300 300 l 200 300 l 200 200 l 100 200 l h W n\n";
    for (int i = 0; i < 600; ++i)
    {
        const int kind = i % 3;
        const double x = 105 + (i * 7) % 90;
        const double y = 105 + (i * 13) % 90;
        content += "q " + viewport + "0 0 1 RG " + QByteArray::number(0.5 + (i % 4) * 0.5) + " w ";
        switch (kind)
        {
            case 0: // inside
                content += QString("%1 %2 m %3 %4 l S").arg(x).arg(y).arg(x + 3).arg(y + 2).toLatin1();
                break;
            case 1: // near the outline (0.5 pt from the left edge of the viewport)
                content += QString("%1 %2 m %1 %3 l S").arg(101.5).arg(y).arg(y + 5).toLatin1();
                break;
            default: // across the outline into the notch of the L shape
                content += QString("%1 %2 m %1 %3 l S").arg(120 + (i % 40)).arg(150).arg(280).toLatin1();
                break;
        }
        content += " Q\n";

        if (i % 50 == 49)
        {
            // Inline image of thin lines, placed between pixels
            content += "q 37.3 0 0 21.7 " + QByteArray::number(310 + (i / 50) % 4 * 20) + ".3 " + QByteArray::number(120 + (i / 50) * 20) + ".6 cm BI /W 8 /H 8 /BPC 8 /CS /G ID ";
            QByteArray samples;
            for (int row = 0; row < 8; ++row)
            {
                for (int column = 0; column < 8; ++column)
                {
                    samples += char(row % 2 ? 255 : 0);
                }
            }
            content += samples + " EI Q\n";
        }
    }

    const pdf::PDFDocument document = CompiledPageMemoryTestHelper::readDocument(CompiledPageMemoryTestHelper::createFileWithContent(content));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    pdf::PDFPrecompiledPage compiledPage;
    CompiledPageMemoryTestHelper::compile(&document, &compiledPage);
    QVERIFY(compiledPage.getErrors().isEmpty());

    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    for (int size : { 40, 400, 1600 })
    {
        const QRectF rectangle(0, 0, size, size);
        const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, rectangle);

        // Page drawn directly (each clip is set)
        QImage reference(size, size, QImage::Format_ARGB32_Premultiplied);
        reference.fill(Qt::white);
        {
            pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
            fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(&document), nullptr));
            pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
            pdf::PDFCMSManager cmsManager(nullptr);
            cmsManager.setDocument(&document);
            pdf::PDFCMSPointer cms = cmsManager.getCurrentCMS();
            pdf::PDFRenderer renderer(&document, &fontCache, nullptr, cms.data(), &optionalContentActivity, pdf::PDFRenderer::getDefaultFeatures(), pdf::PDFMeshQualitySettings());
            QPainter painter(&reference);
            renderer.render(&painter, rectangle, 0);
        }

        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            compiledPage.draw(&painter, page->getCropBox(), matrix, pdf::PDFRenderer::getDefaultFeatures(), 1.0);
        }

        int differentPixels = 0;
        int maximalDifference = 0;
        int inkInNotch = 0;
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                const QRgb left = reference.pixel(x, y);
                const QRgb right = image.pixel(x, y);
                const int difference = std::max({ qAbs(qRed(left) - qRed(right)), qAbs(qGreen(left) - qGreen(right)), qAbs(qBlue(left) - qBlue(right)) });
                maximalDifference = std::max(maximalDifference, difference);
                differentPixels += difference > 8 ? 1 : 0;

                // Notch of the L shape (100, 200) - (200, 300) in page points, y axis is flipped
                const double pageX = (x + 0.5) * 400.0 / size;
                const double pageY = 400.0 - (y + 0.5) * 400.0 / size;
                const double margin = 2.0 * 400.0 / size;
                if (pageX > 100 + margin && pageX < 200 - margin && pageY > 200 + margin && pageY < 300 - margin && qRed(right) < 128)
                {
                    ++inkInNotch;
                }
            }
        }

        QVERIFY2(differentPixels == 0, qPrintable(QString("size %1: %2 pixels differ, maximal difference %3").arg(size).arg(differentPixels).arg(maximalDifference)));
        QCOMPARE(inkInNotch, 0);
    }
}

void DrawSpaceTest::documentDoesNotHoldSourceData()
{
    // Hash of the source data is computed in the background, the source data must be released,
    // when it is computed - otherwise the document holds a copy of the whole file.
    QByteArray file = CompiledPageMemoryTestHelper::createFile(true);
    pdf::PDFDocument document = CompiledPageMemoryTestHelper::readDocument(file);
    QVERIFY(document.getCatalog()->getPageCount() == 1);
    QVERIFY(!document.getSourceDataHash().isEmpty());
    QTRY_VERIFY(file.isDetached());

    // Data of a file are read exactly - the same document is read from the device
    QBuffer buffer(&file);
    QVERIFY(buffer.open(QIODevice::ReadOnly));
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument deviceDocument = reader.readFromDevice(&buffer);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QCOMPARE(reader.getSource().size(), file.size());
    QCOMPARE(deviceDocument.getSourceDataHash(), document.getSourceDataHash());
}

void DrawSpaceTest::thinLinesOfThumbnailsAreLight()
{
    // Architect D sheet with dense hairlines 13 pt apart: 0.2 pt wide lines in the first
    // quarter, zero width lines (AutoCAD plots) in the second quarter and in a scaled user
    // space in the third quarter, and a thick bar (40 pt) in the right part. A thumbnail
    // 100 px wide gets two lines in each pixel - drawn one pixel wide (Blend2D draws the
    // lines thinner than a tenth of a pixel so), the left part of the thumbnail would be black.
    QByteArray content = "0 g 0 G 0.2 w\n";
    for (int i = 0; i < 50; ++i)
    {
        const QByteArray x = QByteArray::number(20 + i * 13);
        content += x + " 20 m " + x + " 1708 l S\n";
    }
    content += "0 w\n";
    for (int i = 0; i < 50; ++i)
    {
        const QByteArray x = QByteArray::number(700 + i * 13);
        content += x + " 20 m " + x + " 1708 l S\n";
    }
    // Zero width lines drawn in a user space scaled up by the content - the line is
    // the thinnest line of the device in any user space
    content += "q 50 0 0 50 0 0 cm\n";
    for (int i = 0; i < 38; ++i)
    {
        const QByteArray x = QByteArray::number((1400 + i * 13) / 50.0);
        content += x + " 0.4 m " + x + " 34.16 l S\n";
    }
    content += "Q\n";
    content += "40 w 2000 20 m 2000 1708 l S\n";

    const std::vector<QByteArray> objects =
    {
        "<< /Type /Pages /Count 1 /Kids [3 0 R] >>",
        "<< /Type /Catalog /Pages 1 0 R >>",
        "<< /Type /Page /Parent 1 0 R /MediaBox [0 0 2592 1728] /Contents 4 0 R >>",
        "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream",
    };

    QByteArray file = "%PDF-1.7\n";
    std::vector<qint64> offsets;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        offsets.push_back(file.size());
        file += QByteArray::number(qint64(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }

    const qint64 xrefOffset = file.size();
    file += "xref\n0 " + QByteArray::number(qint64(offsets.size() + 1)) + "\n0000000000 65535 f \n";
    for (qint64 offset : offsets)
    {
        file += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    }
    file += "trailer\n<< /Size " + QByteArray::number(qint64(offsets.size() + 1)) + " /Root 2 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument document = reader.readFromBuffer(file);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);

    DrawSpaceFixture fixture(std::move(document), pdf::PageLayout::OneColumn, QSize(800, 600));
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();

    // Default engine of the applications
    fixture.widget.updateRenderer(pdf::RendererEngine::Blend2D_MultiThread);

    // Darkness (0 white, 1 black) of a band of columns of the image
    auto getDarkness = [](const QImage& image, int x0, int x1)
    {
        double darkness = 0.0;
        int count = 0;
        for (int y = 5; y < image.height() - 5; ++y)
        {
            for (int x = x0; x < x1; ++x)
            {
                darkness += 1.0 - qGray(image.pixel(x, y)) / 255.0;
                ++count;
            }
        }
        return count > 0 ? darkness / count : 0.0;
    };

    // The page is compiled asynchronously, a white image is returned until then
    QImage thumbnail;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 30000)
    {
        thumbnail = proxy->drawThumbnailImage(0, 100);
        if (!thumbnail.isNull() && getDarkness(thumbnail, 70, 85) > 0.1)
        {
            break;
        }
        QTest::qWait(20);
    }

    QVERIFY(!thumbnail.isNull());
    QCOMPARE(thumbnail.width(), 100);

    // Hairlines of both kinds are visible, but light gray
    const double thinDarkness = getDarkness(thumbnail, 2, 24);
    const double zeroWidthDarkness = getDarkness(thumbnail, 29, 50);
    QVERIFY2(thinDarkness > 0.005 && thinDarkness < 0.4, qPrintable(QString("Darkness of the thin lines %1").arg(thinDarkness)));
    QVERIFY2(zeroWidthDarkness > 0.05 && zeroWidthDarkness < 0.4, qPrintable(QString("Darkness of the zero width lines %1").arg(zeroWidthDarkness)));
    const double scaledZeroWidthDarkness = getDarkness(thumbnail, 56, 71);
    QVERIFY2(scaledZeroWidthDarkness > 0.05 && scaledZeroWidthDarkness < 0.4, qPrintable(QString("Darkness of the zero width lines in a scaled user space %1").arg(scaledZeroWidthDarkness)));

    // Thick bar (1.5 px wide) is drawn as it is - its columns are dark
    const int barX = qRound(2000.0 * 100.0 / 2592.0);
    const double barDarkness = getDarkness(thumbnail, barX - 1, barX + 1);
    QVERIFY2(barDarkness > 0.5, qPrintable(QString("Darkness of the bar %1").arg(barDarkness)));
}

/// Creates a document, whose pages show the word many times (all pages share one content stream)
static pdf::PDFDocument createTextDocument(int pageCount, int wordCount, const QByteArray& word)
{
    pdf::PDFDocumentBuilder builder;

    pdf::PDFDictionaryBuilder font;
    font.addEntry(pdf::PDFInplaceOrMemoryString("Type"), pdf::PDFObject::createName("Font"));
    font.addEntry(pdf::PDFInplaceOrMemoryString("Subtype"), pdf::PDFObject::createName("Type1"));
    font.addEntry(pdf::PDFInplaceOrMemoryString("BaseFont"), pdf::PDFObject::createName("Helvetica"));
    font.addEntry(pdf::PDFInplaceOrMemoryString("Encoding"), pdf::PDFObject::createName("WinAnsiEncoding"));
    const pdf::PDFObjectReference fontReference = builder.addObject(pdf::PDFObject::createDictionary(std::move(font)));

    QByteArray content = "BT /F1 4 Tf\n";
    for (int i = 0; i < wordCount; ++i)
    {
        content += QByteArray::number(20 + (i % 25) * 22) + " " + QByteArray::number(820 - ((i / 25) % 200) * 4) + " Td (" + word + ") Tj 0 0 Td\n";
        content += QByteArray::number(-(20 + (i % 25) * 22)) + " " + QByteArray::number(-(820 - ((i / 25) % 200) * 4)) + " Td\n";
    }
    content += "ET\n";

    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), std::move(content))));

    for (int i = 0; i < pageCount; ++i)
    {
        const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 595, 842));

        pdf::PDFDictionaryBuilder fonts;
        fonts.addEntry(pdf::PDFInplaceOrMemoryString("F1"), pdf::PDFObject::createReference(fontReference));
        pdf::PDFDictionaryBuilder resources;
        resources.addEntry(pdf::PDFInplaceOrMemoryString("Font"), pdf::PDFObject::createDictionary(std::move(fonts)));

        pdf::PDFDictionaryBuilder pageUpdate;
        pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Resources"), pdf::PDFObject::createDictionary(std::move(resources)));
        pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
        builder.mergeTo(pageReference, pdf::PDFObject::createDictionary(std::move(pageUpdate)));
    }

    return builder.build();
}

void DrawSpaceTest::textLayoutIsCancelledByDocumentChange()
{
    // Text layout of the whole document is compiled in the background (search, select
    // all). A change of the document must cancel it - the GUI thread must not wait for
    // the text of all pages - and the late notification of the cancelled compilation
    // must not install the text of the old document.
    constexpr int PAGE_COUNT = 300;
    DrawSpaceFixture fixture(createTextDocument(PAGE_COUNT, 2000, "old"), pdf::PageLayout::OneColumn, QSize(800, 600));
    pdf::PDFAsynchronousTextLayoutCompiler* compiler = fixture.widget.getDrawWidgetProxy()->getTextLayoutCompiler();

    // Time of the whole compilation
    QElapsedTimer timer;
    timer.start();
    compiler->makeTextLayout();
    QTRY_VERIFY_WITH_TIMEOUT(compiler->isTextLayoutReady(), 120000);
    const qint64 fullTime = timer.elapsed();
    QCOMPARE(compiler->getTextLayoutStorage()->getCount(), size_t(PAGE_COUNT));

    // Compilation of the text of a changed document is stopped by the next change
    pdf::PDFDocument changedDocument = createTextDocument(PAGE_COUNT, 2000, "changed");
    pdf::PDFDocument newDocument = createTextDocument(2, 10, "new");
    auto documentGuard = qScopeGuard([&fixture]() { fixture.widget.setDocument(pdf::PDFModifiedDocument(), {}); });

    fixture.widget.setDocument(pdf::PDFModifiedDocument(&changedDocument, nullptr), {});
    QVERIFY(!compiler->isTextLayoutReady());
    compiler->makeTextLayout();
    QTest::qWait(10);

    timer.restart();
    fixture.widget.setDocument(pdf::PDFModifiedDocument(&newDocument, nullptr), {});
    const qint64 stopTime = timer.elapsed();

    // Late notification is ignored
    QTest::qWait(100);
    QVERIFY(!compiler->isTextLayoutReady());

    compiler->makeTextLayout();
    QTRY_VERIFY_WITH_TIMEOUT(compiler->isTextLayoutReady(), 30000);
    QCOMPARE(compiler->getTextLayoutStorage()->getCount(), size_t(2));

    // The test can't control the speed of the machine - the time is compared only,
    // when the whole compilation is long enough to be measured.
    if (fullTime >= 400)
    {
        QVERIFY2(stopTime < fullTime / 2, qPrintable(QString("Stopped in %1 ms, whole text layout in %2 ms").arg(stopTime).arg(fullTime)));
    }
}

void DrawSpaceTest::zoomBoxFitsAndCentersRectangle()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 2592, 1728));      // 36 x 24 in sheet
    const pdf::PDFObjectReference rotatedPage = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.setPageRotation(rotatedPage, pdf::PageRotation::Rotate90);
    builder.appendPage(QRectF(0, 0, 2592, 1728));

    for (pdf::PageLayout layout : { pdf::PageLayout::OneColumn, pdf::PageLayout::SinglePage })
    {
        DrawSpaceFixture fixture(builder.build(), layout, QSize(1000, 700));
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
        pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();

        for (pdf::PDFInteger pageIndex : { 0, 1, 2 })
        {
            // A detail of the sheet, wider than high on the page (higher than wide on the rotated page)
            const QRectF detail(1800, 300, 240, 120);
            const pdf::PDFReal zoomBefore = proxy->getZoom();
            proxy->zoomToPageRectangle(pageIndex, detail);
            fixture.settle();

            // The view as it is displayed: the zoom shows the scroll bars, which make it smaller
            const QRect view = fixture.widget.getDrawWidget()->getWidget()->rect();

            const pdf::PDFWidgetSnapshot snapshot = proxy->getSnapshot();
            const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
            QVERIFY(item);
            const QRectF mapped = item->pageToDeviceMatrix.mapRect(detail);

            // The detail fills the view in one direction, it fits in the other one, and it is centered
            QVERIFY2(proxy->getZoom() > zoomBefore, qPrintable(QString("page %1").arg(pageIndex)));
            QVERIFY2(mapped.width() <= view.width() + 1 && mapped.height() <= view.height() + 1, qPrintable(QString("page %1: %2 x %3").arg(pageIndex).arg(mapped.width()).arg(mapped.height())));
            QVERIFY2(qMax(mapped.width() / view.width(), mapped.height() / view.height()) > 0.9, qPrintable(QString("page %1: %2 x %3").arg(pageIndex).arg(mapped.width()).arg(mapped.height())));
            QVERIFY2(QLineF(mapped.center(), QRectF(view).center()).length() < 3.0, qPrintable(QString("page %1: center %2 %3").arg(pageIndex).arg(mapped.center().x()).arg(mapped.center().y())));

            fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
        }

        // Invalid input does nothing
        const pdf::PDFReal zoom = proxy->getZoom();
        proxy->zoomToPageRectangle(7, QRectF(0, 0, 10, 10));
        proxy->zoomToPageRectangle(0, QRectF());
        QCOMPARE(proxy->getZoom(), zoom);
    }
}

void DrawSpaceTest::zoomBoxToolZoomsByDrag()
{
    DrawSpaceFixture fixture(createDocument(2), pdf::PageLayout::OneColumn, QSize(800, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();

    QAction zoomBoxAction;
    zoomBoxAction.setCheckable(true);
    // The predefined tools need all their actions
    std::array<QAction, 10> otherActions;
    pdf::PDFToolManager::Actions actions{ &otherActions[0], &otherActions[1], &otherActions[2], &otherActions[3], &otherActions[4],
                                          &otherActions[5], &otherActions[6], &otherActions[7], &otherActions[8], &otherActions[9], &zoomBoxAction };
    pdf::PDFToolManager tools(proxy, actions, nullptr, &fixture.widget);
    tools.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    fixture.widget.setToolManager(&tools);

    QVERIFY(zoomBoxAction.isEnabled());
    zoomBoxAction.trigger();
    QVERIFY(tools.getActiveTool());
    QVERIFY(zoomBoxAction.isChecked());

    // Drag a rectangle of 100 x 50 pixels: it becomes about 8 times larger
    QWidget* drawWidget = fixture.widget.getDrawWidget()->getWidget();
    const pdf::PDFReal zoomBefore = proxy->getZoom();
    auto sendMouseEvent = [drawWidget](QEvent::Type type, QPoint position, Qt::MouseButtons buttons)
    {
        const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, position, drawWidget->mapToGlobal(position), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(drawWidget, &event);
    };
    sendMouseEvent(QEvent::MouseMove, QPoint(200, 150), Qt::NoButton);
    sendMouseEvent(QEvent::MouseButtonPress, QPoint(200, 150), Qt::LeftButton);
    sendMouseEvent(QEvent::MouseMove, QPoint(300, 200), Qt::LeftButton);
    sendMouseEvent(QEvent::MouseButtonRelease, QPoint(300, 200), Qt::NoButton);
    fixture.settle();

    QVERIFY2(proxy->getZoom() > zoomBefore * 6.0, qPrintable(QString("%1 -> %2").arg(zoomBefore).arg(proxy->getZoom())));

    // The tool is used for one zoom
    QTRY_VERIFY(!tools.getActiveTool());
    QVERIFY(!zoomBoxAction.isChecked());

    fixture.widget.setToolManager(nullptr);
}

void DrawSpaceTest::zoomKeepsCenterOfView()
{
    // Zoom In / Zoom Out of the buttons and shortcuts, the zoom slider and a typed zoom
    // have no position of the mouse: the place in the middle of the view stays there
    // (the top left corner was kept, so the place the user looked at left the view)
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 3; ++i)
    {
        builder.appendPage(QRectF(0, 0, 2592, 1728));      // 36 x 24 in sheet
    }

    for (pdf::PageLayout layout : { pdf::PageLayout::OneColumn, pdf::PageLayout::SinglePage })
    {
        DrawSpaceFixture fixture(builder.build(), layout, QSize(1000, 700));
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
        pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();

        const pdf::PDFInteger pageIndex = 1;
        proxy->zoomToPageRectangle(pageIndex, QRectF(1800, 300, 240, 120));
        fixture.settle();

        auto getPagePointAtCenter = [&fixture, proxy, pageIndex]()
        {
            const QRect view = fixture.widget.getDrawWidget()->getWidget()->rect();
            const pdf::PDFWidgetSnapshot snapshot = proxy->getSnapshot();
            const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
            return item ? item->pageToDeviceMatrix.inverted().map(QRectF(view).center()) : QPointF();
        };

        const QPointF center = getPagePointAtCenter();
        QVERIFY(QLineF(center, QPointF(1920, 360)).length() < 3.0);

        auto verifyCenter = [&](const char* step)
        {
            const QPointF currentCenter = getPagePointAtCenter();
            QVERIFY2(QLineF(center, currentCenter).length() < 3.0, qPrintable(QString("%1: %2 %3").arg(step).arg(currentCenter.x()).arg(currentCenter.y())));
        };

        const pdf::PDFReal zoom = proxy->getZoom();
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomIn);
        QVERIFY(proxy->getZoom() > zoom);
        verifyCenter("zoom in");
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomIn);
        verifyCenter("zoom in twice");
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomOut);
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomOut);
        fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomOut);
        QVERIFY(proxy->getZoom() < zoom);
        verifyCenter("zoom out");

        // Zoom slider and the typed zoom
        proxy->zoom(zoom * 2.5);
        fixture.settle();
        verifyCenter("zoom set");

        // A zoom at the position of the mouse keeps the place under the mouse
        const QPointF mousePosition(250, 500);
        const pdf::PDFWidgetSnapshot snapshotBefore = proxy->getSnapshot();
        QVERIFY(snapshotBefore.getPageSnapshot(pageIndex));
        const QPointF pagePointAtMouse = snapshotBefore.getPageSnapshot(pageIndex)->pageToDeviceMatrix.inverted().map(mousePosition);
        proxy->zoom(zoom * 4.0, mousePosition);
        fixture.settle();
        const pdf::PDFWidgetSnapshot snapshotAfter = proxy->getSnapshot();
        QVERIFY(snapshotAfter.getPageSnapshot(pageIndex));
        QVERIFY(QLineF(snapshotAfter.getPageSnapshot(pageIndex)->pageToDeviceMatrix.map(pagePointAtMouse), mousePosition).length() < 3.0);
    }
}

void DrawSpaceTest::mostVisiblePage()
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 3; ++i)
    {
        builder.appendPage(QRectF(0, 0, 612, 792));
    }

    DrawSpaceFixture fixture(builder.build(), pdf::PageLayout::OneColumn, QSize(700, 600));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFitWidth);
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    pdf::IDrawWidget* drawWidget = fixture.widget.getDrawWidget();
    QCOMPARE(proxy->getMostVisiblePage(drawWidget->getWidget()->rect()), pdf::PDFInteger(0));

    // A strip of the first page stays at the top of the view, the user looks at the second page
    proxy->goToPage(1);
    proxy->scrollByPixels(QPoint(0, 100));
    fixture.settle();
    QCOMPARE(drawWidget->getCurrentPages(), std::vector<pdf::PDFInteger>({ 0, 1 }));
    QCOMPARE(proxy->getMostVisiblePage(drawWidget->getWidget()->rect()), pdf::PDFInteger(1));

    // Nothing is visible outside of the pages
    QCOMPARE(proxy->getMostVisiblePage(QRect()), pdf::PDFInteger(-1));
    QCOMPARE(proxy->getMostVisiblePage(QRect(-5000, 0, 10, 10)), pdf::PDFInteger(-1));
}

void DrawSpaceTest::arrowKeysScrollZoomedSheet()
{
    // Two sheets in the single page layout: the vertical scrollbar switches the sheets
    // there, so the arrow keys did not move a zoomed sheet at all (and with one sheet
    // there is no vertical scrollbar, no key did anything)
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.appendPage(QRectF(0, 0, 2592, 1728));

    DrawSpaceFixture fixture(builder.build(), pdf::PageLayout::SinglePage, QSize(1000, 700));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    pdf::PDFDrawWidgetProxy* proxy = fixture.widget.getDrawWidgetProxy();
    QWidget* drawWidget = fixture.widget.getDrawWidget()->getWidget();

    auto pressKey = [drawWidget, &fixture](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        QApplication::sendEvent(drawWidget, &event);
        fixture.settle();
        return event.isAccepted();
    };

    auto getCurrentPage = [&fixture]()
    {
        const std::vector<pdf::PDFInteger> pages = fixture.widget.getDrawWidget()->getCurrentPages();
        return pages.empty() ? pdf::PDFInteger(-1) : pages.front();
    };

    // Position of the corner of the page in the view
    auto getPageOrigin = [proxy](pdf::PDFInteger pageIndex)
    {
        const pdf::PDFWidgetSnapshot snapshot = proxy->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return item ? item->pageToDeviceMatrix.map(QPointF(0, 1728)) : QPointF(qQNaN(), qQNaN());
    };

    // The whole sheet is visible: there is nothing to scroll sideways, the key is not
    // used, and Down shows the next sheet as before
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(0));
    QVERIFY(!pressKey(Qt::Key_Right));
    QVERIFY(!pressKey(Qt::Key_Left));
    QVERIFY(pressKey(Qt::Key_Down));
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(1));
    QVERIFY(pressKey(Qt::Key_Up));
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(0));

    // The keys are shortcuts of the navigation actions in the applications
    fixture.performOperation(pdf::PDFDrawWidgetProxy::NavigateNextStep);
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(1));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousStep);
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(0));

    // Zoomed sheet, the view shows its top left corner
    proxy->zoom(proxy->getZoom() * 4.0, QPointF(0, 0));
    fixture.settle();
    proxy->scrollByPixels(QPoint(1 << 20, 1 << 20));
    fixture.settle();
    const QSize view = drawWidget->size();
    const QPointF origin = getPageOrigin(0);

    QVERIFY(pressKey(Qt::Key_Right));
    QPointF moved = getPageOrigin(0);
    QVERIFY2(qAbs(origin.x() - moved.x() - view.width() / 10) <= 2.0 && qAbs(origin.y() - moved.y()) < 0.5, qPrintable(QString("%1 %2").arg(origin.x() - moved.x()).arg(origin.y() - moved.y())));
    QVERIFY(pressKey(Qt::Key_Left));
    QVERIFY(QLineF(origin, getPageOrigin(0)).length() < 0.5);
    QVERIFY(!pressKey(Qt::Key_Left));

    QVERIFY(pressKey(Qt::Key_Down));
    moved = getPageOrigin(0);
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(0));
    QVERIFY2(qAbs(origin.y() - moved.y() - view.height() / 10) <= 2.0 && qAbs(origin.x() - moved.x()) < 0.5, qPrintable(QString("%1 %2").arg(origin.x() - moved.x()).arg(origin.y() - moved.y())));
    QVERIFY(pressKey(Qt::Key_Up));
    QVERIFY(QLineF(origin, getPageOrigin(0)).length() < 0.5);

    fixture.performOperation(pdf::PDFDrawWidgetProxy::NavigateNextStep);
    moved = getPageOrigin(0);
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(0));
    QVERIFY2(qAbs(origin.y() - moved.y() - view.height() / 10) <= 2.0, qPrintable(QString::number(origin.y() - moved.y())));
    fixture.performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousStep);
    QVERIFY(QLineF(origin, getPageOrigin(0)).length() < 0.5);

    // Page Down switches the sheets of a set (as the button Next Page), it does not scroll the sheet
    QVERIFY(!proxy->scrollByStep(pdf::PDFDrawWidgetProxy::ScrollStep::PageDown));
    QVERIFY(QLineF(origin, getPageOrigin(0)).length() < 0.5);

    // Keys with a modifier are left to the others
    QVERIFY(!pressKey(Qt::Key_Right, Qt::AltModifier));
    QVERIFY(QLineF(origin, getPageOrigin(0)).length() < 0.5);

    // At the end of the sheet, the keys go to the top of the next one, and back to the
    // end of the previous one
    int steps = 0;
    while (getCurrentPage() == 0 && steps < 100)
    {
        QVERIFY(pressKey(Qt::Key_Down));
        ++steps;
    }
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(1));
    QVERIFY2(steps > 10, qPrintable(QString::number(steps)));
    const QPointF nextOrigin = getPageOrigin(1);
    QVERIFY2(qAbs(nextOrigin.y() - origin.y()) < 2.0, qPrintable(QString("%1 %2").arg(nextOrigin.y()).arg(origin.y())));

    QVERIFY(pressKey(Qt::Key_Up));
    QCOMPARE(getCurrentPage(), pdf::PDFInteger(0));
    const qreal bottomEdge = proxy->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix.map(QPointF(0, 0)).y();
    QVERIFY2(qAbs(bottomEdge - view.height()) < 40.0, qPrintable(QString("%1 %2").arg(bottomEdge).arg(view.height())));

    // One sheet: no vertical scrollbar, the keys still scroll the zoomed sheet
    pdf::PDFDocumentBuilder singleBuilder;
    singleBuilder.appendPage(QRectF(0, 0, 2592, 1728));
    DrawSpaceFixture singleFixture(singleBuilder.build(), pdf::PageLayout::SinglePage, QSize(1000, 700));
    singleFixture.performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    pdf::PDFDrawWidgetProxy* singleProxy = singleFixture.widget.getDrawWidgetProxy();
    QWidget* singleDrawWidget = singleFixture.widget.getDrawWidget()->getWidget();
    singleProxy->zoom(singleProxy->getZoom() * 4.0, QPointF(0, 0));
    singleFixture.settle();
    QVERIFY(singleFixture.widget.getVerticalScrollbar()->isHidden());

    const qreal singleTop = singleProxy->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix.map(QPointF(0, 1728)).y();
    QKeyEvent downEvent(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(singleDrawWidget, &downEvent);
    singleFixture.settle();
    QVERIFY(downEvent.isAccepted());
    const qreal singleMovedTop = singleProxy->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix.map(QPointF(0, 1728)).y();
    QVERIFY2(singleTop - singleMovedTop > 30.0, qPrintable(QString("%1 %2").arg(singleTop).arg(singleMovedTop)));

    // Page Down / Page Up scroll the only sheet by most of the view, also as the navigation actions
    const int singleViewHeight = singleDrawWidget->height();
    QKeyEvent pageDownEvent(QEvent::KeyPress, Qt::Key_PageDown, Qt::NoModifier);
    QApplication::sendEvent(singleDrawWidget, &pageDownEvent);
    singleFixture.settle();
    QVERIFY(pageDownEvent.isAccepted());
    const qreal singlePageTop = singleProxy->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix.map(QPointF(0, 1728)).y();
    QVERIFY2(qAbs(singleMovedTop - singlePageTop - singleViewHeight * 9 / 10) <= 2.0, qPrintable(QString::number(singleMovedTop - singlePageTop)));
    singleFixture.performOperation(pdf::PDFDrawWidgetProxy::NavigatePreviousPage);
    QVERIFY(qAbs(singleProxy->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix.map(QPointF(0, 1728)).y() - singleMovedTop) <= 2.0);
    singleFixture.performOperation(pdf::PDFDrawWidgetProxy::NavigateNextPage);
    QVERIFY(qAbs(singleProxy->getSnapshot().getPageSnapshot(0)->pageToDeviceMatrix.map(QPointF(0, 1728)).y() - singlePageTop) <= 2.0);
}

/// Compiles all pages of the page view and waits for them
struct CompiledViewFixture
{
    DrawSpaceFixture fixture;
    pdf::PDFAsynchronousPageCompiler* compiler = nullptr;

    explicit CompiledViewFixture(int pageCount) :
        fixture(createDocument(pageCount), pdf::PageLayout::SinglePage, QSize(400, 300)),
        compiler(fixture.widget.getDrawWidgetProxy()->getCompiler())
    {

    }

    bool isCompiled(pdf::PDFInteger pageIndex) const { return compiler->getCompiledPage(pageIndex, pdf::PDFAsynchronousPageCompiler::CompileMode::None); }

    int getCompiledPageCount() const
    {
        int count = 0;
        for (size_t i = 0; i < fixture.document.getCatalog()->getPageCount(); ++i)
        {
            count += isCompiled(pdf::PDFInteger(i)) ? 1 : 0;
        }
        return count;
    }

    bool compilePage(pdf::PDFInteger pageIndex)
    {
        return QTest::qWaitFor([this, pageIndex]() { return compiler->getCompiledPage(pageIndex, pdf::PDFAsynchronousPageCompiler::CompileMode::Persistent) != nullptr; }, 10000);
    }
};

void DrawSpaceTest::compiledPagesOfAllViewsShareLimit()
{
    constexpr int PAGE_COUNT = 6;

    CompiledViewFixture first(PAGE_COUNT);
    CompiledViewFixture second(PAGE_COUNT);

    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        QVERIFY(first.compilePage(i));
    }
    QCOMPARE(first.getCompiledPageCount(), PAGE_COUNT);

    // Both documents fit into the limit
    const qint64 documentSize = first.compiler->getMemoryConsumptionEstimate();
    QVERIFY(documentSize > 0);
    QVERIFY(second.compilePage(0));
    QCOMPARE(first.getCompiledPageCount(), PAGE_COUNT);

    // A document and a half fits into the limit. The pages of the document, which
    // is not used, are removed, not the pages of the document, which is being used.
    const qint64 limit = documentSize * 3 / 2;
    first.compiler->setCacheLimit(limit);
    second.compiler->setCacheLimit(limit);
    for (int i = 1; i < PAGE_COUNT; ++i)
    {
        QVERIFY(second.compilePage(i));
        QVERIFY(first.compiler->getMemoryConsumptionEstimate() + second.compiler->getMemoryConsumptionEstimate() <= limit);
    }
    QCOMPARE(second.getCompiledPageCount(), PAGE_COUNT);
    QCOMPARE(first.getCompiledPageCount(), PAGE_COUNT / 2);

    // The first document is used again
    QVERIFY(first.compilePage(0));
    for (int i = 0; i < PAGE_COUNT; ++i)
    {
        QVERIFY(first.compilePage(i));
    }
    QCOMPARE(first.getCompiledPageCount(), PAGE_COUNT);
    QCOMPARE(second.getCompiledPageCount(), PAGE_COUNT / 2);
}

void DrawSpaceTest::hiddenViewReleasesCompiledPages()
{
    CompiledViewFixture view(4);
    pdf::PDFDrawWidgetProxy* proxy = view.fixture.widget.getDrawWidgetProxy();
    proxy->setHiddenViewReleaseTimeout(200);

    view.fixture.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view.fixture.widget));
    QTRY_VERIFY(view.isCompiled(0));
    QVERIFY(view.compilePage(3));
    QTRY_VERIFY(!view.compiler->hasPendingTasks() && !proxy->getPageRasterCache()->hasPendingRequests());

    // Short look at another tab
    const quint64 generation = view.compiler->getCacheGeneration();
    view.fixture.widget.hide();
    view.fixture.widget.show();
    QTest::qWait(400);
    QVERIFY(view.isCompiled(0));
    QVERIFY(view.isCompiled(3));

    // Compiled pages of a hidden view are released, but the image of the displayed page is
    // kept, so the page is displayed at once, when the view is shown again.
    view.fixture.widget.hide();
    QTRY_COMPARE(view.getCompiledPageCount(), 0);
    QCOMPARE(view.compiler->getMemoryConsumptionEstimate(), qint64(0));
    QCOMPARE(view.compiler->getCacheGeneration(), generation);
    QVERIFY(proxy->getPageRasterCache()->containsPage(0));

    view.fixture.widget.show();
    QTRY_VERIFY(view.isCompiled(0));
    QCOMPARE(proxy->getPageRasterCache()->getLastDrawResult(0), pdf::PDFAsynchronousPageRasterCache::DrawResult::Exact);
}

QTEST_MAIN(DrawSpaceTest)

#include "tst_drawspacetest.moc"
