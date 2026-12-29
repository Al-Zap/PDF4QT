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


#include "pdfdocumentcreator.h"
#include "pdfcadimport.h"
#include "pdfbatchprocessor.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfcatalog.h"
#include "pdfrenderer.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfoptionalcontent.h"
#include "pdfcolorspaces.h"
#include "pdfconstants.h"
#include "pdfcreatedocumentdialog.h"

#include <QtTest>
#include <QPainter>
#include <QProcess>
#include <QImageWriter>
#include <QImageReader>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QPushButton>
#include <QComboBox>
#include <QCheckBox>
#include <QLabel>
#include <QSettings>
#include <QStandardPaths>
#include <QtEndian>

using namespace pdf;

class DocumentCreatorTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void test_file_kinds();
    void test_settings_json();
    void test_layout();
    void test_jpeg_embedded_as_is();
    void test_jpeg_orientation_data();
    void test_jpeg_orientation();
    void test_cmyk_and_gray_jpeg();
    void test_png_alpha_gray_mono();
    void test_two_color_images();
    void test_large_scan();
    void test_multi_page_tiff();
    void test_damaged_page_of_tiff();
    void test_several_files_with_bookmarks();
    void test_failed_files();
    void test_office_without_converter();
    void test_office_by_libreoffice();
    void test_batch_converts_images();
    void test_pdftool_create();
    void test_dialog();
    void test_cad_warnings();
    void test_batch_settings_cad_scale();

private:
    static QImage createQuadrantImage(int width, int height);
    static QImage renderPage(const PDFDocument& document, PDFInteger pageIndex, QSize size);
    static std::vector<const PDFStream*> getImageStreams(const PDFDocument& document);
    static QByteArray getName(const PDFDocument& document, const PDFStream* stream, const char* key);
    static bool isColorClose(QRgb color, QRgb expected, int tolerance);
    static QString getPdfToolPath();
    QString writeJpeg(const QString& name, const QImage& image, QImageIOHandler::Transformations transformation = QImageIOHandler::TransformationNone);
    QString writeImage(const QString& name, const QImage& image, const char* format);

    QTemporaryDir m_directory;
};

void DocumentCreatorTest::initTestCase()
{
    // Without the names, QSettings of Windows does not store the settings of the dialog
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Document Creator Test");
    QVERIFY(m_directory.isValid());
}

QImage DocumentCreatorTest::createQuadrantImage(int width, int height)
{
    QImage image(width, height, QImage::Format_RGB32);
    QPainter painter(&image);
    painter.fillRect(0, 0, width / 2, height / 2, Qt::red);
    painter.fillRect(width / 2, 0, width - width / 2, height / 2, Qt::green);
    painter.fillRect(0, height / 2, width / 2, height - height / 2, Qt::blue);
    painter.fillRect(width / 2, height / 2, width - width / 2, height - height / 2, Qt::yellow);
    painter.end();
    return image;
}

QImage DocumentCreatorTest::renderPage(const PDFDocument& document, PDFInteger pageIndex, QSize size)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(&document);
    PDFCMSPointer cms = cmsManager.getCurrentCMS();
    PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());

    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    renderer.render(&painter, QRectF(QPointF(0, 0), size), pageIndex);
    painter.end();
    return image;
}

std::vector<const PDFStream*> DocumentCreatorTest::getImageStreams(const PDFDocument& document)
{
    std::vector<const PDFStream*> streams;
    for (const auto& entry : document.getStorage().getObjects())
    {
        if (entry.object.isStream() && getName(document, entry.object.getStream(), "Subtype") == "Image" && !entry.object.getStream()->getDictionary()->hasKey("SMaskInData"))
        {
            streams.push_back(entry.object.getStream());
        }
    }
    return streams;
}

QByteArray DocumentCreatorTest::getName(const PDFDocument& document, const PDFStream* stream, const char* key)
{
    PDFDocumentDataLoaderDecorator loader(&document);
    return loader.readNameFromDictionary(stream->getDictionary(), key);
}

bool DocumentCreatorTest::isColorClose(QRgb color, QRgb expected, int tolerance)
{
    return std::abs(qRed(color) - qRed(expected)) <= tolerance && std::abs(qGreen(color) - qGreen(expected)) <= tolerance && std::abs(qBlue(color) - qBlue(expected)) <= tolerance;
}

QString DocumentCreatorTest::getPdfToolPath()
{
    QDir directory(QCoreApplication::applicationDirPath());
    for (const QString& name : { QStringLiteral("PdfTool"), QStringLiteral("PdfTool.exe") })
    {
        if (directory.exists(name))
        {
            return directory.absoluteFilePath(name);
        }
    }
    return QString();
}

QString DocumentCreatorTest::writeJpeg(const QString& name, const QImage& image, QImageIOHandler::Transformations transformation)
{
    const QString fileName = m_directory.filePath(name);
    QImageWriter writer(fileName, "jpeg");
    writer.setQuality(95);
    writer.setTransformation(transformation);
    if (!writer.write(image))
    {
        return QString();
    }
    return fileName;
}

QString DocumentCreatorTest::writeImage(const QString& name, const QImage& image, const char* format)
{
    const QString fileName = m_directory.filePath(name);
    return image.save(fileName, format) ? fileName : QString();
}

