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


#include "pdfmarkuplegend.h"
#include "pdfmarkupslist.h"
#include "pdfannotationmanipulator.h"
#include "pdfmarkupcolumns.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfrenderer.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfoptionalcontent.h"
#include "pdftextlayout.h"
#include "pdfmarkuplegenddialog.h"
#include "pdfmarkuplegendcontroller.h"
#include "pdfmarkuplayerscontroller.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"

#include <QtTest>
#include <QBuffer>
#include <QPainter>
#include <QMenu>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QListWidget>
#include <QTemporaryDir>

using namespace pdf;

/// Tests of the markup legend (PDFMarkupLegend), its dialog and its commands in the editor
class MarkupLegendTest : public QObject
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
    void tableOfSheet();
    void allMarkupsAndKindColumn();
    void symbols();
    void placeAndUpdate();
    void sheetAndDocumentScope();
    void copiedToAnotherSheet();
    void rotatedPage();
    void customColumns();
    void settingsStoredAndRead();
    void drawnTable();
    void filterUpdatesLegends();
    void dialog();
    void editorWindow();

private:
    /// Test document: two trenches (100 ft and 50 ft), a paved area (100 sq ft),
    /// two fixtures A1 (with appearance streams) and a cloud on the first page,
    /// one fixture A1 on the second page
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference page2;
        PDFObjectReference trench;
        PDFObjectReference trench2;
        PDFObjectReference area;
        PDFObjectReference fixture1;
        PDFObjectReference fixture2;
        PDFObjectReference fixture3;
        PDFObjectReference cloud;
    };

    static TestDocument createTestDocument(PageRotation rotation = PageRotation::None);
    static PDFObjectReference addFixture(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rect, const QString& type);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure(PDFReal factor);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static QStringList rowTexts(const PDFMarkupLegendTable& table);
    static QByteArray getLegendContent(const PDFDocument& document, PDFObjectReference legend);
    static QString getContents(const PDFDocument& document, PDFObjectReference annotation);
    static PDFDocument placeLegend(const PDFDocument& document, PDFInteger pageIndex, QPointF topLeft, const PDFMarkupLegendSettings& settings, PDFObjectReference* legend);
    static QImage renderPage(const PDFDocument& document, PDFInteger pageIndex);

    QTemporaryDir m_temporaryDirectory;
};

void MarkupLegendTest::initTestCase()
{
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("MarkupLegend");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
    QSettings().clear();
}

void MarkupLegendTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject MarkupLegendTest::createMeasure(PDFReal factor)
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
    factory << QString("1 in = 10 ft");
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

PDFDocument MarkupLegendTest::writeAndRead(const PDFDocument& document)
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

PDFObjectReference MarkupLegendTest::addFixture(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rect, const QString& type)
{
    const PDFObjectReference marker = builder.createAnnotationCircle(page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
    PDFObjectFactory typeFactory;
    typeFactory << type;
    setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
    builder.updateAnnotationAppearanceStreams(marker);
    return marker;
}

MarkupLegendTest::TestDocument MarkupLegendTest::createTestDocument(PageRotation rotation)
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page = builder.appendPage(QRectF(0, 0, 1224, 792));
    result.page2 = builder.appendPage(QRectF(0, 0, 1224, 792));
    if (rotation != PageRotation::None)
    {
        builder.setPageRotation(result.page, rotation);
    }

    // One point is 1/7.2 ft (1 in = 10 ft)
    const PDFReal factor = 1.0 / 7.2;

    // Trench: 720 pt = 100 ft
    result.trench = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(100, 100), QPointF(400, 100), QPointF(400, 400), QPointF(520, 400) }), 2.0, QColor(), Qt::blue, "Alice", "Trench", "100 ft");
    setEntry(builder, result.trench, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.trench, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.trench, "Measure", createMeasure(factor));

    // Second trench: 360 pt = 50 ft
    result.trench2 = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(600, 100), QPointF(750, 100), QPointF(750, 250), QPointF(810, 250) }), 2.0, QColor(), Qt::blue, "Alice", "Trench", "50 ft");
    setEntry(builder, result.trench2, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.trench2, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.trench2, "Measure", createMeasure(factor));

    // Area: 72 x 72 pt = 10 x 10 ft = 100 sq ft
    result.area = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(900, 500), QPointF(972, 500), QPointF(972, 572), QPointF(900, 572) }), 1.0, QColor(0, 200, 0), QColor(0, 128, 0), "Alice", "Paving", "A = 100 sq ft");
    setEntry(builder, result.area, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, result.area, "Measure", createMeasure(factor));

    result.fixture1 = addFixture(builder, result.page, QRectF(400, 600, 10, 10), "A1");
    result.fixture2 = addFixture(builder, result.page, QRectF(450, 600, 10, 10), "A1");
    result.fixture3 = addFixture(builder, result.page2, QRectF(450, 600, 10, 10), "A1");

    result.cloud = builder.createAnnotationSquare(result.page, QRectF(200, 650, 100, 60), 1.0, QColor(), Qt::red, "Bob", "Revision", "Move the pole");

    result.document = builder.build();
    return result;
}

