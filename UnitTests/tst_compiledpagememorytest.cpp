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
#include "pdfcompactpath.h"
#include "pdfdocumentreader.h"
#include "pdffont.h"
#include "pdfimagescaling.h"
#include "pdfoptionalcontent.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdfsnapper.h"
#include "pdfconstants.h"

#include <QtTest>
#include <QPainter>
#include <QRandomGenerator>

#include <cmath>
#include <limits>

/// Tests of the memory of the compiled pages - paths and images of the
/// page are stored in a compact form, but the page is drawn the same.
class CompiledPageMemoryTest : public QObject
{
    Q_OBJECT

private slots:
    void pathRoundTrip_data();
    void pathRoundTrip();
    void pathsOfTextInSinglePrecision();
    void equalShapesShareMemory();
    void copiesOfPathStorageAreIndependent();
    void compactImage_data();
    void compactImage();
    void compactStencilMask();
    void imagesNotMadeSmaller();
    void compiledPageDrawsTheSame_data();
    void compiledPageDrawsTheSame();
    void uselessInstructionsTakeNoMemory();
    void thinImagesHaveLimitedSnapPoints();
};

class CompiledPageMemoryTestHelper
{
public:
    CompiledPageMemoryTestHelper() = delete;

    using Storage = pdf::PDFCompactPathStorage;

    /// Returns true, if both paths have exactly the same elements and the fill rule
    static bool isSamePath(const QPainterPath& left, const QPainterPath& right, double tolerance = 0.0)
    {
        if (left.elementCount() != right.elementCount() || left.fillRule() != right.fillRule())
        {
            return false;
        }

        for (int i = 0; i < left.elementCount(); ++i)
        {
            const QPainterPath::Element l = left.elementAt(i);
            const QPainterPath::Element r = right.elementAt(i);
            if (l.type != r.type || std::abs(l.x - r.x) > tolerance || std::abs(l.y - r.y) > tolerance)
            {
                return false;
            }
        }

        return true;
    }

    /// Creates an image, whose pixels are given by the function
    template<typename Function>
    static QImage createImage(QSize size, QImage::Format format, Function function)
    {
        QImage image(size, QImage::Format_ARGB32);
        for (int y = 0; y < size.height(); ++y)
        {
            for (int x = 0; x < size.width(); ++x)
            {
                image.setPixel(x, y, function(x, y));
            }
        }
        return image.convertToFormat(format);
    }

    /// Creates a single page document (400 x 400 points) with the content stream
    static pdf::PDFDocument createDocument(const QByteArray& content)
    {
        // Image of 64 x 64 pixels, rgb, only the gray colors are used
        QByteArray imageData;
        for (int i = 0; i < 64 * 64; ++i)
        {
            imageData += QByteArray(3, char((i * 7 + i / 64 * 31) % 256));
        }

        QByteArray file = "%PDF-1.7\n";
        std::vector<qint64> offsets;
        auto addObject = [&](const QByteArray& object)
        {
            offsets.push_back(file.size());
            file += QByteArray::number(qint64(offsets.size())) + " 0 obj\n" + object + "\nendobj\n";
        };

        addObject("<< /Type /Catalog /Pages 2 0 R >>");
        addObject("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        addObject("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 400 400] /Contents 4 0 R /Resources << /XObject << /Im 5 0 R >> /Font << /F 6 0 R >> >> >>");
        addObject("<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
        addObject("<< /Type /XObject /Subtype /Image /Width 64 /Height 64 /ColorSpace /DeviceRGB /BitsPerComponent 8 /Length " + QByteArray::number(imageData.size()) + " >>\nstream\n" + imageData + "\nendstream");
        addObject("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");

        const qint64 xrefOffset = file.size();
        file += "xref\n0 " + QByteArray::number(qint64(offsets.size() + 1)) + "\n0000000000 65535 f \n";
        for (qint64 offset : offsets)
        {
            file += QString("%1 00000 n \n").arg(offset, 10, 10, QChar('0')).toLatin1();
        }
        file += "trailer\n<< /Size " + QByteArray::number(qint64(offsets.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xrefOffset) + "\n%%EOF\n";

        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        return reader.readFromBuffer(file);
    }

    static constexpr int IMAGE_SIZE = 700;

    /// Compiles the page and draws it. If \p directImage is set, the page
    /// is also drawn there directly, without the compiled page.
    static QImage draw(const pdf::PDFDocument& document, pdf::PDFPrecompiledPage* compiledPage, QImage* directImage)
    {
        pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(&document), nullptr));
        pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
        pdf::PDFCMSManager cmsManager(nullptr);
        cmsManager.setDocument(&document);
        pdf::PDFCMSPointer cms = cmsManager.getCurrentCMS();
        const pdf::PDFRenderer::Features features = pdf::PDFRenderer::getDefaultFeatures();
        pdf::PDFRenderer renderer(&document, &fontCache, nullptr, cms.data(), &optionalContentActivity, features, pdf::PDFMeshQualitySettings());
        renderer.compile(compiledPage, 0);

        const pdf::PDFPage* page = document.getCatalog()->getPage(0);
        const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(0, 0, IMAGE_SIZE, IMAGE_SIZE));