void DocumentCreatorTest::test_file_kinds()
{
    QCOMPARE(PDFDocumentCreator::getFileKind("a/b/plan.PDF"), PDFDocumentCreator::FileKind::Pdf);
    QCOMPARE(PDFDocumentCreator::getFileKind("photo.JPG"), PDFDocumentCreator::FileKind::Image);
    QCOMPARE(PDFDocumentCreator::getFileKind("photo.jpeg"), PDFDocumentCreator::FileKind::Image);
    QCOMPARE(PDFDocumentCreator::getFileKind("scan.png"), PDFDocumentCreator::FileKind::Image);
    QCOMPARE(PDFDocumentCreator::getFileKind("spec.docx"), PDFDocumentCreator::FileKind::Word);
    QCOMPARE(PDFDocumentCreator::getFileKind("spec.rtf"), PDFDocumentCreator::FileKind::Word);
    QCOMPARE(PDFDocumentCreator::getFileKind("takeoff.xlsx"), PDFDocumentCreator::FileKind::Excel);
    QCOMPARE(PDFDocumentCreator::getFileKind("takeoff.csv"), PDFDocumentCreator::FileKind::Excel);
    QCOMPARE(PDFDocumentCreator::getFileKind("deck.pptx"), PDFDocumentCreator::FileKind::PowerPoint);
    QCOMPARE(PDFDocumentCreator::getFileKind("drawing.dwg"), PDFDocumentCreator::FileKind::Cad);
    QCOMPARE(PDFDocumentCreator::getFileKind("drawing.DXF"), PDFDocumentCreator::FileKind::Cad);
    QCOMPARE(PDFDocumentCreator::getFileKind("drawing.dgn"), PDFDocumentCreator::FileKind::Unsupported);
    QCOMPARE(PDFDocumentCreator::getFileKind("noextension"), PDFDocumentCreator::FileKind::Unsupported);

    QVERIFY(PDFDocumentCreator::isConvertibleFile("photo.jpg"));
    QVERIFY(PDFDocumentCreator::isConvertibleFile("spec.doc"));
    QVERIFY(!PDFDocumentCreator::isConvertibleFile("plan.pdf"));
    QVERIFY(PDFDocumentCreator::isSupportedFile("plan.pdf"));
    QVERIFY(!PDFDocumentCreator::isSupportedFile("notes.txt"));

    const QString filter = PDFDocumentCreator::getFileDialogFilter(true);
    QVERIFY(filter.contains("*.pdf"));
    QVERIFY(filter.contains("*.jpg"));
    QVERIFY(filter.contains("*.docx"));
    QVERIFY(!PDFDocumentCreator::getFileDialogFilter(false).contains("PDF documents"));
    QVERIFY(!PDFDocumentCreator::getOfficeConverterDescription().isEmpty());
}

void DocumentCreatorTest::test_settings_json()
{
    PDFDocumentCreatorSettings settings;
    QCOMPARE(PDFDocumentCreatorSettings::fromJson(settings.toJson()), settings);

    settings.pageSize = PDFDocumentCreatorSettings::PageSize::Tabloid;
    settings.orientation = PDFDocumentCreatorSettings::Orientation::Landscape;
    settings.placement = PDFDocumentCreatorSettings::ImagePlacement::ShrinkOnly;
    settings.marginMM = 6.35;
    settings.bookmarkEachFile = false;
    settings.officeConverter = PDFDocumentCreatorSettings::OfficeConverter::LibreOffice;
    settings.officeTimeoutSeconds = 120;
    QCOMPARE(PDFDocumentCreatorSettings::fromJson(settings.toJson()), settings);

    for (int i = 0; i < int(PDFDocumentCreatorSettings::PageSize::PageSizeCount); ++i)
    {
        settings.pageSize = PDFDocumentCreatorSettings::PageSize(i);
        QCOMPARE(PDFDocumentCreatorSettings::fromJson(settings.toJson()).pageSize, settings.pageSize);
        QVERIFY(!PDFDocumentCreatorSettings::getPageSizeName(settings.pageSize).isEmpty());
    }

    // Unknown values keep the defaults, values out of range are limited
    QJsonObject invalid;
    invalid["pageSize"] = "huge";
    invalid["marginMM"] = -5.0;
    invalid["officeTimeoutSeconds"] = 1;
    const PDFDocumentCreatorSettings fromInvalid = PDFDocumentCreatorSettings::fromJson(invalid);
    QCOMPARE(fromInvalid.pageSize, PDFDocumentCreatorSettings::PageSize::Letter);
    QCOMPARE(fromInvalid.marginMM, 0.0);
    QCOMPARE(fromInvalid.officeTimeoutSeconds, 10);

    // Batch settings carry the conversion settings
    PDFBatchSettings batchSettings;
    batchSettings.actions.push_back(PDFBatchAction::create(PDFBatchAction::Type::Optimize));
    batchSettings.creation.pageSize = PDFDocumentCreatorSettings::PageSize::A4;
    const PDFBatchSettings readBatchSettings = PDFBatchSettings::fromJson(batchSettings.toJson(), nullptr);
    QCOMPARE(readBatchSettings.creation, batchSettings.creation);
}

void DocumentCreatorTest::test_layout()
{
    PDFDocumentCreatorSettings settings;
    QRectF pageRect;
    QRectF imageRect;

    // Wide image on a landscape letter page, fitted and centered
    PDFDocumentCreator::layoutImage(settings, QSizeF(400, 200), &pageRect, &imageRect);
    QCOMPARE(pageRect, QRectF(0, 0, 792, 612));
    QCOMPARE(imageRect.width(), 792.0);
    QCOMPARE(imageRect.height(), 396.0);
    QCOMPARE(imageRect.center(), pageRect.center());

    // Tall image in portrait, margins of 1/2 inch
    settings.marginMM = 12.7;
    PDFDocumentCreator::layoutImage(settings, QSizeF(100, 400), &pageRect, &imageRect);
    QCOMPARE(pageRect, QRectF(0, 0, 612, 792));
    QVERIFY(qFuzzyCompare(imageRect.height(), 792.0 - 72.0));
    QVERIFY(qFuzzyCompare(imageRect.top(), 36.0));

    // Forced orientation
    settings.marginMM = 0.0;
    settings.orientation = PDFDocumentCreatorSettings::Orientation::Portrait;
    PDFDocumentCreator::layoutImage(settings, QSizeF(400, 200), &pageRect, &imageRect);
    QCOMPARE(pageRect, QRectF(0, 0, 612, 792));
    QCOMPARE(imageRect.width(), 612.0);

    // A small image keeps its size with ShrinkOnly
    settings.placement = PDFDocumentCreatorSettings::ImagePlacement::ShrinkOnly;
    PDFDocumentCreator::layoutImage(settings, QSizeF(100, 50), &pageRect, &imageRect);
    QCOMPARE(imageRect.size(), QSizeF(100, 50));
    QCOMPARE(imageRect.center(), pageRect.center());

    // Page of the size of the image, with a margin; huge images are limited to 200 inches
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    settings.marginMM = 25.4;
    PDFDocumentCreator::layoutImage(settings, QSizeF(300, 200), &pageRect, &imageRect);
    QCOMPARE(pageRect, QRectF(0, 0, 444, 344));
    QCOMPARE(imageRect, QRectF(72, 72, 300, 200));

    settings.marginMM = 0.0;
    PDFDocumentCreator::layoutImage(settings, QSizeF(30000, 15000), &pageRect, &imageRect);
    QCOMPARE(pageRect.width(), 14400.0);
    QCOMPARE(pageRect.height(), 7200.0);
}

