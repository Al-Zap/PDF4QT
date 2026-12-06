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

#include "pdfvectorsnapshot.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfrenderer.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfoptionalcontent.h"
#include "pdftextlayout.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfprogress.h"

#include <QtTest>
#include <QBuffer>
#include <QPainter>
#include <QClipboard>
#include <QMimeData>
#include <QApplication>
#include <QElapsedTimer>
#include <QFile>

#include <array>

using namespace pdf;

/// Tests of the vector snapshot (PDFVectorSnapshot): a region of a page copied as
/// vectors and pasted onto another page as a stamp
class VectorSnapshotTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void sizeAndMarker();
    void pixelsMatchRegion();
    void pixelsMatchRegionOfRotatedPage();
    void imagesOutsideAreLeftOut();
    void hiddenLayerStaysHidden();
    void markupsIncluded();
    void pasteOnRotatedPage();
    void pastedStampScales();
    void writtenAndRead();
    void invalidInput();
    void snapshotToolAndPaste();
    void realDocument();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference layer;
        PDFObjectReference insideImage;
        PDFObjectReference outsideImage;
    };

    /// Page 612 x 792: red square 100..200, blue square 400..500 x 500..600, green square
    /// 120..160 on a hidden layer, image (yellow) 300..350 and image (cyan) 450..500 x 700..750,
    /// black diagonal line 90..260
    static TestDocument createTestDocument(PageRotation rotation = PageRotation::None);

    /// Blank document with a page 612 x 792 (rotated by \p rotation)
    static PDFDocument createBlankDocument(PageRotation rotation = PageRotation::None);

    static PDFObjectReference addImage(PDFDocumentBuilder& builder, QColor color);
    static PDFObject createDictionary(std::vector<std::pair<const char*, PDFObject>> entries);

    /// Renders the page with its annotations at 2x (the states of the layers of the document)
    static QImage renderPage(const PDFDocument& document, PDFInteger pageIndex, bool allLayersOn = false);

    /// Renders the page and returns the part of the displayed \p region of the page
    static QImage renderRegion(const PDFDocument& document, PDFInteger pageIndex, const QRectF& region);

    static int countDifferentPixels(const QImage& left, const QImage& right, int tolerance);
    static int countColorPixels(const QImage& image, QColor color);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static QRectF annotationRectangle(const PDFDocument& document, PDFObjectReference annotation);
};