QStringList MarkupLegendTest::rowTexts(const PDFMarkupLegendTable& table)
{
    QStringList texts;
    for (const PDFMarkupLegendRow& row : table.rows)
    {
        texts << row.cells.join(QChar('|'));
    }
    return texts;
}

QByteArray MarkupLegendTest::getLegendContent(const PDFDocument& document, PDFObjectReference legend)
{
    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(legend));
    if (!dictionary)
    {
        return QByteArray();
    }
    const PDFDictionary* appearance = document.getDictionaryFromObject(dictionary->get("AP"));
    if (!appearance)
    {
        return QByteArray();
    }
    const PDFObject& form = document.getObject(appearance->get("N"));
    return form.isStream() ? document.getDecodedStream(form.getStream()) : QByteArray();
}

QString MarkupLegendTest::getContents(const PDFDocument& document, PDFObjectReference annotation)
{
    PDFDocumentDataLoaderDecorator loader(&document);
    return loader.readTextStringFromDictionary(document.getDictionaryFromObject(document.getObjectByReference(annotation)), "Contents", QString());
}

PDFDocument MarkupLegendTest::placeLegend(const PDFDocument& document, PDFInteger pageIndex, QPointF topLeft, const PDFMarkupLegendSettings& settings, PDFObjectReference* legend)
{
    PDFDocumentBuilder builder(&document);
    *legend = PDFMarkupLegend::createLegend(&builder, &document, pageIndex, topLeft, settings);
    return builder.build();
}

QImage MarkupLegendTest::renderPage(const PDFDocument& document, PDFInteger pageIndex)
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

    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QSize size = page->getRotatedMediaBox().size().toSize();
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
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

void MarkupLegendTest::tableOfSheet()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    PDFMarkupLegendSettings settings;
    const PDFMarkupLegendTable table = PDFMarkupLegend::createTable(&test.document, items, settings, 0, "E-101");

    QCOMPARE(table.title, QString("MARKUP LEGEND - E-101"));

    // Counts first, then lengths and areas; the cloud is not a takeoff markup;
    // the fixture of the second sheet is not counted
    const QStringList expected = { "Markup|Count|Length|Area",
                                   "A1|2||",
                                   "Trench|2|150 ft|",
                                   "Paving|1||100 sq ft",
                                   "Total|5|150 ft|100 sq ft" };
    QCOMPARE(rowTexts(table), expected);
    QCOMPARE(table.rightAligned, std::vector<bool>({ false, true, true, true }));
    QVERIFY(table.rows.front().bold);
    QVERIFY(table.rows.back().bold);
    QVERIFY(!table.rows.front().symbol.isValid());
    QVERIFY(table.rows[1].symbol.isValid());

    // Without the lengths, areas and totals
    settings.showLength = false;
    settings.showArea = false;
    settings.showTotal = false;
    const PDFMarkupLegendTable countsOnly = PDFMarkupLegend::createTable(&test.document, items, settings, 0, QString());
    QCOMPARE(countsOnly.title, QString("MARKUP LEGEND"));
    QCOMPARE(rowTexts(countsOnly), QStringList({ "Markup|Count", "A1|2", "Trench|2", "Paving|1" }));

    // Length column is left out, when no row has a length
    PDFMarkupLegendSettings defaultSettings;
    const PDFMarkupLegendTable secondSheet = PDFMarkupLegend::createTable(&test.document, items, defaultSettings, 1, QString());
    QCOMPARE(rowTexts(secondSheet), QStringList({ "Markup|Count", "A1|1", "Total|1" }));

    // Sheet without markups has only the header and the total
    PDFMarkupLegendSettings customTitle;
    customTitle.title = "LIGHTING TAKEOFF";
    const PDFMarkupLegendTable empty = PDFMarkupLegend::createTable(&test.document, PDFMarkupsListItems(), customTitle, 0, QString());
    QCOMPARE(empty.title, QString("LIGHTING TAKEOFF"));
    QCOMPARE(rowTexts(empty), QStringList({ "Markup|Count", "Total|0" }));
}

