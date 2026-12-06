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

#include "pdfmarkuplayers.h"
#include "pdfmarkupcaption.h"
#include "pdfmarkupslist.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdffont.h"
#include "pdfconstants.h"
#include "pdfoptionalcontent.h"
#include "pdfrenderer.h"
#include "pdftextlayoutgenerator.h"
#include "pdfitemmodels.h"
#include "pdfmarkuplayersdialog.h"
#include "pdfmarkupcaptiondialog.h"
#include "pdfmarkuplayerscontroller.h"

#include <QtTest>
#include <QBuffer>
#include <QPainter>
#include <QComboBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>

using namespace pdf;

/// Tests of the markup layers (PDFMarkupLayers) and of the custom captions
/// (PDFMarkupCaption) with their dialogs and the filter of the modifications
class MarkupLayersTest : public QObject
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
    void initTestCase();
    void createLayers();
    void layersOfDocumentWithDrawingLayers();
    void annotationsOnLayer();
    void hiddenLayerIsNotDrawn();
    void activityGetsNewLayers();
    void renameVisiblePrinted();
    void removeLayer();
    void hiddenMarkups();
    void newMarkupsOnCurrentLayer();
    void layersTreeModelFollowsLayers();
    void writtenAndRead();
    void captionTemplate();
    void captionFieldsAndUpdate();
    void captionFollowsMeasurement();
    void layersDialog();
    void captionDialog();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference cloud;
        PDFObjectReference note;
        PDFObjectReference length;
        PDFObjectReference area;
        PDFObjectReference countA;
        PDFObjectReference countA2;
        PDFObjectReference link;
    };

    static TestDocument createTestDocument();
    static PDFDocument modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure(PDFReal factor);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static QImage renderAnnotations(const PDFDocument& document, PDFOptionalContentActivity* activity, PDFInteger pageIndex);
    static int countDarkPixels(const QImage& image, QRect rect);
    static QString getContents(const PDFDocument& document, PDFObjectReference annotation);

    QTemporaryDir m_temporaryDirectory;
};

void MarkupLayersTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("MarkupLayers");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);
}

void MarkupLayersTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject MarkupLayersTest::createMeasure(PDFReal factor)
{
    auto createFormat = [](PDFObjectFactory& factory, const char* unit, PDFReal conversion)
    {
        factory.beginArray();
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << QString::fromLatin1(unit);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << conversion;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
    };

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 1 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    createFormat(factory, "ft", factor);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("D");
    createFormat(factory, "ft", 1.0);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("A");
    createFormat(factory, "sq ft", 1.0);
    factory.endDictionaryItem();
    factory.endDictionary();
    return factory.takeObject();
}

PDFDocument MarkupLayersTest::writeAndRead(const PDFDocument& document)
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

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    return reader.readFromBuffer(buffer.data());
}

PDFDocument MarkupLayersTest::modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function)
{
    PDFDocumentBuilder builder(&document);
    function(&builder);
    return builder.build();
}

QString MarkupLayersTest::getContents(const PDFDocument& document, PDFObjectReference annotation)
{
    PDFAnnotationPtr parsed = PDFAnnotation::parse(&document.getStorage(), annotation);
    return parsed ? parsed->getContents() : QString();
}

MarkupLayersTest::TestDocument MarkupLayersTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));

    result.cloud = builder.createAnnotationSquare(result.page1, QRectF(200, 200, 100, 60), 4.0, Qt::red, Qt::red, "Bob", "Revision", "Move the pole 5 ft north");
    result.note = builder.createAnnotationText(result.page1, QRectF(100, 100, 20, 20), TextAnnotationIcon::Comment, "Alice", "Question", "Is this pole height correct?", true);

    // Length: polyline of 72 + 36 + 18 = 126 pt, one point is 1/72 ft (1.75 ft)
    result.length = builder.createAnnotationPolygon(result.page1, QPolygonF({ QPointF(300, 300), QPointF(372, 300), QPointF(372, 336), QPointF(390, 336) }), 1.0, QColor(), Qt::blue, "Alice", "Conduit", "1.75 ft");
    setEntry(builder, result.length, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.length, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.length, "Measure", createMeasure(1.0 / 72.0));

    // Area: square 72 x 72 pt = 1 sq ft
    result.area = builder.createAnnotationPolygon(result.page2, QPolygonF({ QPointF(100, 100), QPointF(172, 100), QPointF(172, 172), QPointF(100, 172) }), 1.0, QColor(), Qt::green, "Alice", "Parking", "A = 1 sq ft");
    setEntry(builder, result.area, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, result.area, "Measure", createMeasure(1.0 / 72.0));

    auto createCount = [&](PDFObjectReference page, QRectF rect, const QString& type)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
        PDFObjectFactory typeFactory;
        typeFactory << type;
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };
    result.countA = createCount(result.page1, QRectF(400, 400, 10, 10), "A");
    result.countA2 = createCount(result.page1, QRectF(420, 400, 10, 10), "A");

    result.link = builder.createAnnotationLink(result.page2, QRectF(10, 10, 50, 20), QString("https://example.com"), LinkHighlightMode::Invert);

    result.document = builder.build();
    return result;
}