PDFObject VectorSnapshotTest::createDictionary(std::vector<std::pair<const char*, PDFObject>> entries)
{
    PDFDictionaryBuilder dictionary;
    for (auto& entry : entries)
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

PDFObjectReference VectorSnapshotTest::addImage(PDFDocumentBuilder& builder, QColor color)
{
    QByteArray data;
    for (int i = 0; i < 16; ++i)
    {
        data.append(char(color.red()));
        data.append(char(color.green()));
        data.append(char(color.blue()));
    }

    PDFDictionaryBuilder dictionary;
    dictionary.addEntry(PDFInplaceOrMemoryString("Type"), PDFObject::createName("XObject"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Subtype"), PDFObject::createName("Image"));
    dictionary.addEntry(PDFInplaceOrMemoryString("Width"), PDFObject::createInteger(4));
    dictionary.addEntry(PDFInplaceOrMemoryString("Height"), PDFObject::createInteger(4));
    dictionary.addEntry(PDFInplaceOrMemoryString("ColorSpace"), PDFObject::createName("DeviceRGB"));
    dictionary.addEntry(PDFInplaceOrMemoryString("BitsPerComponent"), PDFObject::createInteger(8));
    dictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
    return builder.addObject(PDFObject::createStream(PDFStream(std::move(dictionary), std::move(data))));
}

VectorSnapshotTest::TestDocument VectorSnapshotTest::createTestDocument(PageRotation rotation)
{
    TestDocument result;
    PDFDocumentBuilder builder;

    result.layer = builder.addObject(createDictionary({ { "Type", PDFObject::createName("OCG") }, { "Name", PDFObject::createString("Hidden layer") } }));
    result.insideImage = addImage(builder, Qt::yellow);
    result.outsideImage = addImage(builder, Qt::cyan);

    QByteArray content = "1 0 0 rg 100 100 100 100 re f\n"
                         "0 0 1 rg 400 500 100 100 re f\n"
                         "/OC /L1 BDC 0 1 0 rg 120 120 40 40 re f EMC\n"
                         "q 50 0 0 50 300 300 cm /Im1 Do Q\n"
                         "q 50 0 0 50 450 700 cm /Im2 Do Q\n"
                         "0 0 0 RG 2 w 90 90 m 260 260 l S\n";
    PDFDictionaryBuilder streamDictionary;
    streamDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    const PDFObjectReference contentReference = builder.addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(content))));

    result.page = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.mergeTo(result.page, createDictionary({ { "Resources", createDictionary({ { "XObject", createDictionary({ { "Im1", PDFObject::createReference(result.insideImage) },
                                                                                                                        { "Im2", PDFObject::createReference(result.outsideImage) } }) },
                                                                                       { "Properties", createDictionary({ { "L1", PDFObject::createReference(result.layer) } }) } }) },
                                                    { "Contents", PDFObject::createReference(contentReference) } }));
    if (rotation != PageRotation::None)
    {
        builder.setPageRotation(result.page, rotation);
    }

    PDFArrayBuilder groups;
    groups.appendItem(PDFObject::createReference(result.layer));
    PDFArrayBuilder off;
    off.appendItem(PDFObject::createReference(result.layer));
    PDFArrayBuilder order;
    order.appendItem(PDFObject::createReference(result.layer));
    const PDFObjectReference properties = builder.addObject(createDictionary({ { "OCGs", PDFObject::createArray(std::move(groups)) },
                                                                              { "D", createDictionary({ { "OFF", PDFObject::createArray(std::move(off)) },
                                                                                                        { "Order", PDFObject::createArray(std::move(order)) } }) } }));
    builder.setCatalogOptionalContentProperties(properties);

    result.document = builder.build();
    return result;
}

PDFDocument VectorSnapshotTest::createBlankDocument(PageRotation rotation)
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    if (rotation != PageRotation::None)
    {
        builder.setPageRotation(page, rotation);
    }
    return builder.build();
}

QImage VectorSnapshotTest::renderPage(const PDFDocument& document, PDFInteger pageIndex, bool allLayersOn)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    if (allLayersOn)
    {
        for (const PDFObjectReference& group : document.getCatalog()->getOptionalContentProperties()->getAllOptionalContentGroups())
        {
            optionalContentActivity.setState(group, OCState::ON);
        }
    }
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    iccProfileCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(&document);
    PDFCMSPointer cms = cmsManager.getCurrentCMS();
    PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());

    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QSize size = page->getRotatedMediaBox().size().toSize() * 2;
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.setDotsPerMeterX(3780);
    image.setDotsPerMeterY(3780);
    image.fill(Qt::white);

    QPainter painter(&image);
    renderer.render(&painter, QRectF(QPointF(0, 0), size), pageIndex);

    PDFAnnotationManager annotationManager(&fontCache, &iccProfileCache, &cmsManager, &optionalContentActivity, PDFMeshQualitySettings(),
                                           PDFRenderer::getDefaultFeatures(), PDFAnnotationManager::Target::View, nullptr);
    annotationManager.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity));
    PDFTextLayoutGetter layoutGetter(nullptr, pageIndex);
    QList<PDFRenderError> errors;
    const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), size));
    annotationManager.drawPage(&painter, pageIndex, nullptr, layoutGetter, matrix, PDFColorConvertor(), errors);
    painter.end();
    return image;
}

QImage VectorSnapshotTest::renderRegion(const PDFDocument& document, PDFInteger pageIndex, const QRectF& region)
{
    const QImage image = renderPage(document, pageIndex);
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), image.size()));
    return image.copy(matrix.mapRect(region).toAlignedRect());
}