        QImage image(IMAGE_SIZE, IMAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        compiledPage->draw(&painter, page->getCropBox(), matrix, features, 1.0);
        painter.end();

        if (directImage)
        {
            *directImage = QImage(IMAGE_SIZE, IMAGE_SIZE, QImage::Format_ARGB32_Premultiplied);
            directImage->fill(Qt::white);
            QPainter directPainter(directImage);
            renderer.render(&directPainter, matrix, 0);
        }

        return image;
    }

    /// Returns the largest difference of the color components of two images
    static int getMaximalDifference(const QImage& left, const QImage& right)
    {
        int difference = 0;
        for (int y = 0; y < left.height(); ++y)
        {
            for (int x = 0; x < left.width(); ++x)
            {
                const QRgb l = left.pixel(x, y);
                const QRgb r = right.pixel(x, y);
                difference = std::max({ difference, std::abs(qRed(l) - qRed(r)), std::abs(qGreen(l) - qGreen(r)), std::abs(qBlue(l) - qBlue(r)) });
            }
        }
        return difference;
    }
};

void CompiledPageMemoryTest::pathRoundTrip_data()
{
    QTest::addColumn<QPainterPath>("path");

    QTest::newRow("empty") << QPainterPath();

    QPainterPath line;
    line.moveTo(100.25, 200.5);
    line.lineTo(110.75, 190.125);
    QTest::newRow("line") << line;

    QPainterPath decimals;
    decimals.moveTo(1234.5678, -0.0001);
    decimals.lineTo(1234.5679, 0.1);
    decimals.lineTo(-1.1, 0.3);
    decimals.closeSubpath();
    QTest::newRow("decimals") << decimals;

    QPainterPath farPoints;
    farPoints.moveTo(0.01, 0.01);
    farPoints.lineTo(20000.03, -15000.07);
    farPoints.lineTo(0.05, 0.0);
    QTest::newRow("far points") << farPoints;

    QPainterPath largeNumbers;
    largeNumbers.moveTo(1.0e15, -3.0e200);
    largeNumbers.lineTo(4294967296.0, 2147483648.0);
    QTest::newRow("large numbers") << largeNumbers;

    QPainterPath irrational;
    irrational.moveTo(std::sqrt(2.0), 1.0 / 3.0);
    irrational.cubicTo(std::sqrt(3.0), 0.1 + 0.2, std::sqrt(5.0), 1.0e-9, std::sqrt(7.0), std::numeric_limits<double>::epsilon());
    QTest::newRow("irrational") << irrational;

    QPainterPath subpaths;
    subpaths.setFillRule(Qt::WindingFill);
    subpaths.addRect(10, 20, 30, 40);
    subpaths.addEllipse(100, 100, 20, 20);
    subpaths.moveTo(5, 5);
    QTest::newRow("subpaths") << subpaths;

    QPainterPath longPolyline;
    QRandomGenerator generator(1);
    longPolyline.moveTo(0, 0);
    for (int i = 0; i < 20000; ++i)
    {
        longPolyline.lineTo(generator.bounded(3000000) / 1000.0, generator.bounded(2000000) / 1000.0);
    }
    QTest::newRow("long polyline") << longPolyline;
}