void MarkupLegendTest::allMarkupsAndKindColumn()
{
    TestDocument test = createTestDocument();

    // Hidden markups are not listed
    {
        PDFDocumentBuilder builder(&test.document);
        setEntry(builder, test.trench2, "F", PDFObject::createInteger(2 + 4));
        test.document = builder.build();
    }

    PDFMarkupLegendSettings settings;
    settings.takeoffOnly = false;
    settings.showKind = true;
    settings.showTotal = false;
    const PDFMarkupLegendTable table = PDFMarkupLegend::createTable(&test.document, PDFMarkupsList::collect(&test.document), settings, 0, QString());

    const QStringList texts = rowTexts(table);
    QCOMPARE(texts.front(), QString("Markup|Kind|Count|Length|Area"));
    QVERIFY(texts.contains("Revision|Rectangle|1||"));
    QVERIFY(texts.contains("Trench|Length|1|100 ft|"));
    QCOMPARE(texts.size(), 5);
}

void MarkupLegendTest::symbols()
{
    const TestDocument test = createTestDocument();

    // Counted fixture is drawn by its appearance stream
    const PDFMarkupLegendSymbol fixture = PDFMarkupLegend::getSymbol(&test.document, test.fixture1, PDFMarkupKind::Count);
    QCOMPARE(fixture.shape, PDFMarkupLegendSymbol::Shape::Appearance);
    QVERIFY(fixture.appearance.isValid());
    QVERIFY(test.document.getObjectByReference(fixture.appearance).isStream());
    QVERIFY(fixture.appearanceBox.width() > 5.0);

    // Measured length is a dimension line in the color of the markup
    const PDFMarkupLegendSymbol trench = PDFMarkupLegend::getSymbol(&test.document, test.trench, PDFMarkupKind::Length);
    QCOMPARE(trench.shape, PDFMarkupLegendSymbol::Shape::Dimension);
    QCOMPARE(trench.strokeColor.rgb(), QColor(Qt::blue).rgb());
    QCOMPARE(trench.lineWidth, 2.0);
    QVERIFY(!trench.fillColor.isValid());

    // Area is a rectangle with the border and the interior of the markup
    const PDFMarkupLegendSymbol area = PDFMarkupLegend::getSymbol(&test.document, test.area, PDFMarkupKind::Area);
    QCOMPARE(area.shape, PDFMarkupLegendSymbol::Shape::Rectangle);
    QCOMPARE(area.strokeColor.rgb(), QColor(0, 128, 0).rgb());
    QCOMPARE(area.fillColor.rgb(), QColor(0, 200, 0).rgb());

    // Cloud without the interior
    const PDFMarkupLegendSymbol cloud = PDFMarkupLegend::getSymbol(&test.document, test.cloud, PDFMarkupKind::Rectangle);
    QCOMPARE(cloud.shape, PDFMarkupLegendSymbol::Shape::Rectangle);
    QCOMPARE(cloud.strokeColor.rgb(), QColor(Qt::red).rgb());
    QVERIFY(!cloud.fillColor.isValid());

    // Transparent interior is blended with the paper
    {
        PDFDocumentBuilder builder(&test.document);
        setEntry(builder, test.area, "ca", PDFObject::createReal(0.5));
        setEntry(builder, test.area, "CA", PDFObject::createReal(1.0));
        const PDFDocument document = builder.build();
        const PDFMarkupLegendSymbol transparent = PDFMarkupLegend::getSymbol(&document, test.area, PDFMarkupKind::Area);
        QCOMPARE(transparent.fillColor.red(), 128);
        QCOMPARE(transparent.fillColor.green(), 228);
        QCOMPARE(transparent.strokeColor.rgb(), QColor(0, 128, 0).rgb());
    }

    // Count marker without the appearance stream is a circle of its color
    {
        PDFDocumentBuilder builder(&test.document);
        setEntry(builder, test.fixture1, "AP", PDFObject());
        const PDFDocument document = builder.build();
        const PDFMarkupLegendSymbol circle = PDFMarkupLegend::getSymbol(&document, test.fixture1, PDFMarkupKind::Count);
        QCOMPARE(circle.shape, PDFMarkupLegendSymbol::Shape::Ellipse);
        QCOMPARE(circle.fillColor.rgb(), QColor(Qt::yellow).rgb());
    }

    QVERIFY(!PDFMarkupLegend::getSymbol(&test.document, PDFObjectReference(), PDFMarkupKind::Count).isValid());
}