void DocumentCreatorTest::test_jpeg_embedded_as_is()
{
    const QString fileName = writeJpeg("photo.jpg", createQuadrantImage(400, 200));
    QVERIFY(!fileName.isEmpty());

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QByteArray data = file.readAll();

    PDFDocumentCreator creator{ PDFDocumentCreatorSettings() };
    PDFDocument document;
    PDFOperationResult result = creator.createImageDocument(fileName, &document);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox(), QRectF(0, 0, 792, 612));
    QCOMPARE(document.getInfo()->title, QString("photo"));

    const std::vector<const PDFStream*> images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(1));
    QCOMPARE(getName(document, images.front(), "Filter"), QByteArray("DCTDecode"));
    QCOMPARE(getName(document, images.front(), "ColorSpace"), QByteArray("DeviceRGB"));
    QCOMPARE(*images.front()->getContent(), data);

    // Written and read again, the colors are at their places
    QBuffer buffer;
    buffer.open(QBuffer::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(&buffer, &document));
    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument readDocument = reader.readFromBuffer(buffer.data());
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    const QImage rendered = renderPage(readDocument, 0, QSize(792, 612));
    QVERIFY(isColorClose(rendered.pixel(200, 200), qRgb(255, 0, 0), 40));
    QVERIFY(isColorClose(rendered.pixel(600, 200), qRgb(0, 255, 0), 40));
    QVERIFY(isColorClose(rendered.pixel(200, 400), qRgb(0, 0, 255), 40));
    QVERIFY(isColorClose(rendered.pixel(600, 400), qRgb(255, 255, 0), 40));

    // The image fills the width of the page, white stripes above and below it
    QVERIFY(isColorClose(rendered.pixel(400, 50), qRgb(255, 255, 255), 5));
    QVERIFY(isColorClose(rendered.pixel(400, 560), qRgb(255, 255, 255), 5));
}

void DocumentCreatorTest::test_jpeg_orientation_data()
{
    QTest::addColumn<int>("orientation");
    for (int orientation = 1; orientation <= 8; ++orientation)
    {
        QTest::newRow(qPrintable(QStringLiteral("EXIF orientation %1").arg(orientation))) << orientation;
    }
}

void DocumentCreatorTest::test_jpeg_orientation()
{
    QFETCH(int, orientation);

    // Photos of phones are stored as taken and turned by the EXIF orientation.
    // The writer of Qt does not write it, the APP1 segment is inserted behind SOI.
    const QString fileName = writeJpeg(QStringLiteral("orientation-%1.jpg").arg(orientation), createQuadrantImage(240, 120));
    QVERIFY(!fileName.isEmpty());

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QByteArray data = file.readAll();
    file.close();

    QByteArray exif("Exif\0\0MM\0\x2A\0\0\0\x08\0\x01\x01\x12\0\x03\0\0\0\x01\0\0\0\0\0\0\0\0", 32);
    exif[25] = char(orientation);
    QByteArray segment("\xFF\xE1", 2);
    segment.append(char(0));
    segment.append(char(exif.size() + 2));
    segment.append(exif);
    data.insert(2, segment);
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write(data);
    file.close();

    QImageReader checkReader(fileName);
    QVERIFY(orientation == 1 || checkReader.transformation() != QImageIOHandler::TransformationNone);

    QImageReader reader(fileName);
    reader.setAutoTransform(true);
    const QImage expected = reader.read();
    QVERIFY(!expected.isNull());

    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    PDFDocumentCreator creator(settings);
    PDFDocument document;
    PDFOperationResult result = creator.createImageDocument(fileName, &document);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    // The image data are not decoded and compressed again
    const std::vector<const PDFStream*> images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(1));
    QCOMPARE(getName(document, images.front(), "Filter"), QByteArray("DCTDecode"));

    // The page has the shape of the displayed photo
    const QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY(qAbs(mediaBox.width() / mediaBox.height() - qreal(expected.width()) / expected.height()) < 0.01);

    const QSize renderSize = expected.size();
    const QImage rendered = renderPage(document, 0, renderSize);
    for (const QPointF& relative : { QPointF(0.25, 0.25), QPointF(0.75, 0.25), QPointF(0.25, 0.75), QPointF(0.75, 0.75) })
    {
        const QPoint point(int(relative.x() * renderSize.width()), int(relative.y() * renderSize.height()));
        QVERIFY2(isColorClose(rendered.pixel(point), expected.pixel(point), 50), qPrintable(QStringLiteral("Point %1, %2").arg(point.x()).arg(point.y())));
    }
}

void DocumentCreatorTest::test_cmyk_and_gray_jpeg()
{
    QImage gray(64, 32, QImage::Format_Grayscale8);
    gray.fill(80);
    const QString grayFile = writeJpeg("gray.jpg", gray);
    QVERIFY(!grayFile.isEmpty());

    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    PDFDocumentCreator creator(settings);
    PDFDocument document;
    QVERIFY(creator.createImageDocument(grayFile, &document));
    std::vector<const PDFStream*> images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(1));
    QCOMPARE(getName(document, images.front(), "ColorSpace"), QByteArray("DeviceGray"));

    QImage cmyk(64, 32, QImage::Format_CMYK8888);
    // QImage::fill paints by QPainter, which can't paint on CMYK images in Qt 6.11.3
    for (int y = 0; y < cmyk.height(); ++y)
    {
        uchar* line = cmyk.scanLine(y);
        for (int x = 0; x < cmyk.width(); ++x)
        {
            line[4 * x + 0] = 0;
            line[4 * x + 1] = 255;
            line[4 * x + 2] = 255;
            line[4 * x + 3] = 0;
        }
    }
    const QString cmykFile = writeJpeg("cmyk.jpg", cmyk);
    if (cmykFile.isEmpty())
    {
        QSKIP("The JPEG writer of Qt does not write CMYK images");
    }

    // CMYK files are decoded (as Qt decodes them) and compressed losslessly
    QVERIFY(creator.createImageDocument(cmykFile, &document));
    images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(1));
    QCOMPARE(getName(document, images.front(), "ColorSpace"), QByteArray("DeviceRGB"));
    QCOMPARE(getName(document, images.front(), "Filter"), QByteArray("FlateDecode"));

    const QImage expected = QImage(cmykFile).convertToFormat(QImage::Format_RGB32);
    const QImage rendered = renderPage(document, 0, QSize(64, 32));
    QVERIFY(isColorClose(rendered.pixel(32, 16), expected.pixel(32, 16), 10));
}