void CompiledPageMemoryTest::pathRoundTrip()
{
    QFETCH(QPainterPath, path);

    using Storage = pdf::PDFCompactPathStorage;

    Storage storage;
    QPainterPath otherPath;
    otherPath.moveTo(1.5, 2.5);
    otherPath.lineTo(3.5, 4.5);

    // Paths are read independently of the paths stored before and after them, also
    // after the storage is shrunk and more paths are added.
    const Storage::Reference first = storage.addPath(otherPath, Storage::Precision::Double);
    const Storage::Reference reference = storage.addPath(path, Storage::Precision::Double);
    storage.shrink();
    const Storage::Reference last = storage.addPath(otherPath, Storage::Precision::Double);
    const Storage::Reference repeated = storage.addPath(path, Storage::Precision::Double);

    QCOMPARE(storage.getElementCount(reference), path.elementCount());

    pdf::PDFCompactPathReader reader;
    for (int i = 0; i < 2; ++i)
    {
        QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, first), otherPath));
        QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, reference), path));
        QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, last), otherPath));
        QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, repeated), path));
    }
}

void CompiledPageMemoryTest::pathsOfTextInSinglePrecision()
{
    using Storage = pdf::PDFCompactPathStorage;

    // Glyph far from the origin of the page
    const QTransform matrix(0.0123456789, 0.001, -0.001, 0.0123456789, 2591.123456789, 1727.987654321);
    QPainterPath glyph;
    glyph.setFillRule(Qt::WindingFill);
    glyph.addEllipse(0, 0, 700, 900);
    glyph.addEllipse(100, 100, 500, 700);
    glyph = matrix.map(glyph);

    Storage storage;
    Storage exactStorage;
    const Storage::Reference reference = storage.addPath(glyph, Storage::Precision::Single);
    exactStorage.addPath(glyph, Storage::Precision::Double);

    pdf::PDFCompactPathReader reader;
    QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, reference), glyph, 1.0e-5));

    storage.shrink();
    exactStorage.shrink();
    QVERIFY(storage.getMemoryConsumption() < exactStorage.getMemoryConsumption());
}

void CompiledPageMemoryTest::equalShapesShareMemory()
{
    using Storage = pdf::PDFCompactPathStorage;

    constexpr int COUNT = 1000;
    QPainterPath symbol;
    symbol.moveTo(0.25, 0.5);
    for (int i = 1; i < 100; ++i)
    {
        symbol.lineTo(i % 7 * 0.25, i % 11 * 0.25);
    }

    Storage storage;
    std::vector<Storage::Reference> references;
    for (int i = 0; i < COUNT; ++i)
    {
        references.push_back(storage.addPath(symbol.translated(i * 0.25, i * 0.5), Storage::Precision::Double));
    }

    pdf::PDFCompactPathReader reader;
    for (int i = 0; i < COUNT; ++i)
    {
        QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, references[i]), symbol.translated(i * 0.25, i * 0.5)));
    }

    // Points of a single symbol take 1600 bytes in the double precision
    storage.shrink();
    QVERIFY2(storage.getMemoryConsumption() < COUNT * 40, qPrintable(QString::number(storage.getMemoryConsumption())));
}