void MarkupLegendTest::placeAndUpdate()
{
    const TestDocument test = createTestDocument();
    const QPointF topLeft(800, 760);

    PDFObjectReference legend;
    PDFDocument document = placeLegend(test.document, 0, topLeft, PDFMarkupLegendSettings(), &legend);
    QVERIFY(legend.isValid());

    // Legend is a stamp annotation of the page with its own appearance stream
    const PDFMarkupLegend::LegendAnnotations legends = PDFMarkupLegend::scan(&document);
    QCOMPARE(legends.size(), size_t(1));
    QCOMPARE(legends.front().annotation, legend);
    QCOMPARE(legends.front().pageIndex, PDFInteger(0));
    QVERIFY(PDFMarkupLegend::hasLegends(&document));
    QVERIFY(!PDFMarkupLegend::hasLegends(&test.document));
    QCOMPARE(legends.front().fontSize, PDFMarkupLegend::getDefaultFontSize(QSizeF(1224, 792)));

    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(legend));
    QVERIFY(dictionary);
    PDFDocumentDataLoaderDecorator loader(&document);
    QCOMPARE(loader.readNameFromDictionary(dictionary, "Subtype"), QByteArray("Stamp"));
    QCOMPARE(loader.readNameFromDictionary(dictionary, "Name"), QByteArray(PDFMarkupLegend::STAMP_NAME));
    QCOMPARE(loader.readIntegerFromDictionary(dictionary, "F", 0), PDFInteger(4));

    const PDFMarkupLegendTable table = PDFMarkupLegend::createTable(&document, PDFMarkupsList::collect(&document), PDFMarkupLegendSettings(), 0, PDFMarkupsList::getSheetNames(&document).front());
    QCOMPARE(getContents(document, legend), table.getText());
    QVERIFY(getContents(document, legend).contains("A1\t2"));

    // The rectangle starts at the top left corner and has the size of the table
    const QRectF rect = legends.front().rect;
    const QSizeF size = PDFMarkupLegend::getTableSize(table, legends.front().fontSize);
    QVERIFY(qAbs(rect.left() - topLeft.x()) < 0.01);
    QVERIFY(qAbs(rect.bottom() - topLeft.y()) < 0.01);
    QVERIFY(qAbs(rect.width() - size.width()) < 0.01);
    QVERIFY(qAbs(rect.height() - size.height()) < 0.01);

    // Appearance stream of the fixture is the symbol of the row
    const PDFDictionary* appearance = document.getDictionaryFromObject(dictionary->get("AP"));
    const PDFObject& form = document.getObject(appearance->get("N"));
    QVERIFY(form.isStream());
    const PDFDictionary* resources = document.getDictionaryFromObject(form.getStream()->getDictionary()->get("Resources"));
    const PDFDictionary* xobjects = document.getDictionaryFromObject(resources->get("XObject"));
    QVERIFY(xobjects);
    const PDFMarkupLegendSymbol fixtureSymbol = PDFMarkupLegend::getSymbol(&document, test.fixture1, PDFMarkupKind::Count);
    QCOMPARE(xobjects->get("PDF4QT_S0").getReference(), fixtureSymbol.appearance);
    QVERIFY(getLegendContent(document, legend).contains("/PDF4QT_S0 Do"));

    // Legend is not a markup
    for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&document))
    {
        QVERIFY(item.annotation != legend);
    }

    // Nothing changed, nothing is written
    {
        PDFDocumentBuilder builder(&document);
        QCOMPARE(PDFMarkupLegend::updateLegends(&builder, &document), 0);
    }

    // New fixture - the legend follows the count, the appearance stream is replaced in its object
    const PDFObjectReference formReference = appearance->get("N").getReference();
    {
        PDFDocumentBuilder builder(&document);
        addFixture(builder, test.page, QRectF(500, 600, 10, 10), "A1");
        PDFDocument modified = builder.build();
        PDFDocumentBuilder legendBuilder(&modified);
        QCOMPARE(PDFMarkupLegend::updateLegends(&legendBuilder, &modified), 1);
        document = legendBuilder.build();
    }
    QVERIFY(getContents(document, legend).contains("A1\t3"));
    QVERIFY(getContents(document, legend).contains("Total\t6"));
    {
        const PDFDictionary* updated = document.getDictionaryFromObject(document.getObjectByReference(legend));
        const PDFDictionary* updatedAppearance = document.getDictionaryFromObject(updated->get("AP"));
        QCOMPARE(updatedAppearance->get("N").getReference(), formReference);
    }

    // Moved legend keeps its new place, removed markups leave the legend
    {
        PDFDocumentBuilder builder(&document);
        const QRectF moved = legends.front().rect.translated(-500, -300);
        setEntry(builder, legend, "Rect", PDFObject());
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Rect");
        factory << moved;
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(legend, factory.takeObject());
        builder.removeAnnotation(test.page, test.trench);
        builder.removeAnnotation(test.page, test.trench2);
        PDFDocument modified = builder.build();
        PDFDocumentBuilder legendBuilder(&modified);
        QCOMPARE(PDFMarkupLegend::updateLegends(&legendBuilder, &modified), 1);
        document = legendBuilder.build();

        const PDFMarkupLegend::LegendAnnotation updated = PDFMarkupLegend::findLegend(&document, legend);
        QVERIFY(qAbs(updated.rect.left() - moved.left()) < 0.01);
        QVERIFY(qAbs(updated.rect.bottom() - moved.bottom()) < 0.01);
        QVERIFY(!getContents(document, legend).contains("Trench"));
    }

    // Written and read back
    const PDFDocument readDocument = writeAndRead(document);
    QVERIFY(PDFMarkupLegend::hasLegends(&readDocument));
    QCOMPARE(getContents(readDocument, legend), getContents(document, legend));
}