void DocumentCreatorTest::test_png_alpha_gray_mono()
{
    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    PDFDocumentCreator creator(settings);

    // Transparent image: lossless image with a soft mask
    QImage alpha(100, 50, QImage::Format_ARGB32);
    alpha.fill(Qt::transparent);
    QPainter painter(&alpha);
    painter.fillRect(0, 0, 50, 50, QColor(0, 0, 255));
    painter.end();
    alpha.setDotsPerMeterX(3937); // 100 ppi
    alpha.setDotsPerMeterY(3937);
    const QString alphaFile = writeImage("alpha.png", alpha, "png");
    PDFDocument document;
    QVERIFY(creator.createImageDocument(alphaFile, &document));

    std::vector<const PDFStream*> images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(2));
    bool hasSoftMask = false;
    for (const PDFStream* stream : images)
    {
        QCOMPARE(getName(document, stream, "Filter"), QByteArray("FlateDecode"));
        hasSoftMask = hasSoftMask || stream->getDictionary()->hasKey("SMask");
    }
    QVERIFY(hasSoftMask);

    // 100 x 50 pixels at 100 ppi
    const QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY(qAbs(mediaBox.width() - 72.0) < 0.1);
    QVERIFY(qAbs(mediaBox.height() - 36.0) < 0.1);

    const QImage rendered = renderPage(document, 0, QSize(100, 50));
    QVERIFY(isColorClose(rendered.pixel(25, 25), qRgb(0, 0, 255), 5));
    QVERIFY(isColorClose(rendered.pixel(75, 25), qRgb(255, 255, 255), 5));

    // Gray image
    QImage gray(40, 40, QImage::Format_Grayscale8);
    gray.fill(100);
    QVERIFY(creator.createImageDocument(writeImage("gray.png", gray, "png"), &document));
    images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(1));
    QCOMPARE(getName(document, images.front(), "ColorSpace"), QByteArray("DeviceGray"));

    // Bitonal image keeps one bit per pixel, black stays black
    QImage mono(64, 64, QImage::Format_Mono);
    mono.setColorTable({ qRgb(255, 255, 255), qRgb(0, 0, 0) });
    mono.fill(0);
    for (int y = 0; y < 32; ++y)
    {
        for (int x = 0; x < 64; ++x)
        {
            mono.setPixel(x, y, 1);
        }
    }
    QVERIFY(creator.createImageDocument(writeImage("mono.bmp", mono, "bmp"), &document));
    images = getImageStreams(document);
    QCOMPARE(images.size(), size_t(1));
    PDFDocumentDataLoaderDecorator loader(&document);
    QCOMPARE(loader.readIntegerFromDictionary(images.front()->getDictionary(), "BitsPerComponent", 0), PDFInteger(1));
    const QImage renderedMono = renderPage(document, 0, QSize(64, 64));
    QVERIFY(isColorClose(renderedMono.pixel(32, 10), qRgb(0, 0, 0), 5));
    QVERIFY(isColorClose(renderedMono.pixel(32, 54), qRgb(255, 255, 255), 5));
}

void DocumentCreatorTest::test_two_color_images()
{
    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    PDFDocumentCreator creator(settings);

    // The left half has the first color, the right half the second one
    auto createMono = [](QRgb left, QRgb right)
    {
        QImage image(64, 64, QImage::Format_Mono);
        image.setColorTable({ left, right });
        image.fill(0);
        for (int y = 0; y < 64; ++y)
        {
            for (int x = 32; x < 64; ++x)
            {
                image.setPixel(x, y, 1);
            }
        }
        return image;
    };

    // Red logo on white
    PDFDocument document;
    QVERIFY(creator.createImageDocument(writeImage("red logo.png", createMono(qRgb(255, 255, 255), qRgb(255, 0, 0)), "png"), &document));
    QImage rendered = renderPage(document, 0, QSize(64, 64));
    QVERIFY(isColorClose(rendered.pixel(10, 32), qRgb(255, 255, 255), 5));
    QVERIFY(isColorClose(rendered.pixel(54, 32), qRgb(255, 0, 0), 5));

    // Black drawing on a transparent paper
    QVERIFY(creator.createImageDocument(writeImage("transparent logo.png", createMono(qRgba(0, 0, 0, 0), qRgb(0, 0, 0)), "png"), &document));
    rendered = renderPage(document, 0, QSize(64, 64));
    QVERIFY(isColorClose(rendered.pixel(10, 32), qRgb(255, 255, 255), 5));
    QVERIFY(isColorClose(rendered.pixel(54, 32), qRgb(0, 0, 0), 5));

    // Black and white images keep one bit per pixel with both orders of the colors
    for (const bool blackFirst : { true, false })
    {
        const QRgb black = qRgb(0, 0, 0);
        const QRgb white = qRgb(255, 255, 255);
        QVERIFY(creator.createImageDocument(writeImage("mono.bmp", blackFirst ? createMono(black, white) : createMono(white, black), "bmp"), &document));
        PDFDocumentDataLoaderDecorator loader(&document);
        QCOMPARE(loader.readIntegerFromDictionary(getImageStreams(document).front()->getDictionary(), "BitsPerComponent", 0), PDFInteger(1));
        rendered = renderPage(document, 0, QSize(64, 64));
        QVERIFY(isColorClose(rendered.pixel(10, 32), blackFirst ? black : white, 5));
        QVERIFY(isColorClose(rendered.pixel(54, 32), blackFirst ? white : black, 5));
    }
}

void DocumentCreatorTest::test_large_scan()
{
    // Black and white 24 x 36 in sheet at 300 DPI (Qt counts it as 297 MB, its default limit is 256 MB)
    QImage scan(10800, 7200, QImage::Format_Mono);
    scan.setColorTable({ qRgb(255, 255, 255), qRgb(0, 0, 0) });
    scan.fill(0);
    scan.setDotsPerMeterX(11811);
    scan.setDotsPerMeterY(11811);
    const QString fileName = writeImage("large scan.png", scan, "png");
    QVERIFY(!fileName.isEmpty());

    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    PDFDocumentCreator creator(settings);
    PDFDocument document;
    const PDFOperationResult result = creator.createImageDocument(fileName, &document);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));
    const QSizeF size = document.getCatalog()->getPage(0)->getMediaBox().size();
    QVERIFY(qAbs(size.width() - 2592.0) < 1.0 && qAbs(size.height() - 1728.0) < 1.0);
}

