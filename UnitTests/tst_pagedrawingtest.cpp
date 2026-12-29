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

#include "pdfblpainter.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfexecutionpolicy.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpainter.h"
#include "pdfparser.h"
#include "pdfrenderer.h"

#include <QtTest>
#include <QPainter>

/// Drawing of the page content checked by the pixels of the page. Each page is drawn directly
/// (PDFPainter) and from the compiled page by both of the renderer engines, as in the viewer.
class PageDrawingTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void dashedLines();
    void dashPhase();
    void oddDashArray();
    void corneredRectangle();
    void clippedLines();
    void dots();
    void dotsAreNotLines();
    void missingGlyphs();
    void widthsOfSubstitutedFonts();
    void narrowedGlyphsOfSubstitutedFonts();
    void imageOpacity();
    void softMaskOfOtherSize();
    void softMaskWithMatte();
    void shadingPatternBoundingBox();
    void longClippingText();
    void indexedImageDecode();
    void inlineImageAbbreviations();
    void inlineImageData();
    void tilingPatternOrigin();

private:
    enum class Mode
    {
        Direct,
        CompiledQPainter,
        CompiledBlend2D
    };

    /// Stream of the document (its dictionary in the PDF syntax and its data)
    struct Stream
    {
        QByteArray dictionary;
        QByteArray data;
    };

    /// Creates a document with one page of the size 200 x 200 points
    /// \param content Content of the page
    /// \param resources Resources of the page in the PDF syntax, streams are referenced as @0, @1...
    /// \param streams Streams (a stream can reference the previous ones)
    static pdf::PDFDocument createDocument(const QByteArray& content, const QByteArray& resources = QByteArray("<< >>"), const std::vector<Stream>& streams = std::vector<Stream>());

    static pdf::PDFObject parse(const QByteArray& text);
    static pdf::PDFObject createStream(const QByteArray& dictionary, const QByteArray& data);

    static void compile(const pdf::PDFDocument& document, pdf::PDFPrecompiledPage* page);

    /// Draws the page, a point is a pixel
    static QImage draw(const pdf::PDFDocument& document, Mode mode);

    /// Returns gray level (0 is black) of the pixel at the point of the page
    static int getGray(const QImage& image, int x, int y);

    /// Returns columns of the image with some ink as ranges
    static std::vector<std::pair<int, int>> getInkColumns(const QImage& image);

    /// Checks, that the points of the page are painted, and the others are not
    static QString checkInk(const pdf::PDFDocument& document, const std::vector<QPoint>& painted, const std::vector<QPoint>& blank);

    static constexpr std::array MODES = { Mode::Direct, Mode::CompiledQPainter, Mode::CompiledBlend2D };
};

void PageDrawingTest::initTestCase()
{
    pdf::PDFExecutionPolicy::setStrategy(pdf::PDFExecutionPolicy::Strategy::SingleThreaded);
}

pdf::PDFObject PageDrawingTest::parse(const QByteArray& text)
{
    pdf::PDFParser parser(text, nullptr, pdf::PDFParser::None);
    return parser.getObject();
}

pdf::PDFObject PageDrawingTest::createStream(const QByteArray& dictionary, const QByteArray& data)
{
    pdf::PDFObject object = parse(dictionary);
    pdf::PDFDictionaryBuilder builder(*object.getDictionary());
    builder.setEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(data.size()));
    return pdf::PDFObject::createStream(pdf::PDFStream(std::move(builder), QByteArray(data)));
}

pdf::PDFDocument PageDrawingTest::createDocument(const QByteArray& content, const QByteArray& resources, const std::vector<Stream>& streams)
{
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 200, 200));

    std::vector<pdf::PDFObjectReference> references;
    auto resolve = [&references](QByteArray text)
    {
        for (size_t i = 0; i < references.size(); ++i)
        {
            text.replace("@" + QByteArray::number(qulonglong(i)), QByteArray::number(references[i].objectNumber) + " 0 R");
        }
        return text;
    };

    for (const Stream& stream : streams)
    {
        references.push_back(builder.addObject(createStream(resolve(stream.dictionary), stream.data)));
    }

    const pdf::PDFObjectReference contentReference = builder.addObject(createStream("<< >>", content));
    pdf::PDFDictionaryBuilder pageBuilder;
    pageBuilder.addEntry(pdf::PDFInplaceOrMemoryString("Resources"), parse(resolve(resources)));
    pageBuilder.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
    builder.mergeTo(page, pdf::PDFObject::createDictionary(std::move(pageBuilder)));
    return builder.build();
}