void MarkupLegendTest::sheetAndDocumentScope()
{
    const TestDocument test = createTestDocument();

    PDFObjectReference sheetLegend;
    PDFDocument document = placeLegend(test.document, 1, QPointF(50, 700), PDFMarkupLegendSettings(), &sheetLegend);

    PDFMarkupLegendSettings documentSettings;
    documentSettings.scope = PDFMarkupLegendScope::Document;
    PDFObjectReference documentLegend;
    document = placeLegend(document, 1, QPointF(400, 700), documentSettings, &documentLegend);

    QVERIFY(getContents(document, sheetLegend).contains("A1\t1"));
    QVERIFY(!getContents(document, sheetLegend).contains("Trench"));
    QVERIFY(getContents(document, documentLegend).startsWith("MARKUP LEGEND - ALL SHEETS"));
    QVERIFY(getContents(document, documentLegend).contains("A1\t3"));
    QVERIFY(getContents(document, documentLegend).contains("Trench\t2\t150 ft"));

    // A fixture removed from the first sheet changes only the legend of all sheets
    PDFDocumentBuilder builder(&document);
    builder.removeAnnotation(test.page, test.fixture1);
    PDFDocument modified = builder.build();
    PDFDocumentBuilder legendBuilder(&modified);
    QCOMPARE(PDFMarkupLegend::updateLegends(&legendBuilder, &modified), 1);
    document = legendBuilder.build();
    QVERIFY(getContents(document, documentLegend).contains("A1\t2"));
    QVERIFY(getContents(document, sheetLegend).contains("A1\t1"));
}

void MarkupLegendTest::copiedToAnotherSheet()
{
    // A legend of the sheet is copied to the other sheet (Copy to Multiple Pages), the
    // copy shares the appearance stream, but it shows the markups of its own sheet
    const TestDocument test = createTestDocument();
    PDFObjectReference legend;
    PDFDocument document = placeLegend(test.document, 0, QPointF(50, 700), PDFMarkupLegendSettings(), &legend);
    const QByteArray content = getLegendContent(document, legend);

    PDFDocumentBuilder copyBuilder(&document);
    const PDFObjectReference copy = PDFAnnotationManipulator::copyAnnotation(&copyBuilder, legend, test.page2);
    document = copyBuilder.build();
    QCOMPARE(getLegendContent(document, copy), content);

    PDFDocumentBuilder legendBuilder(&document);
    QCOMPARE(PDFMarkupLegend::updateLegends(&legendBuilder, &document), 1);
    document = legendBuilder.build();
    QCOMPARE(getLegendContent(document, legend), content);
    QVERIFY(getContents(document, legend).contains("Trench"));
    QVERIFY(!getContents(document, copy).contains("Trench"));
    QVERIFY(getLegendContent(document, copy) != content);
    const QByteArray copyContent = getLegendContent(document, copy);

    // Both legends are up to date now, the next change of a sheet changes only its legend
    PDFDocumentBuilder unchangedBuilder(&document);
    QCOMPARE(PDFMarkupLegend::updateLegends(&unchangedBuilder, &document), 0);
    PDFDocumentBuilder removeBuilder(&document);
    removeBuilder.removeAnnotation(test.page, test.trench);
    document = removeBuilder.build();
    PDFDocumentBuilder nextBuilder(&document);
    QCOMPARE(PDFMarkupLegend::updateLegends(&nextBuilder, &document), 1);
    document = nextBuilder.build();
    QVERIFY(getLegendContent(document, legend) != content);
    QCOMPARE(getLegendContent(document, copy), copyContent);
}