void DocumentCreatorTest::test_multi_page_tiff()
{
    if (!PDFDocumentCreator::getImageExtensions().contains("tiff"))
    {
        QSKIP("The TIFF image plugin of Qt is not available");
    }

    // Three pages: color 120 x 80, bitonal 160 x 200, gray 100 x 100, all at 100 ppi
    const QString fileName = QStringLiteral(PDF4QT_UNIT_TESTS_DATA_DIRECTORY) + QStringLiteral("/three-page-scan.tif");
    QVERIFY(QFileInfo::exists(fileName));

    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    PDFDocumentCreator creator(settings);
    PDFDocument document;
    PDFOperationResult result = creator.createImageDocument(fileName, &document);
    QVERIFY2(result, qPrintable(result.getErrorMessage()));

    QCOMPARE(document.getCatalog()->getPageCount(), size_t(3));
    const QSizeF expectedSizes[] = { QSizeF(86.4, 57.6), QSizeF(115.2, 144.0), QSizeF(72.0, 72.0) };
    for (size_t i = 0; i < 3; ++i)
    {
        const QSizeF size = document.getCatalog()->getPage(i)->getMediaBox().size();
        QVERIFY2(qAbs(size.width() - expectedSizes[i].width()) < 0.1 && qAbs(size.height() - expectedSizes[i].height()) < 0.1, qPrintable(QStringLiteral("Page %1: %2 x %3").arg(i + 1).arg(size.width()).arg(size.height())));
    }

    const QImage first = renderPage(document, 0, QSize(120, 80));
    QVERIFY(isColorClose(first.pixel(30, 40), qRgb(255, 0, 0), 5));
    QVERIFY(isColorClose(first.pixel(90, 40), qRgb(0, 0, 255), 5));

    const QImage second = renderPage(document, 1, QSize(160, 200));
    QVERIFY(isColorClose(second.pixel(80, 40), qRgb(0, 0, 0), 5));
    QVERIFY(isColorClose(second.pixel(80, 150), qRgb(255, 255, 255), 5));
}

void DocumentCreatorTest::test_damaged_page_of_tiff()
{
    if (!PDFDocumentCreator::getImageExtensions().contains("tiff"))
    {
        QSKIP("The TIFF image plugin of Qt is not available");
    }

    QFile original(QStringLiteral(PDF4QT_UNIT_TESTS_DATA_DIRECTORY) + QStringLiteral("/three-page-scan.tif"));
    QVERIFY(original.open(QFile::ReadOnly));
    QByteArray data = original.readAll();
    QVERIFY(data.startsWith("II*"));

    // The second page gets an unknown compression (entry 259 of its directory)
    auto read16 = [&data](qsizetype offset) { return qFromLittleEndian<quint16>(data.constData() + offset); };
    auto read32 = [&data](qsizetype offset) { return qFromLittleEndian<quint32>(data.constData() + offset); };
    const qsizetype firstDirectory = read32(4);
    const qsizetype directory = read32(firstDirectory + 2 + 12 * read16(firstDirectory));
    bool isDamaged = false;
    for (int i = 0; i < read16(directory); ++i)
    {
        const qsizetype entry = directory + 2 + 12 * i;
        if (read16(entry) == 259)
        {
            qToLittleEndian<quint16>(65000, data.data() + entry + 8);
            isDamaged = true;
        }
    }
    QVERIFY(isDamaged);

    const QString fileName = m_directory.filePath("damaged scan.tif");
    QFile damaged(fileName);
    QVERIFY(damaged.open(QFile::WriteOnly));
    QCOMPARE(damaged.write(data), qint64(data.size()));
    damaged.close();

    // The other pages are created and the missing one is reported
    PDFDocumentCreatorSettings settings;
    settings.pageSize = PDFDocumentCreatorSettings::PageSize::FitImage;
    const PDFDocumentCreator::Result result = PDFDocumentCreator(settings).createDocument({ fileName });
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(result.document->getCatalog()->getPageCount(), size_t(2));
    QVERIFY(qAbs(result.document->getCatalog()->getPage(1)->getMediaBox().width() - 72.0) < 0.1);
    QCOMPARE(result.warnings.size(), 1);
    QVERIFY(result.warnings.front().contains("damaged scan.tif"));
    QVERIFY(result.warnings.front().endsWith(": 2."));
}

void DocumentCreatorTest::test_several_files_with_bookmarks()
{
    const QString jpegFile = writeJpeg("site photo.jpg", createQuadrantImage(300, 400));
    const QString pngFile = writeImage("detail.png", createQuadrantImage(200, 100), "png");

    // A PDF document of two pages
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 612, 792));
    builder.appendPage(QRectF(0, 0, 792, 612));
    builder.setDocumentTitle("Cut Sheet");
    PDFDocument pdfDocument = builder.build();
    const QString pdfFile = m_directory.filePath("cutsheet.pdf");
    PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(pdfFile, &pdfDocument, false));

    PDFDocumentCreatorSettings settings;
    PDFDocumentCreator creator(settings);

    QList<int> progressIndices;
    PDFDocumentCreator::Result result = creator.createDocument({ jpegFile, pdfFile, pngFile }, [&](int index, int count, const QString&) { progressIndices << index; QCOMPARE(count, 3); });
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(progressIndices, QList<int>({ 0, 1, 2, 3 }));

    const PDFDocument& document = *result.document;
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(4));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox(), QRectF(0, 0, 612, 792));
    QCOMPARE(document.getCatalog()->getPage(2)->getMediaBox(), QRectF(0, 0, 792, 612));
    QCOMPARE(document.getCatalog()->getPage(3)->getMediaBox(), QRectF(0, 0, 792, 612));

    // A bookmark for each file
    QSharedPointer<PDFOutlineItem> outline = document.getCatalog()->getOutlineRootPtr();
    QVERIFY(outline);
    QStringList titles;
    for (size_t i = 0; i < outline->getChildCount(); ++i)
    {
        titles << outline->getChild(i)->getTitle();
    }
    // The names of the files, not the titles of the PDF files (often "Microsoft Word - Document1")
    QCOMPARE(titles, QStringList({ "site photo", "cutsheet", "detail" }));

    // A single PDF document keeps its title
    result = creator.createDocument({ pdfFile });
    QVERIFY(result.isSuccess());
    QCOMPARE(result.document->getInfo()->title, QString("Cut Sheet"));

    // Without the bookmarks
    settings.bookmarkEachFile = false;
    PDFDocumentCreator creatorWithoutBookmarks(settings);
    result = creatorWithoutBookmarks.createDocument({ jpegFile, pngFile });
    QVERIFY(result.isSuccess());
    outline = result.document->getCatalog()->getOutlineRootPtr();
    QVERIFY(!outline || outline->getChildCount() == 0);
}