void CompiledPageMemoryTest::copiesOfPathStorageAreIndependent()
{
    using Storage = pdf::PDFCompactPathStorage;

    auto createLine = [](double value)
    {
        QPainterPath path;
        path.moveTo(value, value);
        path.lineTo(value + 1.0, value + 2.0);
        return path;
    };

    Storage storage;
    const Storage::Reference common = storage.addPath(createLine(1.0), Storage::Precision::Double);
    Storage copy = storage;
    const Storage::Reference original = storage.addPath(createLine(2.0), Storage::Precision::Double);
    const Storage::Reference copied = copy.addPath(createLine(3.0), Storage::Precision::Double);
    copy.shrink();

    pdf::PDFCompactPathReader reader;
    QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, common), createLine(1.0)));
    QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(storage, original), createLine(2.0)));
    QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(copy, common), createLine(1.0)));
    QVERIFY(CompiledPageMemoryTestHelper::isSamePath(reader.read(copy, copied), createLine(3.0)));
}

void CompiledPageMemoryTest::compactImage_data()
{
    QTest::addColumn<QImage>("image");
    QTest::addColumn<int>("bitsPerPixel");

    using Helper = CompiledPageMemoryTestHelper;
    const QSize size(101, 97);

    auto gray = [](int x, int y) { const int value = (x * 5 + y * 3) % 256; return qRgb(value, value, value); };
    auto fewColors = [](int x, int y) { return qRgb((x % 8) * 30, (y % 8) * 30, 77); };
    auto manyColors = [](int x, int y) { return qRgb(x * 2, y * 2, (x * y) % 256); };
    auto fewTransparentColors = [](int x, int y) { return qRgba(200, (x % 8) * 30, 10, (y % 8) * 36); };

    QTest::newRow("gray rgb32") << Helper::createImage(size, QImage::Format_RGB32, gray) << 8;
    QTest::newRow("gray rgb888") << Helper::createImage(size, QImage::Format_RGB888, gray) << 8;
    QTest::newRow("gray argb32pm") << Helper::createImage(size, QImage::Format_ARGB32_Premultiplied, gray) << 8;
    QTest::newRow("gray small") << Helper::createImage(QSize(15, 15), QImage::Format_ARGB32, gray) << 8;
    QTest::newRow("few colors rgb888") << Helper::createImage(size, QImage::Format_RGB888, fewColors) << 8;
    QTest::newRow("few colors rgba8888") << Helper::createImage(size, QImage::Format_RGBA8888, fewColors) << 8;
    QTest::newRow("few colors argb32") << Helper::createImage(size, QImage::Format_ARGB32, fewTransparentColors) << 8;
    QTest::newRow("few colors argb32pm") << Helper::createImage(size, QImage::Format_ARGB32_Premultiplied, fewTransparentColors) << 8;
    QTest::newRow("many colors argb32") << Helper::createImage(size, QImage::Format_ARGB32, manyColors) << 24;
    QTest::newRow("many colors argb32pm") << Helper::createImage(size, QImage::Format_ARGB32_Premultiplied, manyColors) << 24;
    QTest::newRow("many colors rgbx8888") << Helper::createImage(size, QImage::Format_RGBX8888, manyColors) << 24;
}

void CompiledPageMemoryTest::compactImage()
{
    QFETCH(QImage, image);
    QFETCH(int, bitsPerPixel);

    const pdf::PDFImageScaling::ImageType imageType = pdf::PDFImageScaling::getImageType(image);
    const QImage compactImage = pdf::PDFImageScaling::getCompactImage(image, imageType);
    QCOMPARE(compactImage.depth(), bitsPerPixel);
    QVERIFY(compactImage.sizeInBytes() < image.sizeInBytes());

    // The original image is returned exactly
    const QImage expandedImage = pdf::PDFImageScaling::getExpandedImage(compactImage, image.format());
    QCOMPARE(expandedImage.format(), image.format());
    QCOMPARE(expandedImage, image);

    // Scaled image is the same as the scaled original image
    const QSize scaledSize(31, 29);
    const QImage scaledImage = pdf::PDFImageScaling::scaleDown(image, scaledSize, imageType);
    const QImage scaledCompactImage = pdf::PDFImageScaling::scaleDown(compactImage, scaledSize, imageType, image.format());
    QCOMPARE(CompiledPageMemoryTestHelper::getMaximalDifference(scaledCompactImage, scaledImage), 0);
}