void MarkupLegendTest::rotatedPage()
{
    const TestDocument test = createTestDocument(PageRotation::Rotate90);
    const QPointF topLeft(100, 100);

    PDFObjectReference legend;
    const PDFDocument document = placeLegend(test.document, 0, topLeft, PDFMarkupLegendSettings(), &legend);
    const PDFMarkupLegend::LegendAnnotation annotation = PDFMarkupLegend::findLegend(&document, legend);
    QVERIFY(annotation.annotation.isValid());

    const PDFMarkupLegendTable table = PDFMarkupLegend::createTable(&document, PDFMarkupsList::collect(&document), PDFMarkupLegendSettings(), 0, PDFMarkupsList::getSheetNames(&document).front());
    const QSizeF size = PDFMarkupLegend::getTableSize(table, annotation.fontSize);

    // Upright on the rotated page: width and height are swapped in the page coordinates
    QVERIFY(qAbs(annotation.rect.width() - size.height()) < 0.01);
    QVERIFY(qAbs(annotation.rect.height() - size.width()) < 0.01);
    const QPointF readTopLeft = PDFMarkupLegend::getTopLeft(annotation.rect, PageRotation::Rotate90);
    QVERIFY(qAbs(readTopLeft.x() - topLeft.x()) < 0.01);
    QVERIFY(qAbs(readTopLeft.y() - topLeft.y()) < 0.01);

    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(legend));
    const PDFDictionary* appearance = document.getDictionaryFromObject(dictionary->get("AP"));
    const PDFObject& form = document.getObject(appearance->get("N"));
    PDFDocumentDataLoaderDecorator loader(&document);
    const QTransform matrix = loader.readMatrixFromDictionary(form.getStream()->getDictionary(), "Matrix", QTransform());
    QCOMPARE(matrix, PDFMarkupLegend::getRotationMatrix(PageRotation::Rotate90));

    // Round trip of the corner for all rotations
    for (PageRotation rotation : { PageRotation::None, PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        const QRectF rect = PDFMarkupLegend::getAnnotationRect(QPointF(300, 200), QSizeF(120, 40), rotation);
        const QPointF corner = PDFMarkupLegend::getTopLeft(rect, rotation);
        QVERIFY(qAbs(corner.x() - 300) < 0.01);
        QVERIFY(qAbs(corner.y() - 200) < 0.01);
    }
}

void MarkupLegendTest::customColumns()
{
    const TestDocument test = createTestDocument();

    PDFMarkupColumn labor;
    labor.id = "C1";
    labor.name = "Labor";
    labor.type = PDFMarkupColumnType::Number;
    labor.unit = "hr";
    labor.decimals = 1;
    labor.total = PDFMarkupColumnTotal::Sum;

    PDFMarkupColumn note;
    note.id = "C2";
    note.name = "Note";
    note.type = PDFMarkupColumnType::Text;

    PDFDocumentBuilder builder(&test.document);
    PDFMarkupColumnSet::setColumns(&builder, { labor, note });
    PDFMarkupColumnSet::setValue(&builder, test.fixture1, "C1", "1.5");
    PDFMarkupColumnSet::setValue(&builder, test.fixture2, "C1", "2");
    PDFMarkupColumnSet::setValue(&builder, test.trench, "C1", "4");
    const PDFDocument document = builder.build();

    PDFMarkupLegendSettings settings;
    settings.showLength = false;
    settings.showArea = false;
    settings.columnIds = { "C1", "C2", "missing" };
    const PDFMarkupLegendTable table = PDFMarkupLegend::createTable(&document, PDFMarkupsList::collect(&document), settings, 0, QString());

    QCOMPARE(rowTexts(table), QStringList({ "Markup|Count|Labor|Note",
                                            "A1|2|3.5 hr|",
                                            "Trench|2|4 hr|",
                                            "Paving|1||",
                                            "Total|5|7.5 hr|" }));
    QCOMPARE(table.rightAligned, std::vector<bool>({ false, true, true, false }));
}

void MarkupLegendTest::settingsStoredAndRead()
{
    PDFMarkupLegendSettings settings;
    settings.scope = PDFMarkupLegendScope::Document;
    settings.takeoffOnly = false;
    settings.showKind = true;
    settings.showCount = false;
    settings.showLength = true;
    settings.showArea = false;
    settings.showTotal = false;
    settings.columnIds = { "C1", "C3" };
    settings.title = "SITE TAKEOFF";

    QCOMPARE(PDFMarkupLegendSettings::fromJson(settings.toJson()), settings);
    QCOMPARE(PDFMarkupLegendSettings::fromJson(QJsonObject()), PDFMarkupLegendSettings());

    const TestDocument test = createTestDocument();
    PDFObjectReference legend;
    PDFDocument document = placeLegend(test.document, 0, QPointF(100, 700), settings, &legend);
    document = writeAndRead(document);
    QCOMPARE(PDFMarkupLegend::findLegend(&document, legend).settings, settings);
    QVERIFY(getContents(document, legend).startsWith("SITE TAKEOFF"));

    // New settings replace the old ones as a whole
    PDFMarkupLegendSettings newSettings;
    newSettings.columnIds = { "C2" };
    PDFDocumentBuilder builder(&document);
    QVERIFY(PDFMarkupLegend::setSettings(&builder, &document, legend, newSettings));
    QVERIFY(!PDFMarkupLegend::setSettings(&builder, &document, test.cloud, newSettings));
    document = builder.build();
    QCOMPARE(PDFMarkupLegend::findLegend(&document, legend).settings, newSettings);
    QVERIFY(getContents(document, legend).startsWith("MARKUP LEGEND"));
}