void PageDrawingTest::compile(const pdf::PDFDocument& document, pdf::PDFPrecompiledPage* page)
{
    pdf::PDFCMSGeneric cms;
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(&document), nullptr));
    pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
    pdf::PDFMeshQualitySettings meshQualitySettings;
    pdf::PDFRenderer renderer(&document, &fontCache, nullptr, &cms, &optionalContentActivity, pdf::PDFRenderer::getDefaultFeatures(), meshQualitySettings);
    renderer.compile(page, 0);
}

QImage PageDrawingTest::draw(const pdf::PDFDocument& document, Mode mode)
{
    const pdf::PDFRenderer::Features features = pdf::PDFRenderer::getDefaultFeatures();
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    const QRectF rectangle(0, 0, 200, 200);
    QImage image(rectangle.size().toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);

    if (mode == Mode::Direct)
    {
        pdf::PDFCMSGeneric cms;
        pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(&document), nullptr));
        pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
        pdf::PDFMeshQualitySettings meshQualitySettings;
        pdf::PDFRenderer renderer(&document, &fontCache, nullptr, &cms, &optionalContentActivity, features, meshQualitySettings);

        QPainter painter(&image);
        renderer.render(&painter, rectangle, 0);
        return image;
    }

    pdf::PDFPrecompiledPage compiledPage;
    compile(document, &compiledPage);
    const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(page, rectangle);

    if (mode == Mode::CompiledQPainter)
    {
        QPainter painter(&image);
        compiledPage.draw(&painter, page->getCropBox(), matrix, features, 1.0);
        return image;
    }

    pdf::PDFBLPaintDevice paintDevice(image, false);
    QPainter painter(&paintDevice);
    painter.fillRect(rectangle, Qt::white);
    compiledPage.draw(&painter, page->getCropBox(), matrix, features, 1.0);
    painter.end();
    return image;
}

int PageDrawingTest::getGray(const QImage& image, int x, int y)
{
    return qGray(image.pixel(x, image.height() - 1 - y));
}

std::vector<std::pair<int, int>> PageDrawingTest::getInkColumns(const QImage& image)
{
    std::vector<std::pair<int, int>> columns;
    for (int x = 0; x < image.width(); ++x)
    {
        bool hasInk = false;
        for (int y = 0; y < image.height() && !hasInk; ++y)
        {
            hasInk = qGray(image.pixel(x, y)) < 160;
        }

        if (hasInk)
        {
            if (!columns.empty() && columns.back().second == x - 1)
            {
                columns.back().second = x;
            }
            else
            {
                columns.emplace_back(x, x);
            }
        }
    }
    return columns;
}

QString PageDrawingTest::checkInk(const pdf::PDFDocument& document, const std::vector<QPoint>& painted, const std::vector<QPoint>& blank)
{
    QStringList errors;
    for (const Mode mode : MODES)
    {
        const QImage image = draw(document, mode);
        for (const QPoint& point : painted)
        {
            const int gray = getGray(image, point.x(), point.y());
            if (gray > 60)
            {
                errors << QString("mode %1: point %2, %3 is not painted (%4)").arg(int(mode)).arg(point.x()).arg(point.y()).arg(gray);
            }
        }

        for (const QPoint& point : blank)
        {
            const int gray = getGray(image, point.x(), point.y());
            if (gray < 250)
            {
                errors << QString("mode %1: point %2, %3 is painted (%4)").arg(int(mode)).arg(point.x()).arg(point.y()).arg(gray);
            }
        }
    }
    return errors.join("; ");
}