int VectorSnapshotTest::countDifferentPixels(const QImage& left, const QImage& right, int tolerance)
{
    if (left.size() != right.size())
    {
        return std::numeric_limits<int>::max();
    }

    const QImage a = left.convertToFormat(QImage::Format_ARGB32);
    const QImage b = right.convertToFormat(QImage::Format_ARGB32);
    int count = 0;
    for (int y = 0; y < a.height(); ++y)
    {
        const QRgb* lineA = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const QRgb* lineB = reinterpret_cast<const QRgb*>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x)
        {
            if (qAbs(qRed(lineA[x]) - qRed(lineB[x])) > tolerance ||
                qAbs(qGreen(lineA[x]) - qGreen(lineB[x])) > tolerance ||
                qAbs(qBlue(lineA[x]) - qBlue(lineB[x])) > tolerance)
            {
                ++count;
            }
        }
    }
    return count;
}

int VectorSnapshotTest::countColorPixels(const QImage& image, QColor color)
{
    const QImage a = image.convertToFormat(QImage::Format_ARGB32);
    int count = 0;
    for (int y = 0; y < a.height(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        for (int x = 0; x < a.width(); ++x)
        {
            if (qAbs(qRed(line[x]) - color.red()) < 30 && qAbs(qGreen(line[x]) - color.green()) < 30 && qAbs(qBlue(line[x]) - color.blue()) < 30)
            {
                ++count;
            }
        }
    }
    return count;
}

PDFDocument VectorSnapshotTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    const PDFOperationResult result = writer.write(&buffer, &document);
    if (!result)
    {
        return PDFDocument();
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    return reader.readFromBuffer(buffer.data());
}

QRectF VectorSnapshotTest::annotationRectangle(const PDFDocument& document, PDFObjectReference annotation)
{
    PDFDocumentDataLoaderDecorator loader(&document);
    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotation));
    return dictionary ? loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized() : QRectF();
}

void VectorSnapshotTest::sizeAndMarker()
{
    const TestDocument test = createTestDocument();
    QString errorMessage;
    const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(80, 80, 300, 200), nullptr, true, &errorMessage);
    QVERIFY2(PDFVectorSnapshot::isValid(snapshot), qPrintable(errorMessage));
    QVERIFY(PDFVectorSnapshot::isSnapshot(snapshot));
    QCOMPARE(PDFVectorSnapshot::getSize(snapshot), QSizeF(300, 200));

    // Region outside of the page is clipped by the crop box
    const PDFDocument clipped = PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(500, 700, 300, 300), nullptr, true);
    QCOMPARE(PDFVectorSnapshot::getSize(clipped), QSizeF(112, 92));

    // A PDF document of other applications is a valid snapshot too, but not created by the snapshot
    const PDFDocument blank = createBlankDocument();
    QVERIFY(PDFVectorSnapshot::isValid(blank));
    QVERIFY(!PDFVectorSnapshot::isSnapshot(blank));

    // Serialized and read again
    const PDFDocument reread = PDFVectorSnapshot::deserialize(PDFVectorSnapshot::serialize(snapshot));
    QVERIFY(PDFVectorSnapshot::isSnapshot(reread));
    QCOMPARE(PDFVectorSnapshot::getSize(reread), QSizeF(300, 200));
}

void VectorSnapshotTest::pixelsMatchRegion()
{
    const TestDocument test = createTestDocument();
    const QRectF region(80, 80, 300, 300);
    const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, region, nullptr, true);
    QVERIFY(PDFVectorSnapshot::isValid(snapshot));

    const QImage expected = renderRegion(test.document, 0, region);
    const QImage actual = renderPage(snapshot, 0);
    QCOMPARE(actual.size(), expected.size());
    QVERIFY(countColorPixels(actual, Qt::red) > 30000);
    QVERIFY(countColorPixels(actual, Qt::yellow) > 8000);
    QCOMPARE(countColorPixels(actual, Qt::blue), 0);
    QVERIFY(countDifferentPixels(actual, expected, 40) < actual.width() * actual.height() / 200);
}