QImage MarkupLayersTest::renderAnnotations(const PDFDocument& document, PDFOptionalContentActivity* activity, PDFInteger pageIndex)
{
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    fontCache.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), activity));
    PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(&document);

    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QSize size = page->getRotatedMediaBox().size().toSize();
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);

    QPainter painter(&image);
    PDFAnnotationManager annotationManager(&fontCache, &iccProfileCache, &cmsManager, activity, PDFMeshQualitySettings(),
                                           PDFRenderer::getDefaultFeatures(), PDFAnnotationManager::Target::View, nullptr);
    annotationManager.setDocument(PDFModifiedDocument(const_cast<PDFDocument*>(&document), activity));
    PDFTextLayoutGetter layoutGetter(nullptr, pageIndex);
    QList<PDFRenderError> errors;
    const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), size));
    annotationManager.drawPage(&painter, pageIndex, nullptr, layoutGetter, matrix, PDFColorConvertor(), errors);
    painter.end();
    return image;
}

int MarkupLayersTest::countDarkPixels(const QImage& image, QRect rect)
{
    int count = 0;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
    {
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            if (qGray(image.pixel(x, y)) < 200)
            {
                ++count;
            }
        }
    }
    return count;
}

void MarkupLayersTest::createLayers()
{
    const TestDocument test = createTestDocument();
    QVERIFY(PDFMarkupLayers::getLayers(&test.document).empty());

    PDFObjectReference review;
    PDFObjectReference takeoff;
    const PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        review = PDFMarkupLayers::createLayer(builder, "Review");
        takeoff = PDFMarkupLayers::createLayer(builder, QString::fromUtf8("Takeoff – Lighting"));
    });

    const std::vector<PDFMarkupLayers::Layer> layers = PDFMarkupLayers::getLayers(&document);
    QCOMPARE(layers.size(), size_t(2));
    QCOMPARE(layers[0].ocg, review);
    QCOMPARE(layers[0].name, QString("Review"));
    QCOMPARE(layers[1].name, QString::fromUtf8("Takeoff – Lighting"));
    QVERIFY(layers[0].visible);
    QVERIFY(layers[0].printed);
    QVERIFY(PDFMarkupLayers::isMarkupLayer(&document.getStorage(), takeoff));

    // Both layers are in one group of the layers panel
    const PDFOptionalContentProperties* properties = document.getCatalog()->getOptionalContentProperties();
    QVERIFY(properties->isValid());
    const PDFObject& order = document.getObject(properties->getDefaultConfiguration().getOrder());
    QVERIFY(order.isArray());
    QCOMPARE(order.getArray()->getCount(), size_t(1));
    const PDFObject& group = order.getArray()->getItem(0);
    QVERIFY(group.isArray());
    QCOMPARE(group.getArray()->getCount(), size_t(3));
    QCOMPARE(group.getArray()->getItem(0).getString(), QByteArray(PDFMarkupLayers::ORDER_GROUP_LABEL));
}

void MarkupLayersTest::layersOfDocumentWithDrawingLayers()
{
    // AutoCAD sheet with its own layers and without an order - the drawing
    // layers must stay in the layers panel, and they are not markup layers
    TestDocument test = createTestDocument();
    PDFObjectReference drawingLayer;
    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("OCG");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Name");
        factory << QString("E-LITE");
        factory.endDictionaryItem();
        factory.endDictionary();
        drawingLayer = builder->addObject(factory.takeObject());

        factory.beginDictionary();
        factory.beginDictionaryItem("OCGs");
        factory.beginArray();
        factory << drawingLayer;
        factory.endArray();
        factory.endDictionaryItem();
        factory.beginDictionaryItem("D");
        factory.beginDictionary();
        factory.beginDictionaryItem("BaseState");
        factory << WrapName("OFF");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("ON");
        factory.beginArray();
        factory << drawingLayer;
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->setCatalogOptionalContentProperties(builder->addObject(factory.takeObject()));
    });

    QVERIFY(PDFMarkupLayers::getLayers(&document).empty());

    PDFObjectReference markupLayer;
    document = modify(document, [&](PDFDocumentBuilder* builder) { markupLayer = PDFMarkupLayers::createLayer(builder, "Comments"); });

    const PDFOptionalContentProperties* properties = document.getCatalog()->getOptionalContentProperties();
    QCOMPARE(properties->getAllOptionalContentGroups().size(), size_t(2));
    const PDFObject& order = document.getObject(properties->getDefaultConfiguration().getOrder());
    QVERIFY(order.isArray());
    QCOMPARE(order.getArray()->getCount(), size_t(2));
    QCOMPARE(order.getArray()->getItem(0).getReference(), drawingLayer);

    // Base state OFF would hide the new layer, it is in the ON array
    const std::vector<PDFMarkupLayers::Layer> layers = PDFMarkupLayers::getLayers(&document);
    QCOMPARE(layers.size(), size_t(1));
    QCOMPARE(layers.front().ocg, markupLayer);
    QVERIFY(layers.front().visible);

    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    QCOMPARE(activity.getState(markupLayer), OCState::ON);
    QCOMPARE(activity.getState(drawingLayer), OCState::ON);
}