void MarkupLegendTest::drawnTable()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference legend;
    const PDFDocument document = placeLegend(test.document, 0, QPointF(700, 780), PDFMarkupLegendSettings(), &legend);
    const PDFMarkupLegend::LegendAnnotation annotation = PDFMarkupLegend::findLegend(&document, legend);

    // Pixels of the legend: opaque white background, black grid, yellow fixture,
    // blue trench line and green paving. Image is in the page size, y axis down.
    const QImage image = renderPage(document, 0).convertToFormat(QImage::Format_ARGB32);
    const QRect rect = QRectF(annotation.rect.left(), 792 - annotation.rect.bottom(), annotation.rect.width(), annotation.rect.height()).toAlignedRect().adjusted(2, 2, -2, -2);

    int yellow = 0;
    int blue = 0;
    int green = 0;
    int dark = 0;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
    {
        for (int x = rect.left(); x <= rect.right(); ++x)
        {
            const QColor color = QColor::fromRgb(image.pixel(x, y));
            yellow += (color.red() > 200 && color.green() > 200 && color.blue() < 100) ? 1 : 0;
            blue += (color.blue() > 180 && color.red() < 80 && color.green() < 80) ? 1 : 0;
            green += (color.green() > 100 && color.red() < 80 && color.blue() < 80) ? 1 : 0;
            dark += color.lightness() < 60 ? 1 : 0;
        }
    }

    QVERIFY2(yellow > 5, qPrintable(QString::number(yellow)));
    QVERIFY2(blue > 5, qPrintable(QString::number(blue)));
    QVERIFY2(green > 5, qPrintable(QString::number(green)));
    QVERIFY(dark > 50);

    // The drawing under the legend is covered by the white background
    const QRect inner = rect.adjusted(rect.width() / 2, rect.height() / 2, -2, -2);
    QVERIFY(QColor::fromRgb(image.pixel(inner.topLeft())).lightness() > 0);
}

void MarkupLegendTest::filterUpdatesLegends()
{
    const TestDocument test = createTestDocument();
    PDFObjectReference legend;
    const PDFDocument withLegend = placeLegend(test.document, 0, QPointF(700, 780), PDFMarkupLegendSettings(), &legend);

    // A marker added by any tool is listed by the legend in the same modification
    PDFDocumentBuilder builder(&withLegend);
    addFixture(builder, test.page, QRectF(520, 600, 10, 10), "A1");
    const PDFDocument added = builder.build();

    PDFDocument result;
    QVERIFY(pdfviewer::PDFMarkupLayersController::applyLayerAndCaptions(&withLegend, &added, PDFObjectReference(), result));
    QVERIFY(getContents(result, legend).contains("A1\t3"));

    // Without a change of the markups nothing is changed
    PDFDocument unchanged;
    QVERIFY(!pdfviewer::PDFMarkupLayersController::applyLayerAndCaptions(&result, &result, PDFObjectReference(), unchanged));
}

void MarkupLegendTest::dialog()
{
    PDFMarkupColumn labor;
    labor.id = "C1";
    labor.name = "Labor";
    labor.unit = "hr";
    PDFMarkupColumn depth;
    depth.id = "C2";
    depth.name = "Depth";

    PDFMarkupLegendSettings settings;
    settings.scope = PDFMarkupLegendScope::Document;
    settings.columnIds = { "C2" };
    settings.title = "TAKEOFF";

    pdfviewer::PDFMarkupLegendDialog dialog({ labor, depth }, settings, true, nullptr);
    QCOMPARE(dialog.getSettings(), settings);

    QListWidget* columns = dialog.findChild<QListWidget*>("columnsListWidget");
    QVERIFY(columns);
    QCOMPARE(columns->count(), 2);
    QCOMPARE(columns->item(0)->text(), QString("Labor (hr)"));
    QCOMPARE(columns->item(1)->checkState(), Qt::Checked);
    columns->item(0)->setCheckState(Qt::Checked);
    columns->item(1)->setCheckState(Qt::Unchecked);

    dialog.findChild<QComboBox*>("scopeComboBox")->setCurrentIndex(0);
    dialog.findChild<QCheckBox*>("takeoffOnlyCheckBox")->setChecked(false);
    dialog.findChild<QCheckBox*>("kindCheckBox")->setChecked(true);
    dialog.findChild<QCheckBox*>("areaCheckBox")->setChecked(false);
    dialog.findChild<QCheckBox*>("totalCheckBox")->setChecked(false);
    dialog.findChild<QLineEdit*>("titleEdit")->setText("  ");

    const PDFMarkupLegendSettings edited = dialog.getSettings();
    QCOMPARE(edited.scope, PDFMarkupLegendScope::Sheet);
    QVERIFY(!edited.takeoffOnly);
    QVERIFY(edited.showKind);
    QVERIFY(edited.showCount);
    QVERIFY(edited.showLength);
    QVERIFY(!edited.showArea);
    QVERIFY(!edited.showTotal);
    QCOMPARE(edited.columnIds, QStringList({ "C1" }));
    QVERIFY(edited.title.isEmpty());

    // Remembered settings of the new legends (without the title)
    pdfviewer::PDFMarkupLegendDialog::saveSettings(settings);
    PDFMarkupLegendSettings expected = settings;
    expected.title.clear();
    QCOMPARE(pdfviewer::PDFMarkupLegendDialog::loadSettings(), expected);

    // Without the custom columns the list is hidden
    pdfviewer::PDFMarkupLegendDialog emptyDialog({ }, PDFMarkupLegendSettings(), false, nullptr);
    QVERIFY(emptyDialog.findChild<QListWidget*>("columnsListWidget")->isHidden());
    QCOMPARE(emptyDialog.getSettings(), PDFMarkupLegendSettings());
}