void VectorSnapshotTest::pixelsMatchRegionOfRotatedPage()
{
    for (PageRotation rotation : { PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        const TestDocument test = createTestDocument(rotation);
        const QRectF region(80, 80, 300, 200);
        const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, region, nullptr, true);
        QVERIFY(PDFVectorSnapshot::isValid(snapshot));

        // The snapshot is upright, as the region is seen on the screen
        const QSizeF expectedSize = rotation == PageRotation::Rotate180 ? QSizeF(300, 200) : QSizeF(200, 300);
        QCOMPARE(PDFVectorSnapshot::getSize(snapshot), expectedSize);

        const QImage expected = renderRegion(test.document, 0, region);
        const QImage actual = renderPage(snapshot, 0);
        QCOMPARE(actual.size(), expected.size());
        QVERIFY(countColorPixels(actual, Qt::red) > 30000);
        QVERIFY2(countDifferentPixels(actual, expected, 40) < actual.width() * actual.height() / 200, qPrintable(QString("Rotation %1").arg(PDFVectorSnapshot::getRotationDegrees(rotation))));
    }
}

void VectorSnapshotTest::imagesOutsideAreLeftOut()
{
    const TestDocument test = createTestDocument();
    const PDFDocument snapshot = PDFVectorSnapshot::deserialize(PDFVectorSnapshot::serialize(PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(80, 80, 300, 300), nullptr, true)));
    QVERIFY(PDFVectorSnapshot::isValid(snapshot));

    // Only the image drawn in the region is in the snapshot
    int imageCount = 0;
    int yellowImageCount = 0;
    PDFDocumentDataLoaderDecorator loader(&snapshot);
    for (const PDFObjectStorage::Entry& entry : snapshot.getStorage().getObjects())
    {
        if (entry.object.isStream() && loader.readNameFromDictionary(entry.object.getStream()->getDictionary(), "Subtype") == "Image")
        {
            ++imageCount;
            const QByteArray data = snapshot.getDecodedStream(entry.object.getStream());
            yellowImageCount += (data.size() == 48 && quint8(data[0]) == 255 && quint8(data[1]) == 255 && quint8(data[2]) == 0) ? 1 : 0;
        }
    }
    QCOMPARE(imageCount, 1);
    QCOMPARE(yellowImageCount, 1);

    // Region of the other image
    const PDFDocument other = PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(440, 690, 100, 100), nullptr, true);
    QVERIFY(countColorPixels(renderPage(other, 0), Qt::cyan) > 8000);
    QCOMPARE(countColorPixels(renderPage(other, 0), Qt::yellow), 0);
}

void VectorSnapshotTest::hiddenLayerStaysHidden()
{
    const TestDocument test = createTestDocument();
    const QRectF region(80, 80, 300, 300);

    // Default states: the layer is hidden
    const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, region, nullptr, true);
    QCOMPARE(countColorPixels(renderPage(snapshot, 0), Qt::green), 0);
    QVERIFY(countColorPixels(renderPage(snapshot, 0, true), Qt::green) > 5000);

    // States of the screen: the layer is shown
    PDFOptionalContentActivity activity(&test.document, OCUsage::View, nullptr);
    activity.setState(test.layer, OCState::ON);
    const PDFDocument visibleSnapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, region, &activity, true);
    QVERIFY(countColorPixels(renderPage(visibleSnapshot, 0), Qt::green) > 5000);

    // Pasted snapshot keeps the hidden layer hidden, the layer is not listed in the order
    PDFDocument target = createBlankDocument();
    PDFDocumentBuilder builder(&target);
    const PDFObjectReference page = target.getCatalog()->getPage(0)->getPageReference();
    const PDFObjectReference stamp = PDFVectorSnapshot::insertSnapshot(&builder, page, snapshot, QPointF(306, 396), 0, 1.0, "Alice");
    QVERIFY(stamp.isValid());
    target = writeAndRead(builder.build());

    const QImage pasted = renderPage(target, 0);
    QVERIFY(countColorPixels(pasted, Qt::red) > 30000);
    QCOMPARE(countColorPixels(pasted, Qt::green), 0);

    const PDFOptionalContentProperties* properties = target.getCatalog()->getOptionalContentProperties();
    QVERIFY(properties->isValid());
    QCOMPARE(properties->getAllOptionalContentGroups().size(), size_t(1));
    QCOMPARE(properties->getDefaultConfiguration().getOffArray().size(), size_t(1));
    const PDFObject& order = target.getStorage().getObject(properties->getDefaultConfiguration().getOrder());
    QVERIFY(order.isArray());
    QCOMPARE(order.getArray()->getCount(), size_t(0));

    // Visible snapshot adds no layers
    PDFDocument visibleTarget = createBlankDocument();
    PDFDocumentBuilder visibleBuilder(&visibleTarget);
    QVERIFY(PDFVectorSnapshot::insertSnapshot(&visibleBuilder, visibleTarget.getCatalog()->getPage(0)->getPageReference(), visibleSnapshot, QPointF(306, 396), 0, 1.0, "Alice").isValid());
    visibleTarget = visibleBuilder.build();
    QVERIFY(countColorPixels(renderPage(visibleTarget, 0), Qt::green) > 5000);
}