void DocumentCreatorTest::test_failed_files()
{
    const QString jpegFile = writeJpeg("good.jpg", createQuadrantImage(40, 40));
    const QString brokenFile = m_directory.filePath("broken.png");
    QFile broken(brokenFile);
    QVERIFY(broken.open(QFile::WriteOnly));
    broken.write("this is not an image");
    broken.close();

    PDFDocumentCreator creator{ PDFDocumentCreatorSettings() };
    PDFDocumentCreator::Result result = creator.createDocument({ jpegFile, brokenFile });
    QVERIFY(!result.isSuccess());
    QVERIFY(result.errorMessage.contains("broken.png"));

    result = creator.createDocument({ jpegFile, brokenFile }, PDFDocumentCreator::ProgressCallback(), nullptr, true);
    QVERIFY(result.isSuccess());
    QCOMPARE(result.document->getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(result.warnings.size(), 1);

    result = creator.createDocument({});
    QVERIFY(!result.isSuccess());

    result = creator.createDocument({ m_directory.filePath("drawing.dwg") });
    QVERIFY(!result.isSuccess());

    // Cancellation
    PDFBatchCancelToken token;
    token.cancel();
    result = creator.createDocument({ jpegFile }, PDFDocumentCreator::ProgressCallback(), &token);
    QVERIFY(!result.isSuccess());
    QVERIFY(result.cancelled);
}

void DocumentCreatorTest::test_office_without_converter()
{
    const QString rtfFile = m_directory.filePath("letter.rtf");
    QFile file(rtfFile);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("{\\rtf1\\ansi Hello\\par}");
    file.close();

    const QByteArray oldValue = qgetenv("PDF4QT_LIBREOFFICE");
    qputenv("PDF4QT_LIBREOFFICE", m_directory.filePath("no-such-program").toLocal8Bit());

    PDFDocumentCreatorSettings settings;
    settings.officeConverter = PDFDocumentCreatorSettings::OfficeConverter::LibreOffice;
    PDFDocumentCreator creator(settings);
    PDFDocumentCreator::Result result = creator.createDocument({ rtfFile });
    QVERIFY(!result.isSuccess());
    QVERIFY2(result.errorMessage.contains("LibreOffice"), qPrintable(result.errorMessage));

#ifndef Q_OS_WIN
    settings.officeConverter = PDFDocumentCreatorSettings::OfficeConverter::MicrosoftOffice;
    result = PDFDocumentCreator(settings).createDocument({ rtfFile });
    QVERIFY(!result.isSuccess());
    QVERIFY2(result.errorMessage.contains("Microsoft Office"), qPrintable(result.errorMessage));

    settings.officeConverter = PDFDocumentCreatorSettings::OfficeConverter::Automatic;
    result = PDFDocumentCreator(settings).createDocument({ rtfFile });
    QVERIFY(!result.isSuccess());
    QVERIFY2(result.errorMessage.contains("LibreOffice"), qPrintable(result.errorMessage));
#endif

    if (oldValue.isNull())
    {
        qunsetenv("PDF4QT_LIBREOFFICE");
    }
    else
    {
        qputenv("PDF4QT_LIBREOFFICE", oldValue);
    }
}

void DocumentCreatorTest::test_office_by_libreoffice()
{
    if (PDFDocumentCreator::findLibreOffice().isEmpty())
    {
        QSKIP("LibreOffice is not installed");
    }

    const QString rtfFile = m_directory.filePath("spec sheet (rev 2).rtf");
    QFile file(rtfFile);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("{\\rtf1\\ansi{\\fonttbl\\f0\\fswiss Helvetica;}\\f0\\fs48 Fixture Type A1\\par LED 4000K\\par}");
    file.close();

    const QString csvFile = m_directory.filePath("takeoff.csv");
    QFile csv(csvFile);
    QVERIFY(csv.open(QFile::WriteOnly));
    csv.write("Type,Count\nA1,12\nB2,4\n");
    csv.close();

    PDFDocumentCreatorSettings settings;
    settings.officeConverter = PDFDocumentCreatorSettings::OfficeConverter::LibreOffice;
    PDFDocumentCreator creator(settings);
    PDFDocumentCreator::Result result = creator.createDocument({ rtfFile, csvFile });
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QVERIFY(result.document->getCatalog()->getPageCount() >= 2);

    QSharedPointer<PDFOutlineItem> outline = result.document->getCatalog()->getOutlineRootPtr();
    QVERIFY(outline && outline->getChildCount() >= 2);
    QCOMPARE(outline->getChild(0)->getTitle(), QString("spec sheet (rev 2)"));
    QCOMPARE(outline->getChild(outline->getChildCount() - 1)->getTitle(), QString("takeoff"));
}

void DocumentCreatorTest::test_batch_converts_images()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir(directory.path()).mkpath("input");
    QDir(directory.path()).mkpath("output");

    const QString photo = directory.filePath("input/photo.jpg");
    QVERIFY(createQuadrantImage(300, 200).save(photo, "jpeg"));
    const QString scan = directory.filePath("input/scan.png");
    QVERIFY(createQuadrantImage(100, 100).save(scan, "png"));
    QFile lockFile(directory.filePath("input/~$spec.docx"));
    QVERIFY(lockFile.open(QFile::WriteOnly));
    lockFile.close();

    QCOMPARE(PDFBatchProcessor::findPdfFiles(directory.filePath("input"), false), QStringList());
    QCOMPARE(PDFBatchProcessor::findPdfFiles(directory.filePath("input"), false, true), QStringList({ QDir::cleanPath(photo), QDir::cleanPath(scan) }));

    // Exports only: the converted PDF is written anyway
    PDFBatchSettings settings;
    settings.actions.push_back(PDFBatchAction::create(PDFBatchAction::Type::ExportText));
    settings.outputDirectory = directory.filePath("output");
    settings.suffix = "_converted";
    settings.creation.pageSize = PDFDocumentCreatorSettings::PageSize::A4;
    QVERIFY(settings.validate().isEmpty());

    PDFBatchProcessor processor(settings);
    QCOMPARE(processor.getOutputFiles(photo), QStringList({ directory.filePath("output/photo_converted.pdf"), directory.filePath("output/photo_converted.txt") }));

    PDFBatchProcessor::FileResult result = processor.processFile(photo, PDFBatchProcessor::ProgressCallback(), nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QCOMPARE(result.pageCount, 1);
    QCOMPARE(result.outputFiles.front(), directory.filePath("output/photo_converted.pdf"));

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument document = reader.readFromFile(result.outputFiles.front());
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    const QRectF mediaBox = document.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY(qAbs(mediaBox.width() - 841.89) < 0.1); // A4 landscape
    QVERIFY(qAbs(mediaBox.height() - 595.28) < 0.1);

    // A file, which can't be converted, fails alone and leaves no output
    const QString broken = directory.filePath("input/broken.jpg");
    QFile brokenFile(broken);
    QVERIFY(brokenFile.open(QFile::WriteOnly));
    brokenFile.write("not a JPEG");
    brokenFile.close();
    result = processor.processFile(broken, PDFBatchProcessor::ProgressCallback(), nullptr);
    QVERIFY(!result.isSuccess());
    QVERIFY(!QFileInfo::exists(directory.filePath("output/broken_converted.pdf")));
    QVERIFY(!QFileInfo::exists(directory.filePath("output/broken_converted.txt")));
}

void DocumentCreatorTest::test_pdftool_create()
{
    const QString pdfTool = getPdfToolPath();
    if (pdfTool.isEmpty())
    {
        QSKIP("PdfTool is not built next to the test");
    }

    const QString photo = writeJpeg("tool photo.jpg", createQuadrantImage(200, 300));
    const QString scan = writeImage("tool scan.png", createQuadrantImage(300, 200), "png");
    const QString target = m_directory.filePath("tool result.pdf");

    auto run = [&](const QStringList& arguments, int* exitCode)
    {
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(pdfTool, arguments);
        process.waitForFinished(60000);
        *exitCode = process.exitCode();
        return QString::fromUtf8(process.readAll());
    };

    int exitCode = -1;
    QString output = run({ "create", "--create-page-size", "tabloid", "--create-margin", "0.5in", photo, scan, target }, &exitCode);
    QVERIFY2(exitCode == 0, qPrintable(output));

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    PDFDocument document = reader.readFromFile(target);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));
    QCOMPARE(document.getCatalog()->getPage(0)->getMediaBox(), QRectF(0, 0, 792, 1224));
    QCOMPARE(document.getCatalog()->getPage(1)->getMediaBox(), QRectF(0, 0, 1224, 792));

    // Existing target, invalid options
    output = run({ "create", photo, target }, &exitCode);
    QVERIFY(exitCode != 0);
    output = run({ "create", "--create-overwrite", "--create-page-size", "image", photo, target }, &exitCode);
    QVERIFY2(exitCode == 0, qPrintable(output));
    output = run({ "create", "--create-page-size", "huge", photo, m_directory.filePath("other.pdf") }, &exitCode);
    QVERIFY(exitCode != 0);
    QVERIFY(output.contains("huge"));
    output = run({ "create", photo }, &exitCode);
    QVERIFY(exitCode != 0);
}