void CompiledPageMemoryTest::compactStencilMask()
{
    auto mask = [](int x, int y) { return ((x / 3 + y / 5) % 4 == 0) ? qRgba(10, 20, 200, 255) : qRgba(0, 0, 0, 0); };
    const QImage image = CompiledPageMemoryTestHelper::createImage(QSize(211, 177), QImage::Format_ARGB32_Premultiplied, mask);

    const pdf::PDFImageScaling::ImageType imageType = pdf::PDFImageScaling::getImageType(image);
    QCOMPARE(imageType, pdf::PDFImageScaling::ImageType::StencilMask);

    const QImage compactImage = pdf::PDFImageScaling::getCompactImage(image, imageType);
    QCOMPARE(compactImage.depth(), 1);
    QCOMPARE(pdf::PDFImageScaling::getExpandedImage(compactImage, image.format()), image);

    const QSize scaledSize(53, 44);
    const QImage scaledImage = pdf::PDFImageScaling::scaleDown(image, scaledSize, imageType);
    const QImage scaledCompactImage = pdf::PDFImageScaling::scaleDown(compactImage, scaledSize, imageType, image.format());
    QVERIFY(!scaledImage.isNull());
    QCOMPARE(scaledCompactImage, scaledImage);
}

void CompiledPageMemoryTest::imagesNotMadeSmaller()
{
    using ImageType = pdf::PDFImageScaling::ImageType;
    using Helper = CompiledPageMemoryTestHelper;

    auto transparentColors = [](int x, int y) { return qRgba(x * 2, y * 2, (x * y) % 256, 128 + x); };
    auto manyColors = [](int x, int y) { return qRgb(x * 2, y * 2, (x * y) % 256); };

    // Image with more colors and with the alpha, 24 bits per pixel already, a tiny image and an empty one
    for (const QImage& image : { Helper::createImage(QSize(100, 100), QImage::Format_ARGB32, transparentColors),
                                 Helper::createImage(QSize(100, 100), QImage::Format_RGB888, manyColors),
                                 Helper::createImage(QSize(4, 4), QImage::Format_ARGB32, manyColors),
                                 QImage() })
    {
        const QImage compactImage = pdf::PDFImageScaling::getCompactImage(image, ImageType::Generic);
        QCOMPARE(compactImage.format(), image.format());
        QCOMPARE(compactImage.cacheKey(), image.cacheKey());
    }
}

void CompiledPageMemoryTest::compiledPageDrawsTheSame_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<int>("tolerance");

    QByteArray lines;
    for (int i = 0; i < 200; ++i)
    {
        lines += QString("%1 %2 %3 RG %4 w %5 %6 m %7 %8 l S\n").arg(i % 3 * 0.5).arg(i % 5 * 0.2).arg(i % 7 * 0.1).arg(0.1 + i % 4).arg(i * 1.37).arg(i * 0.91).arg(400 - i * 1.13).arg(i * 1.77).toLatin1();
    }

    QTest::newRow("lines") << lines << 0;
    QTest::newRow("curves") << QByteArray("1 0 0 rg 50 50 m 100.123 300.456 200 10 333.333 222.222 c h f* 0 0 1 RG 3 w [7 3] 1 d 20 20 300 250 re S") << 0;
    QTest::newRow("clip and state") << QByteArray("q 100 100 200 150 re W n q 0.5 0 0 0.5 30 30 cm 0 1 0 rg 0 0 400 400 re f Q 1 0 0 rg 120 120 50 300 re f Q 0 0 1 rg 10 10 30 30 re f q q Q Q 350 350 20 20 re f") << 0;
    QTest::newRow("image") << QByteArray("q 200.5 0 0 180.25 30 40 cm /Im Do Q q 20 10 -10 20 300 300 cm /Im Do Q") << 0;
    QTest::newRow("text") << QByteArray("BT /F 24 Tf 30 300 Td (Lighting plan LT-1) Tj 0 -40 Td 1 0 0 rg 0.7 0.7 -0.7 0.7 100 100 Tm (rotated text) Tj ET") << 4;
}