void VectorSnapshotTest::markupsIncluded()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference square = builder.createAnnotationSquare(test.page, QRectF(250, 150, 60, 60), 1.0, Qt::magenta, Qt::magenta, "Bob", "Note", "Detail");
    builder.updateAnnotationAppearanceStreams(square);
    const PDFDocument document = builder.build();

    const QRectF region(80, 80, 300, 300);
    const PDFDocument withMarkups = PDFVectorSnapshot::createSnapshot(&document, 0, region, nullptr, true);
    const PDFDocument withoutMarkups = PDFVectorSnapshot::createSnapshot(&document, 0, region, nullptr, false);
    QVERIFY(countColorPixels(renderPage(withMarkups, 0), Qt::magenta) > 10000);
    QCOMPARE(countColorPixels(renderPage(withoutMarkups, 0), Qt::magenta), 0);

    // The original document is not changed
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
}

void VectorSnapshotTest::pasteOnRotatedPage()
{
    const TestDocument test = createTestDocument();
    const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(80, 80, 300, 200), nullptr, true);
    const QImage snapshotImage = renderPage(snapshot, 0);

    for (PageRotation rotation : { PageRotation::None, PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        PDFDocument target = createBlankDocument(rotation);
        PDFDocumentBuilder builder(&target);
        const PDFPage* page = target.getCatalog()->getPage(0);
        const int degrees = PDFVectorSnapshot::getRotationDegrees(rotation);
        const PDFObjectReference stamp = PDFVectorSnapshot::insertSnapshot(&builder, page->getPageReference(), snapshot, QPointF(300, 400), degrees, 1.0, "Alice");
        QVERIFY(stamp.isValid());
        target = builder.build();

        // Rectangle of the stamp in the page coordinates
        const QRectF rectangle = annotationRectangle(target, stamp);
        const QSizeF expectedSize = (degrees % 180 == 0) ? QSizeF(300, 200) : QSizeF(200, 300);
        QVERIFY(qAbs(rectangle.width() - expectedSize.width()) < 0.01);
        QVERIFY(qAbs(rectangle.height() - expectedSize.height()) < 0.01);
        QVERIFY(qAbs(rectangle.center().x() - 300) < 0.01 && qAbs(rectangle.center().y() - 400) < 0.01);

        // The stamp is upright on the screen and looks like the snapshot
        const QImage pasted = renderRegion(target, 0, rectangle);
        QCOMPARE(pasted.size(), snapshotImage.size());
        QVERIFY2(countDifferentPixels(pasted, snapshotImage, 40) < pasted.width() * pasted.height() / 200, qPrintable(QString("Rotation %1").arg(degrees)));
    }
}