void MarkupLayersTest::annotationsOnLayer()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference layer;
    const PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        layer = PDFMarkupLayers::createLayer(builder, "Review");
        PDFMarkupLayers::setAnnotationsLayer(builder, { test.cloud, test.note }, layer);
    });

    const PDFObjectStorage* storage = &document.getStorage();
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(storage, test.cloud), layer);
    QCOMPARE(PDFMarkupLayers::getAnnotationLayerName(storage, test.note), QString("Review"));
    QVERIFY(!PDFMarkupLayers::getAnnotationLayer(storage, test.length).isValid());

    // Popup window of the note follows the note
    PDFAnnotationPtr note = PDFAnnotation::parse(storage, test.note);
    QVERIFY(note && note->asMarkupAnnotation());
    const PDFObjectReference popup = note->asMarkupAnnotation()->getPopupAnnotation();
    QVERIFY(popup.isValid());
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(storage, popup), layer);

    std::vector<PDFObjectReference> layerAnnotations = PDFMarkupLayers::getLayerAnnotations(&document, layer);
    QCOMPARE(layerAnnotations.size(), size_t(3));

    // Markups list shows the layer
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == test.cloud; });
    QVERIFY(it != items.cend());
    QCOMPARE(it->layer, QString("Review"));
    QCOMPARE(PDFMarkupsList::getCellText(*it, PDFMarkupsList::ColumnLayer), QString("Review"));
    const std::vector<QStringList> table = PDFMarkupsList::createTable(items);
    QCOMPARE(table.front().back(), QString("Layer"));

    // Out of the layer again
    const PDFDocument moved = modify(document, [&](PDFDocumentBuilder* builder) { PDFMarkupLayers::setAnnotationsLayer(builder, { test.cloud }, PDFObjectReference()); });
    QVERIFY(!PDFMarkupLayers::getAnnotationLayer(&moved.getStorage(), test.cloud).isValid());
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(&moved.getStorage(), test.note), layer);
}

void MarkupLayersTest::hiddenLayerIsNotDrawn()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference layer;
    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        layer = PDFMarkupLayers::createLayer(builder, "Review");
        PDFMarkupLayers::setAnnotationsLayer(builder, { test.cloud }, layer);
    });

    const QRect cloudRect(200, 612 - 260, 100, 60);
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    QVERIFY(countDarkPixels(renderAnnotations(document, &activity, 0), cloudRect) > 100);

    activity.setState(layer, OCState::OFF);
    QCOMPARE(countDarkPixels(renderAnnotations(document, &activity, 0), cloudRect), 0);

    // Not selectable either - the annotation manager reports it as suppressed
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFCMSManager cmsManager(nullptr);
    PDFAnnotationManager annotationManager(&fontCache, &iccProfileCache, &cmsManager, &activity, PDFMeshQualitySettings(),
                                           PDFRenderer::getDefaultFeatures(), PDFAnnotationManager::Target::View, nullptr);
    annotationManager.setDocument(PDFModifiedDocument(&document, &activity));
    int suppressed = 0;
    for (const PDFAnnotationManager::PageAnnotation& pageAnnotation : annotationManager.getPageAnnotations(0).annotations)
    {
        if (annotationManager.isAnnotationSuppressedByOptionalContent(pageAnnotation))
        {
            ++suppressed;
            QCOMPARE(pageAnnotation.annotation->getSelfReference(), test.cloud);
        }
    }
    QCOMPARE(suppressed, 1);

    activity.setState(layer, OCState::ON);
    QVERIFY(countDarkPixels(renderAnnotations(document, &activity, 0), cloudRect) > 100);
}

void MarkupLayersTest::activityGetsNewLayers()
{
    const TestDocument test = createTestDocument();
    PDFDocument document = test.document;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);

    PDFObjectReference shown;
    PDFObjectReference hidden;
    PDFDocument modified = modify(document, [&](PDFDocumentBuilder* builder)
    {
        shown = PDFMarkupLayers::createLayer(builder, "Shown");
        hidden = PDFMarkupLayers::createLayer(builder, "Hidden");
        PDFMarkupLayers::setLayerVisible(builder, hidden, false);
    });

    // Activity of the opened document gets the new layers with the default states
    activity.setDocument(&modified);
    QCOMPARE(activity.getState(shown), OCState::ON);
    QCOMPARE(activity.getState(hidden), OCState::OFF);

    // States changed by the user are kept over further modifications
    activity.setState(shown, OCState::OFF);
    PDFDocument renamed = modify(modified, [&](PDFDocumentBuilder* builder) { PDFMarkupLayers::renameLayer(builder, shown, "Shown 2"); });
    activity.setDocument(&renamed);
    QCOMPARE(activity.getState(shown), OCState::OFF);
}