void CompiledPageMemoryTest::compiledPageDrawsTheSame()
{
    QFETCH(QByteArray, content);
    QFETCH(int, tolerance);

    const pdf::PDFDocument document = CompiledPageMemoryTestHelper::createDocument(content);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

    pdf::PDFPrecompiledPage compiledPage;
    QImage directImage;
    const QImage image = CompiledPageMemoryTestHelper::draw(document, &compiledPage, &directImage);
    QVERIFY(compiledPage.getErrors().isEmpty());

    QImage blankImage(image.size(), image.format());
    blankImage.fill(Qt::white);
    QVERIFY(CompiledPageMemoryTestHelper::getMaximalDifference(directImage, blankImage) > 100);

    const int difference = CompiledPageMemoryTestHelper::getMaximalDifference(image, directImage);
    QVERIFY2(difference <= tolerance, qPrintable(QString("difference %1").arg(difference)));

    // A copy of the page is drawn too, when the original page is destroyed
    pdf::PDFPrecompiledPage copiedPage = compiledPage;
    compiledPage = pdf::PDFPrecompiledPage();
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    QImage copiedImage(image.size(), image.format());
    copiedImage.fill(Qt::white);
    QPainter painter(&copiedImage);
    copiedPage.draw(&painter, page->getCropBox(), pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), image.size())), pdf::PDFRenderer::getDefaultFeatures(), 1.0);
    painter.end();
    QCOMPARE(copiedImage, image);
}

void CompiledPageMemoryTest::uselessInstructionsTakeNoMemory()
{
    const QByteArray line = "1 0 0 RG 10 10 m 300 200 l S\n";

    // Changes of the state, with which nothing is drawn
    QByteArray useless;
    for (int i = 0; i < 1000; ++i)
    {
        useless += QString("q %1 0 0 1 %1 5 cm %1 0 100 100 re W n Q\n").arg(1.0 + i * 0.001).toLatin1();
    }

    pdf::PDFPrecompiledPage page;
    pdf::PDFPrecompiledPage uselessPage;
    const QImage image = CompiledPageMemoryTestHelper::draw(CompiledPageMemoryTestHelper::createDocument(line), &page, nullptr);
    const QImage uselessImage = CompiledPageMemoryTestHelper::draw(CompiledPageMemoryTestHelper::createDocument(useless + line + useless), &uselessPage, nullptr);
    QCOMPARE(uselessImage, image);

    const qint64 difference = uselessPage.getMemoryConsumptionEstimate() - page.getMemoryConsumptionEstimate();
    QVERIFY2(difference < 1000, qPrintable(QString("%1 bytes").arg(difference)));
}

void CompiledPageMemoryTest::thinImagesHaveLimitedSnapPoints()
{
    // Picture written as rows of pixels, each of them is an image
    const int count = 3 * pdf::PDFSnapInfo::MAXIMAL_THIN_IMAGE_COUNT;
    QImage image(100, 1, QImage::Format_RGB32);
    image.fill(0xFFFFFFFFu);

    auto addImage = [&image](pdf::PDFSnapInfo& snapInfo, const QRectF& rect)
    {
        snapInfo.addImage({ rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft(), rect.center() }, image);
    };

    pdf::PDFSnapInfo snapInfo;
    for (int i = 0; i < count; ++i)
    {
        addImage(snapInfo, QRectF(50.0, i * 0.2, 100.0, 0.2));
    }
    QCOMPARE(snapInfo.getSnapImages().size(), size_t(pdf::PDFSnapInfo::MAXIMAL_THIN_IMAGE_COUNT));

    // Ordinary images are always added
    addImage(snapInfo, QRectF(50.0, 50.0, 100.0, 100.0));
    QCOMPARE(snapInfo.getSnapImages().size(), size_t(pdf::PDFSnapInfo::MAXIMAL_THIN_IMAGE_COUNT + 1));
}

QTEST_MAIN(CompiledPageMemoryTest)

#include "tst_compiledpagememorytest.moc"