void VectorSnapshotTest::pastedStampScales()
{
    const TestDocument test = createTestDocument();
    const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(80, 80, 300, 200), nullptr, true);

    PDFDocument target = createBlankDocument();
    PDFDocumentBuilder builder(&target);
    const PDFObjectReference page = target.getCatalog()->getPage(0)->getPageReference();
    const PDFObjectReference stamp = PDFVectorSnapshot::insertSnapshot(&builder, page, snapshot, QPointF(300, 400), 0, 0.5, "Alice");
    target = builder.build();
    QCOMPARE(annotationRectangle(target, stamp).size(), QSizeF(150, 100));

    // Enlarged by the annotation manipulator (resize handles), the stamp stays sharp: the red
    // square is drawn by vectors, so its edge is a sharp edge also at 4x of the original size
    PDFDocumentBuilder resizeBuilder(&target);
    const QRectF rectangle = annotationRectangle(target, stamp);
    QTransform transform = QTransform::fromTranslate(-rectangle.left(), -rectangle.top()) * QTransform::fromScale(4.0, 4.0) * QTransform::fromTranslate(10, 10);
    PDFAnnotationManipulator::transformAnnotation(&resizeBuilder, stamp, transform);
    target = resizeBuilder.build();
    const QRectF enlarged = annotationRectangle(target, stamp);
    QVERIFY(qAbs(enlarged.width() - 600) < 0.5);
    QVERIFY(qAbs(enlarged.height() - 400) < 0.5);

    const QImage image = renderRegion(target, 0, enlarged);
    // Red square of the snapshot (100 x 100 pt) is 200 x 200 pt at the scale 0.5 enlarged
    // by 4, 400 x 400 pixels at the 2x of the render, without blurred edges (it is not an image)
    const int redPixels = countColorPixels(image, Qt::red);
    QVERIFY2(redPixels > 150000 && redPixels <= 160000, qPrintable(QString::number(redPixels)));

    // Fit scale: larger snapshots are shrunk to the page, smaller are not enlarged
    QCOMPARE(PDFVectorSnapshot::getFitScale(QSizeF(100, 100), QSizeF(612, 792)), 1.0);
    QVERIFY(qAbs(PDFVectorSnapshot::getFitScale(QSizeF(1224, 792), QSizeF(612, 792)) - 0.475) < 1e-6);
}

void VectorSnapshotTest::writtenAndRead()
{
    const TestDocument test = createTestDocument();
    const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(80, 80, 300, 300), nullptr, true);

    PDFDocument target = createBlankDocument();
    PDFDocumentBuilder builder(&target);
    const PDFObjectReference page = target.getCatalog()->getPage(0)->getPageReference();
    const PDFObjectReference stamp = PDFVectorSnapshot::insertSnapshot(&builder, page, snapshot, QPointF(306, 396), 0, 1.0, "Alice");
    QVERIFY(stamp.isValid());

    // The appearance of the snapshot is kept, when the appearance streams are updated
    const QImage before = renderPage(builder.build(), 0);
    builder.updateAnnotationAppearanceStreams(stamp);
    target = writeAndRead(builder.build());
    QVERIFY(target.getCatalog()->getPageCount() == 1);

    const PDFAnnotationPtr annotation = PDFAnnotation::parse(&target.getStorage(), stamp);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    PDFDocumentDataLoaderDecorator loader(&target);
    const PDFDictionary* dictionary = target.getDictionaryFromObject(target.getObjectByReference(stamp));
    QCOMPARE(loader.readNameFromDictionary(dictionary, "Name"), QByteArray(PDFVectorSnapshot::ANNOTATION_NAME));
    QCOMPARE(loader.readTextStringFromDictionary(dictionary, "T", QString()), QString("Alice"));

    const QImage after = renderPage(target, 0);
    QVERIFY(countColorPixels(after, Qt::red) > 30000);
    QVERIFY(countDifferentPixels(before, after, 10) < 100);
}

void VectorSnapshotTest::invalidInput()
{
    const TestDocument test = createTestDocument();
    QString errorMessage;
    QVERIFY(!PDFVectorSnapshot::isValid(PDFVectorSnapshot::createSnapshot(&test.document, 5, QRectF(80, 80, 300, 300), nullptr, true, &errorMessage)));
    QVERIFY(!errorMessage.isEmpty());

    errorMessage.clear();
    QVERIFY(!PDFVectorSnapshot::isValid(PDFVectorSnapshot::createSnapshot(&test.document, 0, QRectF(1000, 1000, 300, 300), nullptr, true, &errorMessage)));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(!PDFVectorSnapshot::isValid(PDFVectorSnapshot::createSnapshot(nullptr, 0, QRectF(80, 80, 300, 300), nullptr, true)));

    QVERIFY(!PDFVectorSnapshot::isValid(PDFVectorSnapshot::deserialize(QByteArray())));
    QVERIFY(!PDFVectorSnapshot::isValid(PDFVectorSnapshot::deserialize(QByteArray("garbage, not a PDF file"))));

    PDFDocument target = createBlankDocument();
    PDFDocumentBuilder builder(&target);
    const PDFObjectReference page = target.getCatalog()->getPage(0)->getPageReference();
    QVERIFY(!PDFVectorSnapshot::insertSnapshot(&builder, page, PDFDocument(), QPointF(0, 0), 0, 1.0, QString()).isValid());
    QVERIFY(!PDFVectorSnapshot::insertSnapshot(&builder, PDFObjectReference(), test.document, QPointF(0, 0), 0, 1.0, QString()).isValid());
    QVERIFY(!PDFVectorSnapshot::insertSnapshot(nullptr, page, test.document, QPointF(0, 0), 0, 1.0, QString()).isValid());
}