void MarkupLayersTest::renameVisiblePrinted()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference layer;
    PDFObjectReference other;
    const PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        layer = PDFMarkupLayers::createLayer(builder, "Takeoff");
        other = PDFMarkupLayers::createLayer(builder, "Review");
        PDFMarkupLayers::renameLayer(builder, layer, "Takeoff (internal)");
        PDFMarkupLayers::setLayerVisible(builder, layer, false);
        PDFMarkupLayers::setLayerPrinted(builder, layer, false);
    });

    std::vector<PDFMarkupLayers::Layer> layers = PDFMarkupLayers::getLayers(&document);
    QCOMPARE(layers.size(), size_t(2));
    QCOMPARE(layers[0].name, QString("Takeoff (internal)"));
    QVERIFY(!layers[0].visible);
    QVERIFY(!layers[0].printed);
    QVERIFY(layers[1].visible);
    QVERIFY(layers[1].printed);

    // Printing applies the print state of the layer, the other layer is printed
    PDFOptionalContentActivity printActivity(&document, OCUsage::Print, nullptr);
    QCOMPARE(printActivity.getState(layer), OCState::OFF);
    QCOMPARE(printActivity.getState(other), OCState::ON);

    // Printed and visible again
    const PDFDocument restored = modify(document, [&](PDFDocumentBuilder* builder)
    {
        PDFMarkupLayers::setLayerVisible(builder, layer, true);
        PDFMarkupLayers::setLayerPrinted(builder, layer, true);
    });
    layers = PDFMarkupLayers::getLayers(&restored);
    QVERIFY(layers[0].visible);
    QVERIFY(layers[0].printed);
    PDFOptionalContentActivity restoredPrintActivity(&restored, OCUsage::Print, nullptr);
    QCOMPARE(restoredPrintActivity.getState(layer), OCState::ON);
}

void MarkupLayersTest::removeLayer()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference review;
    PDFObjectReference takeoff;
    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        review = PDFMarkupLayers::createLayer(builder, "Review");
        takeoff = PDFMarkupLayers::createLayer(builder, "Takeoff");
        PDFMarkupLayers::setLayerVisible(builder, review, false);
        PDFMarkupLayers::setAnnotationsLayer(builder, { test.cloud }, review);
        PDFMarkupLayers::setAnnotationsLayer(builder, { test.length }, takeoff);
    });

    document = modify(document, [&](PDFDocumentBuilder* builder) { PDFMarkupLayers::removeLayer(builder, review); });

    // The markup is kept, out of the layer
    const std::vector<PDFMarkupLayers::Layer> layers = PDFMarkupLayers::getLayers(&document);
    QCOMPARE(layers.size(), size_t(1));
    QCOMPARE(layers.front().ocg, takeoff);
    QVERIFY(!PDFMarkupLayers::getAnnotationLayer(&document.getStorage(), test.cloud).isValid());
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(&document.getStorage(), test.length), takeoff);
    QCOMPARE(PDFMarkupsList::collect(&document).size(), PDFMarkupsList::collect(&test.document).size());

    const PDFOptionalContentConfiguration& configuration = document.getCatalog()->getOptionalContentProperties()->getDefaultConfiguration();
    QVERIFY(configuration.getOffArray().empty());

    // The last layer - optional content properties are removed
    document = modify(document, [&](PDFDocumentBuilder* builder) { PDFMarkupLayers::removeLayer(builder, takeoff); });
    QVERIFY(PDFMarkupLayers::getLayers(&document).empty());
    QVERIFY(!document.getCatalog()->getOptionalContentProperties()->isValid());
    QVERIFY(!PDFMarkupLayers::getAnnotationLayer(&document.getStorage(), test.length).isValid());
}