void PageDrawingTest::dashedLines()
{
    // Blend2D does not paint dashes, all dashed lines of the drawings were continuous
    const pdf::PDFDocument document = createDocument("4 w [10 10] 0 d 10 100 m 190 100 l S 100 10 m 100 90 l S");
    const QString error = checkInk(document,
                                   { QPoint(15, 100), QPoint(35, 100), QPoint(155, 100), QPoint(100, 15), QPoint(100, 35) },
                                   { QPoint(25, 100), QPoint(45, 100), QPoint(165, 100), QPoint(100, 25), QPoint(100, 45) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::dashPhase()
{
    // The phase is in the units of the user space, the pen needs it in the line widths.
    // The line starts by the gap here.
    const pdf::PDFDocument document = createDocument("4 w [20 20] 20 d 10 100 m 190 100 l S");
    const QString error = checkInk(document,
                                   { QPoint(35, 100), QPoint(45, 100), QPoint(75, 100) },
                                   { QPoint(15, 100), QPoint(25, 100), QPoint(55, 100) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::oddDashArray()
{
    // The array is repeated: 30 on, 10 off, 10 on, 30 off, 10 on, 10 off
    const pdf::PDFDocument document = createDocument("4 w [30 10 10] 0 d 10 100 m 190 100 l S");
    const QString error = checkInk(document,
                                   { QPoint(15, 100), QPoint(35, 100), QPoint(55, 100), QPoint(95, 100), QPoint(115, 100) },
                                   { QPoint(45, 100), QPoint(65, 100), QPoint(85, 100), QPoint(105, 100) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::corneredRectangle()
{
    // All corners of a closed path are joined, also the first one
    const pdf::PDFDocument document = createDocument("10 w 50 50 100 100 re S");
    const QString error = checkInk(document,
                                   { QPoint(47, 47), QPoint(152, 47), QPoint(152, 152), QPoint(47, 152), QPoint(100, 50) },
                                   { QPoint(100, 100), QPoint(42, 42), QPoint(158, 158) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::clippedLines()
{
    // Clipped by a rectangle: the line has its width
    pdf::PDFDocument document = createDocument("0 0 100 200 re W n 4 w 20 100 m 180 100 l S 50 20 m 50 80 l S");
    QString error = checkInk(document,
                             { QPoint(50, 100), QPoint(90, 100), QPoint(50, 50) },
                             { QPoint(110, 100), QPoint(150, 100), QPoint(50, 104), QPoint(50, 95), QPoint(54, 50), QPoint(45, 50) });
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // Clipped by a triangle: the line is not lost
    document = createDocument("20 20 m 180 20 l 100 180 l h W n 4 w 5 60 m 195 60 l S");
    error = checkInk(document,
                     { QPoint(60, 60), QPoint(100, 60), QPoint(140, 60) },
                     { QPoint(15, 60), QPoint(185, 60), QPoint(100, 66) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::dots()
{
    // Dots of the drawings are lines of zero length with the round caps
    for (const QByteArray& path : { QByteArray("60 100 m 60 100 l S"), QByteArray("60 100 m 60 100 l s"), QByteArray("60 100 m h S") })
    {
        const pdf::PDFDocument document = createDocument("1 J 1 j 12 w " + path);
        const QString error = checkInk(document,
                                       { QPoint(60, 100), QPoint(56, 100), QPoint(63, 100), QPoint(60, 104), QPoint(60, 96) },
                                       { QPoint(68, 100), QPoint(51, 100), QPoint(66, 106), QPoint(53, 93), QPoint(5, 5) });
        QVERIFY2(error.isEmpty(), qPrintable(path + ": " + error));
    }

    // Among the lines of one path
    pdf::PDFDocument document = createDocument("1 J 8 w 20 50 m 100 50 l 60 100 m 60 100 l 20 150 m 100 150 l S");
    QString error = checkInk(document, { QPoint(60, 50), QPoint(60, 100), QPoint(60, 150) }, { QPoint(60, 75), QPoint(60, 125), QPoint(70, 100) });
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // The other caps have no direction there, nothing is painted; a move alone is not a dot
    for (const QByteArray& content : { QByteArray("0 J 12 w 60 100 m 60 100 l S"), QByteArray("2 J 12 w 60 100 m 60 100 l S"), QByteArray("1 J 12 w 60 100 m 20 20 m 30 20 l S"), QByteArray("1 J 12 w 60 100 m 60 100 l n") })
    {
        document = createDocument(content);
        error = checkInk(document, { }, { QPoint(60, 100), QPoint(57, 100), QPoint(60, 103) });
        QVERIFY2(error.isEmpty(), qPrintable(content + ": " + error));
    }
}

void PageDrawingTest::dotsAreNotLines()
{
    // Snapping, fills and searches see the lines only
    const pdf::PDFDocument document = createDocument("1 J 8 w 60 100 m 60 100 l S 20 50 m 100 50 l S 20 150 m 100 150 l 60 120 m 60 120 l S");
    pdf::PDFPrecompiledPage page;
    compile(document, &page);

    int lines = 0;
    page.enumerateVectorPaths([&lines](const QPainterPath& path, const QTransform&)
    {
        for (int i = 1; i < path.elementCount(); ++i)
        {
            if (path.elementAt(i).isLineTo())
            {
                ++lines;
                QCOMPARE(qAbs(path.elementAt(i).x - path.elementAt(i - 1).x), 80.0);
            }
        }
    });
    QCOMPARE(lines, 2);

    // A place of the dot can be there only as a subpath with one point
    int vectorPaths = 0;
    for (const pdf::PDFPrecompiledPage::VectorPath& path : page.getVectorPaths())
    {
        if (path.points.size() > 1)
        {
            ++vectorPaths;
            QCOMPARE(QLineF(path.points.front(), path.points.back()).length(), 80.0);
        }
    }
    QCOMPARE(vectorPaths, 2);
}

void PageDrawingTest::missingGlyphs()
{
    // The first character has no glyph. The following text is moved by its width
    // and by the character spacing: 20 + 0.6 * 100 + 10 = 90
    const QByteArray resources = "<< /Font << /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica /FirstChar 1 /LastChar 2 /Widths [600 278] "
                                 "/Encoding << /Type /Encoding /Differences [1 /nonexistingglyph /I] >> >> >> >>";
    const pdf::PDFDocument document = createDocument("BT /F1 100 Tf 10 Tc 20 50 Td <0102> Tj ET", resources);

    for (const Mode mode : MODES)
    {
        const std::vector<std::pair<int, int>> columns = getInkColumns(draw(document, mode));
        QCOMPARE(columns.size(), size_t(1));
        QVERIFY2(columns.front().first >= 92 && columns.front().first <= 104, qPrintable(QString::number(columns.front().first)));
    }
}

void PageDrawingTest::widthsOfSubstitutedFonts()
{
    // The font is not embedded, the characters of another font are placed by the widths
    // of the document (which are real numbers here)
    const QByteArray resources = "<< /Font << /F1 << /Type /Font /Subtype /TrueType /BaseFont /SomeUnknownFont /FirstChar 73 /LastChar 73 /Widths [1500.5] /Encoding /WinAnsiEncoding "
                                 "/FontDescriptor << /Type /FontDescriptor /FontName /SomeUnknownFont /Flags 32 /FontBBox [0 -200 1000 900] /ItalicAngle 0 /Ascent 900 /Descent -200 /CapHeight 700 /StemV 80 >> >> >> >>";
    const pdf::PDFDocument document = createDocument("BT /F1 40 Tf 10 50 Td (III) Tj ET", resources);

    for (const Mode mode : MODES)
    {
        const std::vector<std::pair<int, int>> columns = getInkColumns(draw(document, mode));
        QCOMPARE(columns.size(), size_t(3));
        QVERIFY2(qAbs(columns[1].first - columns[0].first - 60) <= 1, qPrintable(QString::number(columns[1].first - columns[0].first)));
        QVERIFY2(qAbs(columns[2].first - columns[0].first - 120) <= 1, qPrintable(QString::number(columns[2].first - columns[0].first)));
    }
}

void PageDrawingTest::narrowedGlyphsOfSubstitutedFonts()
{
    // Glyphs of the substituted font are wider than the characters of the document,
    // they are narrowed, so they do not cover each other
    const QByteArray resources = "<< /Font << /F1 << /Type /Font /Subtype /TrueType /BaseFont /SomeUnknownFont /FirstChar 72 /LastChar 72 /Widths [300] /Encoding /WinAnsiEncoding "
                                 "/FontDescriptor << /Type /FontDescriptor /FontName /SomeUnknownFont /Flags 32 /FontBBox [0 -200 1000 900] /ItalicAngle 0 /Ascent 900 /Descent -200 /CapHeight 700 /StemV 80 >> >> >> >>";
    const pdf::PDFDocument document = createDocument("BT /F1 100 Tf 10 50 Td (HHH) Tj ET", resources);

    for (const Mode mode : MODES)
    {
        const std::vector<std::pair<int, int>> columns = getInkColumns(draw(document, mode));
        QCOMPARE(columns.size(), size_t(3));
        QVERIFY2(qAbs(columns[1].first - columns[0].first - 30) <= 1, qPrintable(QString::number(columns[1].first - columns[0].first)));
        QVERIFY2(columns[2].second <= 100, qPrintable(QString::number(columns[2].second)));
    }
}

void PageDrawingTest::softMaskOfOtherSize()
{
    // White image with an almost transparent soft mask, which has more pixels than the image.
    // It stays white on the white paper (the colors overflowed and the edges of such images
    // were black), on the black background it is dark gray.
    const QByteArray mask = "<< /Type /XObject /Subtype /Image /Width 12 /Height 12 /BitsPerComponent 8 /ColorSpace /DeviceGray >>";
    const QByteArray image = "<< /Type /XObject /Subtype /Image /Width 8 /Height 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /SMask @0 >>";
    const std::vector<Stream> streams = { Stream{ mask, QByteArray(144, char(0x20)) }, Stream{ image, QByteArray(64, char(0xFF)) } };
    const pdf::PDFDocument document = createDocument("0 g 100 0 100 200 re f q 80 0 0 80 10 10 cm /I1 Do Q q 80 0 0 80 110 10 cm /I1 Do Q", "<< /XObject << /I1 @1 >> >>", streams);

    for (const Mode mode : MODES)
    {
        const QImage result = draw(document, mode);
        const QString text = QString("mode %1: %2 %3").arg(int(mode)).arg(getGray(result, 50, 50)).arg(getGray(result, 150, 50));
        QVERIFY2(getGray(result, 50, 50) >= 253, qPrintable(text));
        QVERIFY2(qAbs(getGray(result, 150, 50) - 32) <= 3, qPrintable(text));
    }
}

void PageDrawingTest::softMaskWithMatte()
{
    // Colors of the image are already blended with the black matte color, they are not
    // multiplied by the alpha once more
    const QByteArray mask = "<< /Type /XObject /Subtype /Image /Width 8 /Height 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /Matte [0] >>";
    const QByteArray image = "<< /Type /XObject /Subtype /Image /Width 8 /Height 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /SMask @0 >>";
    const std::vector<Stream> streams = { Stream{ mask, QByteArray(64, char(0x80)) }, Stream{ image, QByteArray(64, char(0x80)) } };
    const pdf::PDFDocument document = createDocument("0 g 100 0 100 200 re f q 80 0 0 80 10 10 cm /I1 Do Q q 80 0 0 80 110 10 cm /I1 Do Q", "<< /XObject << /I1 @1 >> >>", streams);

    for (const Mode mode : MODES)
    {
        const QImage result = draw(document, mode);
        const QString text = QString("mode %1: %2 %3").arg(int(mode)).arg(getGray(result, 50, 50)).arg(getGray(result, 150, 50));
        QVERIFY2(getGray(result, 50, 50) >= 252, qPrintable(text));
        QVERIFY2(qAbs(getGray(result, 150, 50) - 128) <= 3, qPrintable(text));
    }
}

void PageDrawingTest::imageOpacity()
{
    // Opacity of the graphic state is used also outside of the transparency groups,
    // an image with a soft mask is not lighter than it should be
    const QByteArray image = "<< /Type /XObject /Subtype /Image /Width 8 /Height 8 /BitsPerComponent 8 /ColorSpace /DeviceGray >>";
    const QByteArray maskedImage = "<< /Type /XObject /Subtype /Image /Width 8 /Height 8 /BitsPerComponent 8 /ColorSpace /DeviceGray /SMask @0 >>";
    const std::vector<Stream> streams = { Stream{ image, QByteArray(64, char(0x80)) }, Stream{ image, QByteArray(64, char(0)) }, Stream{ maskedImage, QByteArray(64, char(0)) } };
    const pdf::PDFDocument document = createDocument("q /G1 gs q 80 0 0 80 10 10 cm /I1 Do Q q 80 0 0 80 110 10 cm /I2 Do Q Q q 80 0 0 80 110 110 cm /I2 Do Q q 80 0 0 80 10 110 cm /I1 Do Q",
                                                     "<< /ExtGState << /G1 << /Type /ExtGState /ca 0.5 >> >> /XObject << /I1 @1 /I2 @2 >> >>", streams);

    for (const Mode mode : MODES)
    {
        const QImage result = draw(document, mode);
        const QString text = QString("mode %1: %2 %3 %4 %5").arg(int(mode)).arg(getGray(result, 50, 50)).arg(getGray(result, 150, 50)).arg(getGray(result, 150, 150)).arg(getGray(result, 50, 150));
        QVERIFY2(qAbs(getGray(result, 50, 50) - 128) <= 3, qPrintable(text));
        QVERIFY2(qAbs(getGray(result, 150, 50) - 191) <= 3, qPrintable(text));
        QVERIFY2(qAbs(getGray(result, 150, 150) - 127) <= 3, qPrintable(text));
        QVERIFY2(getGray(result, 50, 150) <= 3, qPrintable(text));
    }
}

void PageDrawingTest::shadingPatternBoundingBox()
{
    // The bounding box of the shading clips the painted path, it does not replace it
    const QByteArray resources = "<< /Pattern << /P1 << /Type /Pattern /PatternType 2 /Shading << /ShadingType 2 /ColorSpace /DeviceGray /BBox [0 0 100 200] /Coords [0 0 200 0] /Extend [true true] "
                                 "/Function << /FunctionType 2 /Domain [0 1] /C0 [0] /C1 [0] /N 1 >> >> >> >> >>";
    for (const QByteArray& content : { QByteArray("/Pattern cs /P1 scn 50 50 100 100 re f"), QByteArray("2 0 0 2 0 0 cm /Pattern cs /P1 scn 25 25 50 50 re f"), QByteArray("2 0 0 2 0 0 cm /Pattern CS /P1 SCN 50 w 25 50 m 75 50 l S") })
    {
        const pdf::PDFDocument document = createDocument(content, resources);
        const QString error = checkInk(document,
                                       { QPoint(55, 100), QPoint(95, 100), QPoint(75, 55), QPoint(75, 145) },
                                       { QPoint(25, 100), QPoint(125, 100), QPoint(75, 25), QPoint(75, 175) });
        QVERIFY2(error.isEmpty(), qPrintable(content + ": " + error));
    }
}

void PageDrawingTest::longClippingText()
{
    // Text used as a clip: its glyphs were united one by one, which took minutes for a long text
    QByteArray content = "BT /F1 40 Tf 7 Tr 20 100 Td (III) Tj ET 0 0 200 200 re f";
    const QByteArray resources = "<< /Font << /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold >> >> >>";
    const QImage image = draw(createDocument(content, resources), Mode::Direct);
    int inkCount = 0;
    for (int x = 0; x < image.width(); ++x)
    {
        inkCount += qGray(image.pixel(x, image.height() / 2 - 10)) < 128 ? 1 : 0;
    }
    QVERIFY(inkCount > 5);
    QVERIFY(inkCount < 60);

    content = "BT /F1 4 Tf 7 Tr 4 TL 0 196 Td";
    for (int i = 0; i < 100; ++i)
    {
        content += " (The quick brown fox jumps over the lazy dog, THE QUICK BROWN FOX) '";
    }
    content += " ET 0 0 200 200 re f";

    QElapsedTimer timer;
    timer.start();
    draw(createDocument(content, resources), Mode::Direct);
    QVERIFY2(timer.elapsed() < 20000, qPrintable(QString::number(timer.elapsed())));
}

void PageDrawingTest::indexedImageDecode()
{
    // Two pixels with the samples 1 and 0. The decode array [1 0] exchanges the colors.
    const QByteArray image = "<< /Type /XObject /Subtype /Image /Width 2 /Height 1 /BitsPerComponent 1 /ColorSpace [/Indexed /DeviceGray 1 <00FF>] ";
    const std::vector<Stream> streams = { Stream{ image + ">>", QByteArray(1, char(0x80)) },
                                          Stream{ image + "/Decode [1 0] >>", QByteArray(1, char(0x80)) },
                                          Stream{ image + "/Decode [0 1] >>", QByteArray(1, char(0x80)) },
                                          Stream{ image + "/Decode [0 255] >>", QByteArray(1, char(0x80)) } };
    const pdf::PDFDocument document = createDocument("q 80 0 0 40 10 10 cm /I0 Do Q q 80 0 0 40 10 60 cm /I1 Do Q q 80 0 0 40 10 110 cm /I2 Do Q q 80 0 0 40 10 155 cm /I3 Do Q",
                                                     "<< /XObject << /I0 @0 /I1 @1 /I2 @2 /I3 @3 >> >>", streams);
    const QString error = checkInk(document,
                                   { QPoint(70, 30), QPoint(30, 80), QPoint(70, 130), QPoint(70, 175) },
                                   { QPoint(30, 30), QPoint(70, 80), QPoint(30, 130), QPoint(30, 175) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::inlineImageAbbreviations()
{
    // Name /I of the color space is /Indexed
    const QByteArray data("\x00\x01", 2);
    const pdf::PDFDocument document = createDocument("q 80 0 0 80 10 10 cm BI /W 2 /H 1 /BPC 8 /CS [/I /G 1 <00FF>] ID " + data + " EI Q 0 g 150 150 20 20 re f");
    const QString error = checkInk(document, { QPoint(30, 50), QPoint(160, 160) }, { QPoint(70, 50), QPoint(120, 50) });
    QVERIFY2(error.isEmpty(), qPrintable(error));
}

void PageDrawingTest::inlineImageData()
{
    // Letters EI are a part of the data (run length encoded), the image ends by the operator
    const QByteArray data("\x03\x01" "EI\xFF\x80", 6);
    const pdf::PDFDocument document = createDocument("q 160 0 0 80 10 10 cm BI /W 4 /H 1 /BPC 8 /CS /G /F /RL ID " + data + "\nEI Q 0 g 150 150 20 20 re f");
    const QString error = checkInk(document, { QPoint(30, 50), QPoint(160, 160) }, { QPoint(150, 50), QPoint(150, 120) });
    QVERIFY2(error.isEmpty(), qPrintable(error));

    for (const Mode mode : MODES)
    {
        const QImage image = draw(document, mode);
        QVERIFY(qAbs(getGray(image, 70, 50) - 'E') <= 2);
        QVERIFY(qAbs(getGray(image, 110, 50) - 'I') <= 2);
    }

    // The end mark of an ASCII filter is directly before the operator
    const pdf::PDFDocument hexDocument = createDocument("q 160 0 0 80 10 10 cm BI /W 2 /H 1 /BPC 8 /CS /G /F /AHx ID 00FF>EI Q 0 g 150 150 20 20 re f");
    const QString hexError = checkInk(hexDocument, { QPoint(50, 50), QPoint(160, 160) }, { QPoint(130, 50) });
    QVERIFY2(hexError.isEmpty(), qPrintable(hexError));
}

void PageDrawingTest::tilingPatternOrigin()
{
    // The tiles are placed from the origin of the pattern, not from the painted area,
    // also when the origin is behind the area. The painted rectangle is not a part of
    // the content of the first tile.
    const std::vector<Stream> streams = { Stream{ "<< /Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 20 20] /XStep 20 /YStep 20 /Resources << >> >>", "0 g 0 0 10 10 re f" },
                                          Stream{ "<< /Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 20 20] /XStep 20 /YStep -20 /Matrix [1 0 0 1 100 100] /Resources << >> >>", "0 g 0 0 10 10 re f" } };

    for (const QByteArray& pattern : { QByteArray("/P1"), QByteArray("/P2") })
    {
        const pdf::PDFDocument document = createDocument("/Pattern cs " + pattern + " scn 15 15 100 100 re f", "<< /Pattern << /P1 @0 /P2 @1 >> >>", streams);
        const QString error = checkInk(document,
                                       { QPoint(25, 25), QPoint(45, 25), QPoint(105, 105), QPoint(25, 85) },
                                       { QPoint(17, 17), QPoint(35, 35), QPoint(35, 25), QPoint(5, 5), QPoint(125, 25) });
        QVERIFY2(error.isEmpty(), qPrintable(pattern + ": " + error));
    }
}

QTEST_MAIN(PageDrawingTest)

#include "tst_pagedrawingtest.moc"