void MarkupLegendTest::editorWindow()
{
    const TestDocument test = createTestDocument();
    const QString fileName = m_temporaryDirectory.filePath("legend.pdf");
    {
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(fileName, &test.document, false));
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Action of the ribbon: Measure > Measurements > Legend
    QAction* action = window.findChild<QAction*>("actionMarkupLegend");
    QVERIFY(action);
    QVERIFY(!action->icon().isNull());
    if (window.getRibbon())
    {
        pdfviewer::PDFRibbonPage* measurePage = window.getRibbon()->getPage("measure");
        QVERIFY(measurePage);
        pdfviewer::PDFRibbonGroup* resultsGroup = measurePage->findGroup("results");
        QVERIFY(resultsGroup);
        bool isInGroup = false;
        for (pdfviewer::PDFRibbonButton* button : resultsGroup->findChildren<pdfviewer::PDFRibbonButton*>())
        {
            isInGroup = isInGroup || button->getAction() == action;
        }
        QVERIFY(isInGroup);
    }

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);

    pdfviewer::PDFMarkupLegendController* legendController = window.findChild<pdfviewer::PDFMarkupLegendController*>();
    QVERIFY(legendController);

    // Placing tool is active until the click
    PDFMarkupLegendSettings settings;
    settings.scope = PDFMarkupLegendScope::Document;
    legendController->startPlacing(settings);
    QVERIFY(legendController->isPlacing());
    const PDFObjectReference legend = legendController->placeLegendAt(0, QPointF(700, 780));
    controller->getToolManager()->setActiveTool(nullptr);
    QVERIFY(!legendController->isPlacing());
    QVERIFY(legend.isValid());
    QVERIFY(getContents(*controller->getDocument(), legend).contains("A1\t3"));

    // A marker added in the editor updates the legend in the same step of the undo
    {
        const PDFDocument* document = controller->getDocument();
        PDFDocumentBuilder builder(document);
        addFixture(builder, test.page, QRectF(520, 600, 10, 10), "A1");
        PDFDocumentPointer pointer(new PDFDocument(builder.build()));
        controller->onDocumentModified(PDFModifiedDocument(std::move(pointer), controller->getOptionalContentActivity(), PDFModifiedDocument::Annotation));
    }
    QVERIFY(getContents(*controller->getDocument(), legend).contains("A1\t4"));

    QAction* undoAction = window.findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    QVERIFY(undoAction->isEnabled());
    undoAction->trigger();
    QVERIFY(getContents(*controller->getDocument(), legend).contains("A1\t3"));

    // Context menu of the legend has its settings
    QMenu menu;
    legendController->fillContextMenu(&menu, { legend });
    QVERIFY(menu.findChild<QAction*>("contextLegendSettingsAction") || std::any_of(menu.actions().cbegin(), menu.actions().cend(), [](QAction* item) { return item->objectName() == "contextLegendSettingsAction"; }));
    QMenu otherMenu;
    legendController->fillContextMenu(&otherMenu, { test.cloud });
    QVERIFY(otherMenu.actions().isEmpty());

    PDFMarkupLegendSettings newSettings;
    newSettings.title = "MY LEGEND";
    legendController->applyLegendSettings(legend, newSettings);
    QVERIFY(getContents(*controller->getDocument(), legend).startsWith("MY LEGEND"));
    QVERIFY(getContents(*controller->getDocument(), legend).contains("A1\t2"));
}

QTEST_MAIN(MarkupLegendTest)

#include "tst_markuplegendtest.moc"