void MarkupLayersTest::hiddenMarkups()
{
    const TestDocument test = createTestDocument();
    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        PDFMarkupLayers::setAnnotationsHidden(builder, { test.cloud, test.countA }, true);
        PDFMarkupsList::setStatus(builder, test.note, PDFMarkupStatus::Accepted, "Bob");
    });

    const PDFObjectStorage* storage = &document.getStorage();
    QVERIFY(PDFMarkupLayers::isAnnotationHidden(storage, test.cloud));
    QVERIFY(!PDFMarkupLayers::isAnnotationHidden(storage, test.note));

    // Hidden state replies are not hidden markups
    std::vector<PDFObjectReference> hidden = PDFMarkupLayers::getHiddenMarkups(&document);
    std::sort(hidden.begin(), hidden.end());
    std::vector<PDFObjectReference> expected = { test.cloud, test.countA };
    std::sort(expected.begin(), expected.end());
    QCOMPARE(hidden, expected);

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == test.cloud; });
    QVERIFY(it != items.cend());
    QVERIFY(it->hidden);
    QCOMPARE(PDFMarkupsList::getCellText(*it, PDFMarkupsList::ColumnLayer), QString("(hidden)"));

    // Not drawn
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    QCOMPARE(countDarkPixels(renderAnnotations(document, &activity, 0), QRect(200, 612 - 260, 100, 60)), 0);

    document = modify(document, [&](PDFDocumentBuilder* builder) { PDFMarkupLayers::setAnnotationsHidden(builder, PDFMarkupLayers::getHiddenMarkups(&document), false); });
    QVERIFY(PDFMarkupLayers::getHiddenMarkups(&document).empty());
    QVERIFY(countDarkPixels(renderAnnotations(document, &activity, 0), QRect(200, 612 - 260, 100, 60)) > 100);
}

void MarkupLayersTest::newMarkupsOnCurrentLayer()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference layer;
    PDFObjectReference otherLayer;
    const PDFDocument oldDocument = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        layer = PDFMarkupLayers::createLayer(builder, "Takeoff");
        otherLayer = PDFMarkupLayers::createLayer(builder, "Review");
    });

    PDFObjectReference newCloud;
    PDFObjectReference newNote;
    PDFObjectReference newLink;
    PDFObjectReference pastedOnOtherLayer;
    const PDFDocument newDocument = modify(oldDocument, [&](PDFDocumentBuilder* builder)
    {
        newCloud = builder->createAnnotationSquare(test.page2, QRectF(300, 300, 50, 50), 1.0, QColor(), Qt::red, "Bob", "Revision", "New");
        newNote = builder->createAnnotationText(test.page2, QRectF(10, 300, 20, 20), TextAnnotationIcon::Comment, "Bob", QString(), "New note", true);
        newLink = builder->createAnnotationLink(test.page2, QRectF(10, 400, 50, 20), QString("https://example.com"), LinkHighlightMode::Invert);
        pastedOnOtherLayer = builder->createAnnotationSquare(test.page2, QRectF(400, 300, 50, 50), 1.0, QColor(), Qt::red, "Bob", "Revision", "Pasted");
        PDFMarkupLayers::setAnnotationsLayer(builder, { pastedOnOtherLayer }, otherLayer);
    });

    std::vector<PDFObjectReference> newMarkups = PDFMarkupLayers::findNewMarkups(&oldDocument, &newDocument);
    std::sort(newMarkups.begin(), newMarkups.end());
    std::vector<PDFObjectReference> expected = { newCloud, newNote };
    std::sort(expected.begin(), expected.end());
    QCOMPARE(newMarkups, expected);

    // Filter of the editor places them on the current layer (popup windows too)
    PDFDocument result;
    QVERIFY(pdfviewer::PDFMarkupLayersController::applyLayerAndCaptions(&oldDocument, &newDocument, layer, result));
    const PDFObjectStorage* storage = &result.getStorage();
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(storage, newCloud), layer);
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(storage, newNote), layer);
    QVERIFY(!PDFMarkupLayers::getAnnotationLayer(storage, newLink).isValid());
    QCOMPARE(PDFMarkupLayers::getAnnotationLayer(storage, pastedOnOtherLayer), otherLayer);
    QVERIFY(!PDFMarkupLayers::getAnnotationLayer(storage, test.cloud).isValid());

    // No current layer and no captions - nothing to do
    PDFDocument unchanged;
    QVERIFY(!pdfviewer::PDFMarkupLayersController::applyLayerAndCaptions(&oldDocument, &newDocument, PDFObjectReference(), unchanged));
}

void MarkupLayersTest::layersTreeModelFollowsLayers()
{
    const TestDocument test = createTestDocument();
    PDFDocument document = test.document;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);

    PDFOptionalContentTreeItemModel model(nullptr);
    model.setDocument(PDFModifiedDocument(&document, &activity));
    model.setActivity(&activity);
    QCOMPARE(model.rowCount(QModelIndex()), 0);

    // Annotation modification creating a layer - the layers panel shows it
    PDFObjectReference layer;
    PDFDocument withLayer = modify(document, [&](PDFDocumentBuilder* builder) { layer = PDFMarkupLayers::createLayer(builder, "Review"); });
    activity.setDocument(&withLayer);
    model.setDocument(PDFModifiedDocument(&withLayer, &activity, PDFModifiedDocument::Annotation));
    QCOMPARE(model.rowCount(QModelIndex()), 1);
    const QModelIndex groupIndex = model.index(0, 0, QModelIndex());
    QCOMPARE(model.data(groupIndex, Qt::DisplayRole).toString(), QString(PDFMarkupLayers::ORDER_GROUP_LABEL));
    QCOMPARE(model.rowCount(groupIndex), 1);
    const QModelIndex layerIndex = model.index(0, 0, groupIndex);
    QCOMPARE(model.data(layerIndex, Qt::DisplayRole).toString(), QString("Review"));
    QCOMPARE(model.data(layerIndex, Qt::CheckStateRole).toInt(), int(Qt::Checked));

    // Unchecking in the panel hides the layer
    QVERIFY(model.setData(layerIndex, int(Qt::Unchecked), Qt::CheckStateRole));
    QCOMPARE(activity.getState(layer), OCState::OFF);

    // Renamed
    PDFDocument renamed = modify(withLayer, [&](PDFDocumentBuilder* builder) { PDFMarkupLayers::renameLayer(builder, layer, "Client"); });
    activity.setDocument(&renamed);
    model.setDocument(PDFModifiedDocument(&renamed, &activity, PDFModifiedDocument::Annotation));
    QCOMPARE(model.data(model.index(0, 0, model.index(0, 0, QModelIndex())), Qt::DisplayRole).toString(), QString("Client"));
}