void DocumentCreatorTest::test_dialog()
{
    QSettings().remove("CreateDocument");

    const QString photo = writeJpeg("dialog photo.jpg", createQuadrantImage(300, 200));
    const QString scan = writeImage("dialog scan.png", createQuadrantImage(200, 300), "png");

    pdfviewer::PDFCreateDocumentDialog dialog(nullptr);
    dialog.addFiles({ photo, scan, m_directory.filePath("ignored.dgn"), photo });
    QCOMPARE(dialog.getFiles(), QStringList({ QDir::cleanPath(photo), QDir::cleanPath(scan) }));

    // The new file is suggested next to the first file
    QCOMPARE(dialog.getOutputFile(), m_directory.filePath("dialog photo.pdf"));

    // Order of the files
    QListWidget* filesList = dialog.findChild<QListWidget*>("filesList");
    QVERIFY(filesList);
    filesList->item(1)->setSelected(true);
    dialog.findChild<QPushButton*>("moveUpButton")->click();
    QCOMPARE(dialog.getFiles(), QStringList({ QDir::cleanPath(scan), QDir::cleanPath(photo) }));
    QCOMPARE(dialog.getOutputFile(), m_directory.filePath("dialog scan.pdf"));
    dialog.findChild<QPushButton*>("sortButton")->click();
    QCOMPARE(dialog.getFiles(), QStringList({ QDir::cleanPath(photo), QDir::cleanPath(scan) }));

    // Page size from the widgets
    QComboBox* pageSizeComboBox = dialog.findChild<QComboBox*>("pageSizeComboBox");
    QVERIFY(pageSizeComboBox);
    pageSizeComboBox->setCurrentIndex(pageSizeComboBox->findData(int(PDFDocumentCreatorSettings::PageSize::A4)));
    QCOMPARE(dialog.getSettings().pageSize, PDFDocumentCreatorSettings::PageSize::A4);

    // Settings of the CAD drawings
    QComboBox* cadPaperComboBox = dialog.findChild<QComboBox*>("cadPaperComboBox");
    QComboBox* cadScaleComboBox = dialog.findChild<QComboBox*>("cadScaleComboBox");
    QComboBox* cadUnitComboBox = dialog.findChild<QComboBox*>("cadUnitComboBox");
    QCheckBox* cadLayoutsCheckBox = dialog.findChild<QCheckBox*>("cadLayoutsCheckBox");
    QVERIFY(cadPaperComboBox && cadScaleComboBox && cadUnitComboBox && cadLayoutsCheckBox);
    QVERIFY(dialog.findChild<QLabel*>("cadConverterLabel"));
    QVERIFY(dialog.getSettings().cad.scale.isEmpty());
    cadScaleComboBox->setCurrentText("1\" = 30'");
    QCOMPARE(dialog.getSettings().cad.scale, QString("1\" = 30'"));
    cadScaleComboBox->setCurrentText("nonsense");
    QVERIFY(dialog.getSettings().cad.scale.isEmpty());
    cadScaleComboBox->setCurrentText("1:200");
    cadPaperComboBox->setCurrentIndex(0);
    QVERIFY(!dialog.getSettings().cad.paperSize.isValid());
    cadPaperComboBox->setCurrentIndex(cadPaperComboBox->findText("ARCH E (36 x 48 in)"));
    QCOMPARE(dialog.getSettings().cad.paperSize, QSizeF(48.0 * 72.0, 36.0 * 72.0));
    cadUnitComboBox->setCurrentIndex(cadUnitComboBox->findData(int(PDFCadUnit::Meters)));
    cadLayoutsCheckBox->setChecked(false);
    QCOMPARE(dialog.getSettings().cad.unit, PDFCadUnit::Meters);
    QVERIFY(!dialog.getSettings().cad.layouts);

    // The output must not replace a file of the list
    dialog.setOutputFile(photo);
    QVERIFY(!dialog.startCreation());
    QVERIFY(!dialog.getErrorMessage().isEmpty());

    const QString outputFile = m_directory.filePath("dialog result");
    dialog.setOutputFile(outputFile);
    QVERIFY(dialog.startCreation());
    QVERIFY(dialog.isRunning());
    QTRY_VERIFY_WITH_TIMEOUT(!dialog.isRunning(), 30000);
    QVERIFY2(dialog.getErrorMessage().isEmpty(), qPrintable(dialog.getErrorMessage()));
    QCOMPARE(dialog.getCreatedFile(), outputFile + ".pdf");
    QCOMPARE(dialog.result(), int(QDialog::Accepted));

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument document = reader.readFromFile(dialog.getCreatedFile());
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));

    // The settings are remembered
    pdfviewer::PDFCreateDocumentDialog secondDialog(nullptr);
    QCOMPARE(secondDialog.getSettings().pageSize, PDFDocumentCreatorSettings::PageSize::A4);
    QCOMPARE(secondDialog.getSettings().cad, dialog.getSettings().cad);
    QCOMPARE(secondDialog.getSettings().cad.scale, QString("1:200"));

    // Settings of the batch
    PDFDocumentCreatorSettings batchSettings;
    batchSettings.pageSize = PDFDocumentCreatorSettings::PageSize::Legal;
    pdfviewer::PDFDocumentCreatorSettingsDialog settingsDialog(batchSettings, nullptr);
    QCOMPARE(settingsDialog.getSettings().pageSize, PDFDocumentCreatorSettings::PageSize::Legal);

    // Parts of a drawing missing in the document are not concealed: a drawing with an unknown object
    QVERIFY(dialog.getWarnings().isEmpty());
    const QString drawing = m_directory.filePath("site.dxf");
    {
        QFile file(drawing);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("0\nSECTION\n2\nENTITIES\n0\nLINE\n8\n0\n10\n0\n20\n0\n11\n20\n21\n10\n0\nMLINE\n8\n0\n0\nENDSEC\n0\nEOF\n");
    }
    pdfviewer::PDFCreateDocumentDialog drawingDialog(nullptr);
    drawingDialog.addFiles({ drawing });
    drawingDialog.setOutputFile(m_directory.filePath("site result"));
    QVERIFY(drawingDialog.startCreation());
    QTRY_VERIFY_WITH_TIMEOUT(!drawingDialog.isRunning(), 30000);
    QVERIFY2(drawingDialog.getErrorMessage().isEmpty(), qPrintable(drawingDialog.getErrorMessage()));
    QVERIFY2(drawingDialog.getWarnings().join(" ").contains("MLINE"), qPrintable(drawingDialog.getWarnings().join(" ")));

    QSettings().remove("CreateDocument");
}