void VectorSnapshotTest::snapshotToolAndPaste()
{
    PDFDocumentPointer document(new PDFDocument(createTestDocument().document));
    PDFCMSManager cms(nullptr);
    PDFProgress progress(nullptr);
    PDFWidget widget(&cms, RendererEngine::QPainter, nullptr);
    PDFWidgetAnnotationManager annotations(widget.getDrawWidgetProxy(), nullptr);
    std::array<QAction, 11> actions;
    PDFToolManager tools(widget.getDrawWidgetProxy(),
                         { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
                           &actions[6], &actions[7], &actions[8], &actions[9], &actions[10] }, nullptr, &widget);
    widget.resize(800, 800);
    widget.getDrawWidget()->getWidget()->resize(800, 800);
    widget.setAnnotationManager(&annotations);
    widget.setToolManager(&tools);
    widget.getDrawWidgetProxy()->setProgress(&progress);

    auto apply = [&](PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
    };
    apply(PDFModifiedDocument(document.data(), nullptr));
    QObject::connect(&annotations, &PDFWidgetAnnotationManager::documentModified, &annotations, [&](PDFModifiedDocument modified)
    {
        document = modified;
        apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
    });

    // Snapshot tool: a rectangle dragged around the region
    QApplication::clipboard()->clear();
    actions[8].setCheckable(true);
    actions[8].trigger();
    PDFWidgetTool* tool = tools.getActiveTool();
    QVERIFY(tool);

    const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
    QVERIFY(!snapshot.items.empty());
    const QTransform pageToDevice = snapshot.items.front().pageToDeviceMatrix;
    const QPoint start = pageToDevice.map(QPointF(80, 380)).toPoint();
    const QPoint end = pageToDevice.map(QPointF(380, 80)).toPoint();
    QWidget* drawWidget = widget.getDrawWidget()->getWidget();

    auto sendMouse = [&](QEvent::Type type, QPoint position, Qt::MouseButton button, Qt::MouseButtons buttons)
    {
        QMouseEvent event(type, position, drawWidget->mapToGlobal(position), button, buttons, Qt::NoModifier);
        switch (type)
        {
            case QEvent::MouseButtonPress:
                tool->mousePressEvent(drawWidget, &event);
                break;
            case QEvent::MouseButtonRelease:
                tool->mouseReleaseEvent(drawWidget, &event);
                break;
            default:
                tool->mouseMoveEvent(drawWidget, &event);
                break;
        }
    };
    sendMouse(QEvent::MouseMove, start, Qt::NoButton, Qt::NoButton);
    sendMouse(QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    sendMouse(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton);
    sendMouse(QEvent::MouseButtonRelease, end, Qt::LeftButton, Qt::NoButton);

    const QMimeData* mimeData = QApplication::clipboard()->mimeData();
    QVERIFY(mimeData);
    QVERIFY(mimeData->hasImage());
    QVERIFY(mimeData->hasFormat(PDFVectorSnapshot::getMimeType()));
    const PDFDocument copied = PDFVectorSnapshot::deserialize(mimeData->data(PDFVectorSnapshot::getMimeType()));
    QVERIFY(PDFVectorSnapshot::isSnapshot(copied));
    const QSizeF copiedSize = PDFVectorSnapshot::getSize(copied);
    QVERIFY2(qAbs(copiedSize.width() - 300) < 5 && qAbs(copiedSize.height() - 300) < 5, qPrintable(QString("%1 x %2").arg(copiedSize.width()).arg(copiedSize.height())));

    // Paste (Ctrl+V) at the mouse cursor
    tools.setActiveTool(nullptr);
    QVERIFY(annotations.canPasteAnnotations());
    const QPoint pastePosition = pageToDevice.map(QPointF(306, 600)).toPoint();
    annotations.pasteAnnotations(pastePosition);

    const std::vector<PDFObjectReference>& pageAnnotations = document->getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(pageAnnotations.size(), size_t(1));
    const QRectF rectangle = annotationRectangle(*document, pageAnnotations.front());
    QVERIFY(qAbs(rectangle.width() - copiedSize.width()) < 0.01);
    QVERIFY(qAbs(rectangle.center().x() - 306) < 2 && qAbs(rectangle.top() + rectangle.height() * 0.5 - 600) < 2);
    QVERIFY(annotations.isAnnotationSelected(pageAnnotations.front()));

    // The pasted stamp shows the snapshot
    QVERIFY(countColorPixels(renderRegion(*document, 0, rectangle), Qt::red) > 30000);

    tools.setDocument(PDFModifiedDocument());
    annotations.setDocument(PDFModifiedDocument());
    widget.setDocument(PDFModifiedDocument(), {});
    widget.setAnnotationManager(nullptr);
    widget.setToolManager(nullptr);
}

void VectorSnapshotTest::realDocument()
{
    // Snapshot of the lower right quarter (title block, details) of each sheet of a real
    // plan set pasted onto a blank page, with the sizes and the timings. Runs only when
    // PDF4QT_VECTOR_SNAPSHOT_TEST_FILE is set, PDF4QT_VECTOR_SNAPSHOT_TEST_OUTPUT=<file>
    // writes the snapshots pasted onto letter pages.
    const QString fileName = qEnvironmentVariable("PDF4QT_VECTOR_SNAPSHOT_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_VECTOR_SNAPSHOT_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    PDFDocumentBuilder output;
    const PDFInteger pageCount = PDFInteger(document.getCatalog()->getPageCount());
    for (PDFInteger pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = document.getCatalog()->getPage(pageIndex);
        const QRectF cropBox = page->getCropBox().normalized();
        const QRectF region(cropBox.center().x(), cropBox.top(), cropBox.width() * 0.5, cropBox.height() * 0.5);

        QElapsedTimer timer;
        timer.start();
        const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(&document, pageIndex, region, nullptr, true);
        const qint64 createTime = timer.restart();
        const QByteArray data = PDFVectorSnapshot::serialize(snapshot);
        const qint64 serializeTime = timer.restart();
        QVERIFY(PDFVectorSnapshot::isSnapshot(PDFVectorSnapshot::deserialize(data)));

        const PDFObjectReference targetPage = output.appendPage(QRectF(0, 0, 612, 792));
        const QSizeF size = PDFVectorSnapshot::getSize(snapshot);
        const PDFReal scale = PDFVectorSnapshot::getFitScale(size, QSizeF(612, 792));
        QVERIFY(PDFVectorSnapshot::insertSnapshot(&output, targetPage, snapshot, QPointF(306, 396), 0, scale, "Test").isValid());
        const qint64 insertTime = timer.elapsed();

        qInfo().noquote() << QString("Page %1: %2 x %3 in, %4 kB, create %5 ms, write %6 ms, paste %7 ms").arg(pageIndex + 1)
                                .arg(size.width() / 72.0, 0, 'f', 1).arg(size.height() / 72.0, 0, 'f', 1).arg(data.size() / 1024)
                                .arg(createTime).arg(serializeTime).arg(insertTime);
    }

    const QString outputFileName = qEnvironmentVariable("PDF4QT_VECTOR_SNAPSHOT_TEST_OUTPUT");
    if (!outputFileName.isEmpty())
    {
        const PDFDocument outputDocument = output.build();
        QFile file(outputFileName);
        QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(&file, &outputDocument));
    }
}

QTEST_MAIN(VectorSnapshotTest)
#include "tst_vectorsnapshottest.moc"