void MarkupLayersTest::writtenAndRead()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference layer;
    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        layer = PDFMarkupLayers::createLayer(builder, "Takeoff");
        PDFMarkupLayers::setLayerPrinted(builder, layer, false);
        PDFMarkupLayers::setAnnotationsLayer(builder, { test.length }, layer);
        PDFMarkupLayers::setAnnotationsHidden(builder, { test.cloud }, true);
        PDFMarkupCaption::setCaption(builder, test.length, "{name} {length} @ {circuit}", { { "name", "Run 1" }, { "circuit", "C-4" } });
    });
    PDFDocumentBuilder captionBuilder(&document);
    QCOMPARE(PDFMarkupCaption::updateCaptions(&captionBuilder, &document).size(), size_t(1));
    document = captionBuilder.build();

    const PDFDocument readDocument = writeAndRead(document);
    QVERIFY(readDocument.getCatalog()->getPageCount() == 2);

    const std::vector<PDFMarkupLayers::Layer> layers = PDFMarkupLayers::getLayers(&readDocument);
    QCOMPARE(layers.size(), size_t(1));
    QCOMPARE(layers.front().name, QString("Takeoff"));
    QVERIFY(!layers.front().printed);

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&readDocument);
    auto length = std::find_if(items.cbegin(), items.cend(), [](const PDFMarkupsListItem& item) { return item.kind == PDFMarkupKind::Length; });
    QVERIFY(length != items.cend());
    QCOMPARE(length->layer, QString("Takeoff"));
    QCOMPARE(length->contents, QString("Run 1 1.75 ft @ C-4"));
    QCOMPARE(PDFMarkupCaption::getTemplate(&readDocument.getStorage(), length->annotation), QString("{name} {length} @ {circuit}"));
    QCOMPARE(PDFMarkupCaption::getFields(&readDocument.getStorage(), length->annotation).at("circuit"), QString("C-4"));
    QCOMPARE(PDFMarkupLayers::getHiddenMarkups(&readDocument).size(), size_t(1));
}

void MarkupLayersTest::captionTemplate()
{
    PDFMarkupCaption::Context context;
    context.item.kind = PDFMarkupKind::Area;
    context.item.subject = "Parking";
    context.item.area = 1234.567;
    context.item.areaUnit = "sq ft";
    context.item.length = 140.25;
    context.item.lengthUnit = "ft";
    context.item.sheet = "LT-1";
    context.item.pageIndex = 2;
    context.item.layer = "Takeoff";
    context.item.author = "Alice";
    context.sheetCount = 3;
    context.totalCount = 7;
    context.fields = { { "name", "Lot B" }, { "circuit", "C-4" } };

    QCOMPARE(PDFMarkupCaption::evaluate("{name}: A = {area}, P = {perimeter}", context), QString("Lot B: A = 1234.57 sq ft, P = 140.25 ft"));
    QCOMPARE(PDFMarkupCaption::evaluate("{name}: A = {area:0}", context), QString("Lot B: A = 1235 sq ft"));
    QCOMPARE(PDFMarkupCaption::evaluate("{TYPE} {length:1} @ {Circuit}", context), QString("Parking 140.3 ft @ C-4"));
    QCOMPARE(PDFMarkupCaption::evaluate("{count} of {total} on {sheet} (page {page}) [{layer}] {author}", context), QString("3 of 7 on LT-1 (page 3) [Takeoff] Alice"));
    QCOMPARE(PDFMarkupCaption::evaluate("{{literal}} {missing} {name}", context), QString("{literal}  Lot B"));
    QCOMPARE(PDFMarkupCaption::evaluate("  {missing} {name}\n {angle} {sheet} ", context), QString("Lot B\nLT-1"));
    QCOMPARE(PDFMarkupCaption::evaluate("{name", context), QString("{name"));
    QCOMPARE(PDFMarkupCaption::evaluate("{measurement}", context), QString("A = 1234.57 sq ft, P = 140.25 ft"));

    // Fields of the template
    QCOMPARE(PDFMarkupCaption::getTemplateFieldNames("{Name} {length:2} @ {circuit} {name}"), QStringList({ "name", "length", "circuit" }));
    QCOMPARE(PDFMarkupCaption::getOwnFieldNames("{Name} {length:2} @ {circuit} {area}"), QStringList({ "name", "circuit" }));

    // Own field overrides a computed one
    context.fields["sheet"] = "Override";
    QCOMPARE(PDFMarkupCaption::evaluate("{sheet}", context), QString("Override"));
}