void DocumentCreatorTest::test_cad_warnings()
{
    // An object, which can't be drawn, is reported by the dialog and by the batch
    const QByteArray data = "0\r\nSECTION\r\n2\r\nENTITIES\r\n"
                            "0\r\nLINE\r\n8\r\n0\r\n10\r\n0\r\n20\r\n0\r\n11\r\n100\r\n21\r\n50\r\n"
                            "0\r\nMULTILEADER\r\n8\r\n0\r\n"
                            "0\r\nENDSEC\r\n0\r\nEOF\r\n";
    const QString drawing = m_directory.filePath("site plan.dxf");
    QFile file(drawing);
    QVERIFY(file.open(QFile::WriteOnly));
    QCOMPARE(file.write(data), qint64(data.size()));
    file.close();
    const QString photo = writeImage("site photo.png", createQuadrantImage(20, 30), "png");

    pdfviewer::PDFCreateDocumentDialog dialog(nullptr);
    dialog.addFiles({ drawing, photo });
    dialog.setOutputFile(m_directory.filePath("site.pdf"));
    QVERIFY(dialog.startCreation());
    QTRY_VERIFY_WITH_TIMEOUT(!dialog.isRunning(), 30000);
    QVERIFY2(dialog.getErrorMessage().isEmpty(), qPrintable(dialog.getErrorMessage()));
    QCOMPARE(dialog.getWarnings().size(), 1);
    QVERIFY(dialog.getWarnings().front().startsWith("site plan.dxf"));
    QVERIFY(dialog.getWarnings().front().contains("MULTILEADER"));

    PDFBatchSettings settings;
    settings.outputDirectory = m_directory.filePath("cad batch");
    settings.actions.push_back(PDFBatchAction::create(PDFBatchAction::Type::ExportText));
    PDFBatchProcessor processor(settings);
    const PDFBatchProcessor::FileResult result = processor.processFile(drawing, PDFBatchProcessor::ProgressCallback(), nullptr);
    QVERIFY2(result.isSuccess(), qPrintable(result.message));
    QVERIFY(result.details.join(' ').contains("MULTILEADER"));

    QSettings().remove("CreateDocument");
}

void DocumentCreatorTest::test_batch_settings_cad_scale()
{
    pdfviewer::PDFDocumentCreatorSettingsDialog dialog(PDFDocumentCreatorSettings(), nullptr);
    dialog.show();
    QComboBox* scaleComboBox = dialog.findChild<QComboBox*>("cadScaleComboBox");
    QLabel* errorLabel = dialog.findChild<QLabel*>("errorLabel");
    QPushButton* okButton = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    QVERIFY(scaleComboBox && errorLabel && okButton);
    QVERIFY(!errorLabel->isVisible());

    // The batch would plot the drawings at the automatic scale
    scaleComboBox->setCurrentText("one to twenty");
    okButton->click();
    QVERIFY(dialog.isVisible());
    QVERIFY(errorLabel->isVisible());
    QVERIFY(errorLabel->text().contains("one to twenty"));

    scaleComboBox->setCurrentText("1\" = 20'");
    okButton->click();
    QVERIFY(!dialog.isVisible());
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.getSettings().cad.scale, QString("1\" = 20'"));

    // Automatic scale
    pdfviewer::PDFDocumentCreatorSettingsDialog automaticDialog(PDFDocumentCreatorSettings(), nullptr);
    automaticDialog.accept();
    QCOMPARE(automaticDialog.result(), int(QDialog::Accepted));
    QVERIFY(automaticDialog.getSettings().cad.scale.isEmpty());
}

QTEST_MAIN(DocumentCreatorTest)

#include "tst_documentcreatortest.moc"