void MarkupLayersTest::captionFieldsAndUpdate()
{
    const TestDocument test = createTestDocument();
    QVERIFY(!PDFMarkupCaption::hasCaptions(&test.document));

    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        PDFMarkupCaption::setCaption(builder, test.countA, "{count} x {type}", { });
        PDFMarkupCaption::setCaption(builder, test.area, "{name}: {area}", { { "Name", "Lot B" } });
    });
    QVERIFY(PDFMarkupCaption::hasCaptions(&document));

    // Contexts: counts of the same type on the sheet
    const std::vector<PDFMarkupCaption::Context> contexts = PDFMarkupCaption::createContexts(&document, { test.countA, test.area, test.link });
    QCOMPARE(contexts.size(), size_t(3));
    QCOMPARE(contexts[0].sheetCount, 2);
    QCOMPARE(contexts[0].totalCount, 2);
    QCOMPARE(contexts[1].fields.at("name"), QString("Lot B"));
    QVERIFY(!contexts[2].item.annotation.isValid());

    PDFDocumentBuilder builder(&document);
    std::vector<PDFObjectReference> changed = PDFMarkupCaption::updateCaptions(&builder, &document);
    QCOMPARE(changed.size(), size_t(2));
    document = builder.build();
    QCOMPARE(getContents(document, test.countA), QString("2 x A"));
    QCOMPARE(getContents(document, test.area), QString("Lot B: 1 sq ft"));

    // Up to date - nothing changed again
    PDFDocumentBuilder builder2(&document);
    QVERIFY(PDFMarkupCaption::updateCaptions(&builder2, &document).empty());

    // A third fixture A on the sheet - the filter of the modifications updates the count
    PDFDocument added = modify(document, [&](PDFDocumentBuilder* builder)
    {
        const PDFObjectReference marker = builder->createAnnotationCircle(test.page1, QRectF(440, 400, 10, 10), 1.0, Qt::yellow, Qt::black, "Alice", "Fixture A", "A");
        PDFObjectFactory typeFactory;
        typeFactory << QString("A");
        setEntry(*builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
    });
    PDFDocument result;
    QVERIFY(pdfviewer::PDFMarkupLayersController::applyLayerAndCaptions(&document, &added, PDFObjectReference(), result));
    QCOMPARE(getContents(result, test.countA), QString("3 x A"));

    // Removed caption keeps the text, fields are kept
    PDFDocument removed = modify(result, [&](PDFDocumentBuilder* builder) { PDFMarkupCaption::setCaption(builder, test.area, QString(), PDFMarkupCaption::getFields(builder->getStorage(), test.area)); });
    QVERIFY(PDFMarkupCaption::getTemplate(&removed.getStorage(), test.area).isEmpty());
    QCOMPARE(getContents(removed, test.area), QString("Lot B: 1 sq ft"));
    QCOMPARE(PDFMarkupCaption::getFields(&removed.getStorage(), test.area).at("name"), QString("Lot B"));
}

void MarkupLayersTest::captionFollowsMeasurement()
{
    const TestDocument test = createTestDocument();
    PDFDocument document = modify(test.document, [&](PDFDocumentBuilder* builder)
    {
        PDFMarkupCaption::setCaption(builder, test.length, "{name} {length}", { { "name", "Feeder" } });
    });
    PDFDocumentBuilder builder(&document);
    PDFMarkupCaption::updateCaptions(&builder, &document);
    document = builder.build();
    QCOMPARE(getContents(document, test.length), QString("Feeder 1.75 ft"));

    // Polyline stretched twice - the measured value is recomputed by the manipulator
    // and the caption by the filter of the modifications
    PDFDocument stretched = modify(document, [&](PDFDocumentBuilder* builder)
    {
        QTransform transform;
        transform.translate(300, 300);
        transform.scale(2.0, 2.0);
        transform.translate(-300, -300);
        PDFAnnotationManipulator::transformAnnotation(builder, test.length, transform);
    });
    PDFDocument result;
    const bool changed = pdfviewer::PDFMarkupLayersController::applyLayerAndCaptions(&document, &stretched, PDFObjectReference(), result);
    const PDFDocument& finalDocument = changed ? result : stretched;
    QCOMPARE(getContents(finalDocument, test.length), QString("Feeder 3.5 ft"));
}

void MarkupLayersTest::layersDialog()
{
    std::vector<PDFMarkupLayers::Layer> layers(2);
    layers[0].ocg = PDFObjectReference(10, 0);
    layers[0].name = "Review";
    layers[1].ocg = PDFObjectReference(11, 0);
    layers[1].name = "Takeoff";
    layers[1].printed = false;

    pdfviewer::PDFMarkupLayersDialog dialog(layers, { 3, 5 }, nullptr);
    QTableWidget* table = dialog.getTable();
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(table->item(1, 0)->text(), QString("Takeoff"));
    QCOMPARE(table->item(1, 2)->checkState(), Qt::Unchecked);
    QCOMPARE(table->item(1, 3)->text(), QString("5"));

    // Rename, hide, new layer, remove
    table->item(0, 0)->setText("Client Comments");
    table->item(0, 1)->setCheckState(Qt::Unchecked);
    QTest::mouseClick(dialog.getNewButton(), Qt::LeftButton);
    QCOMPARE(table->rowCount(), 3);
    QCOMPARE(table->item(2, 0)->text(), QString("Layer 1"));
    table->setCurrentCell(1, 0);
    QTest::mouseClick(dialog.getRemoveButton(), Qt::LeftButton);
    QCOMPARE(table->rowCount(), 2);

    const std::vector<pdfviewer::PDFMarkupLayersDialog::Layer> result = dialog.getLayers();
    QCOMPARE(result.size(), size_t(3));
    QCOMPARE(result[0].name, QString("Client Comments"));
    QVERIFY(!result[0].visible);
    QVERIFY(result[1].removed);
    QVERIFY(!result[2].ocg.isValid());
    QCOMPARE(result[2].name, QString("Layer 1"));
    QVERIFY(result[2].visible && result[2].printed);

    QCOMPARE(pdfviewer::PDFMarkupLayersDialog::getUniqueName({ "Layer 1", "layer 2" }, "Layer"), QString("Layer 3"));
}

void MarkupLayersTest::captionDialog()
{
    PDFMarkupCaption::Context first;
    first.item.kind = PDFMarkupKind::Length;
    first.item.annotation = PDFObjectReference(1, 0);
    first.item.length = 120.5;
    first.item.lengthUnit = "ft";
    first.fields = { { "name", "Run 1" }, { "circuit", "C-1" } };

    PDFMarkupCaption::Context second = first;
    second.item.annotation = PDFObjectReference(2, 0);
    second.fields = { { "name", "Run 2" }, { "circuit", "C-1" } };

    pdfviewer::PDFMarkupCaptionDialog dialog({ first, second }, "{name} {length} @ {circuit}", nullptr);
    QCOMPARE(dialog.getPreview(), QString("Run 1 120.5 ft @ C-1"));

    // Own fields: name differs (left empty, kept), circuit is the same
    QTableWidget* table = dialog.getFieldsTable();
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(table->item(0, 0)->text(), QString("name"));
    QCOMPARE(table->item(0, 1)->text(), QString());
    QCOMPARE(table->item(1, 1)->text(), QString("C-1"));
    QVERIFY(dialog.getEditedFields().empty());

    dialog.setFieldValue("circuit", "C-7");
    QCOMPARE(dialog.getEditedFields().size(), size_t(1));
    QCOMPARE(dialog.getEditedFields().at("circuit"), QString("C-7"));
    QCOMPARE(dialog.getPreview(), QString("Run 1 120.5 ft @ C-7"));

    // Template without the circuit - the edited circuit is not applied
    dialog.getTemplateEdit()->setText("{name}: {length:0}");
    QCOMPARE(table->rowCount(), 1);
    QVERIFY(dialog.getEditedFields().empty());
    QCOMPARE(dialog.getPreview(), QString("Run 1: 121 ft"));

    // Presets with examples, saved preset
    QComboBox* presets = dialog.getPresetComboBox();
    QCOMPARE(presets->count(), int(pdfviewer::PDFMarkupCaptionDialog::getDefaultPresets().size()) + 1);
    presets->setCurrentIndex(1);
    Q_EMIT presets->activated(1);
    QCOMPARE(dialog.getTemplate(), pdfviewer::PDFMarkupCaptionDialog::getDefaultPresets().front());

    dialog.setTemplate("{name} / {circuit}");
    QTest::mouseClick(dialog.getSavePresetButton(), Qt::LeftButton);
    QCOMPARE(pdfviewer::PDFMarkupCaptionDialog::getPresets().front(), QString("{name} / {circuit}"));

    QVERIFY(!dialog.isRemoveCaption());
    QTest::mouseClick(dialog.getRemoveButton(), Qt::LeftButton);
    QVERIFY(dialog.isRemoveCaption());
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
}

QTEST_MAIN(MarkupLayersTest)

#include "tst_markuplayerstest.moc"
