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

#include "fixturecount.h"
#include "fixturesimilarsearch.h"
#include "fixturesymbolfinder.h"
#include "fixtureblockfinder.h"
#include "fixturetag.h"

#include "pdfaction.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfoptionalcontent.h"
#include "pdfoutline.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdfutils.h"

#include <QtTest>
#include <QBuffer>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QRandomGenerator>
#include <QSignalSpy>

using namespace pdf;
using namespace pdfplugin;

class FixtureCountTest : public QObject
{
    Q_OBJECT

private slots:
    void scanEmptyDocument();
    void createAndCountMarkers();
    void markersOfAllShapes();
    void markerProperties();
    void findMarker();
    void removeMarker();
    void changeMarkerType();
    void ignoresOrdinaryAnnotations();
    void savedAndReopened();
    void sheetNamesFromBookmarks();
    void tableAndCsv();
    void countsInSpaces();
    void csvEscaping();
    void defaultTypesDiffer();
    void shapePolygons();
    void changeMarkerTypeInPlace();
    void sheetNamesFromPageLabels();
    void csvFormulaInjection();
    void csvSeparatorOfLocale();
    void findSimilarSymbols();
    void findSimilarSymbolsWithoutRotations();
    void findSimilarSymbolsEmptySample();
    void findSimilarSymbolsAnyAngle();
    void findSymmetricSymbols();
    void findSymbolsByInkColor();
    void precompiledPageWithoutImagesAndText();
    void removeLargePaths();
    void removePathsOfOtherColors();
    void findOnPageRotatedAndMirrored();
    void findOnPageCrossedByLines();
    void findOnPageRejectsOtherSymbols();
    void findOnPageWithoutMirrors();
    void findOnPageSampleCrossedByLine();
    void findOnPageDoubleHeadsNotSingle();
    void findOnPageDoubleHeadWithCoveredHead();
    void findOnPageSampleWithForeignMark_data();
    void findOnPageSampleWithForeignMark();
    void findOnPageKeepsMarksOfSymbol();
    void vectorPaths();
    void blockFinder();
    void blockFinderOtherSymbols();
    void blockFinderReplacedLines();
    void blockFinderSimpleSymbols();
    void blockFinderSampleRectangle();
    void blockFinderDrawnInOtherWay();
    void blockFinderDrawnPart();
    void findOnPageBlocksOnDenseLines();
    void findOnPageLookAlikeWithoutLines();
    void findOnPageScannedSheet();
    void vectorShapes();
    void findLargeSample();
    void preparedSampleSameAsSinglePage();
    void similarSearchAllSheets();
    void similarSearchCancelled();
    void similarSearchInWorkerThread();
    void tinySampleOnDenseSheet();
    void fixtureTags();
    void similarSearchSameTag();
    void similarSearchUntaggedSampleFirst();
    void countedSymbols();
    void typesOfOtherTabs();
    void realDocumentBenchmark();

private:
    static FixtureType type(const QString& name, FixtureMarkerShape shape = FixtureMarkerShape::Circle, QColor color = Qt::red, const QString& description = QString());
    static QByteArray write(const PDFDocument& document);
    static void drawFixtureSymbol(QPainter& painter, QPointF center, qreal angle);
    static void drawOtherSymbol(QPainter& painter, QPointF center);
    static QImage createSheetImage();
    static int countMatchesNear(const std::vector<FixtureSymbolFinder::Match>& matches, const std::vector<QPointF>& points, qreal tolerance);
    static std::vector<QPointF> getFixturePositions(bool rotated);
    static void addPoleSymbol(pdf::PDFPrecompiledPage& page, QPointF center, qreal angle, qreal scale = 1.0, bool mirrored = false);
    static void addHeadSymbol(pdf::PDFPrecompiledPage& page, QPointF pole, qreal angle);
    static void addCross(pdf::PDFPrecompiledPage& page, QPointF center);
    static void addCircle(pdf::PDFPrecompiledPage& page, QPointF center, qreal radius);
    static void addLine(pdf::PDFPrecompiledPage& page, const std::vector<QPointF>& points, QColor color, qreal width, bool asSegments);
    static void addBlockSymbol(pdf::PDFPrecompiledPage& page, QPointF center, qreal angle, const std::vector<qreal>& heads, bool pole, bool mirrored = false, qreal switchHeight = 1.2);
    static void addDenseLines(pdf::PDFPrecompiledPage& page, const QRectF& rect);
    static std::vector<FixtureSymbolFinder::Match> findOnPage(const pdf::PDFPrecompiledPage& compiledPage, QRectF sampleRect, const FixtureSymbolFinder::Settings& settings = FixtureSymbolFinder::Settings());
    static PDFDocument modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function);

    /// Plan set of three sheets 1224 x 792 pt drawn by QPdfWriter: the first two sheets
    /// have the same fixtures (\ref getSetFixturePositions), the third sheet only
    /// other symbols (downlights are on all sheets)
    static std::shared_ptr<const PDFDocument> createPlanSet();
    static std::vector<QPointF> getSetFixturePositions(int pageIndex);
    static FixtureSimilarSearch::Job createSetJob(const std::shared_ptr<const PDFDocument>& document);

    /// Sheet 1224 x 792 pt with dots of two fixture types told apart only by their
    /// tags A and B (with light levels of a smaller font over the tags), one dot A
    /// is partially covered by a short bar
    static std::shared_ptr<const PDFDocument> createTaggedSheet(bool withUntaggedDot = false);
    static std::vector<QPointF> getTaggedPositions(QChar tag);
    static QPointF getCoveredTaggedPosition() { return QPointF(1000, 600); }
    static QPointF getUntaggedPosition() { return QPointF(1050, 400); }
};

/// Cancellation of a test
class FixtureCountTestOperationControl : public pdf::PDFOperationControl
{
public:
    virtual bool isOperationCancelled() const override { return cancelled; }
    bool cancelled = false;
};

FixtureType FixtureCountTest::type(const QString& name, FixtureMarkerShape shape, QColor color, const QString& description)
{
    FixtureType result;
    result.name = name;
    result.shape = shape;
    result.color = color;
    result.description = description;
    return result;
}

QByteArray FixtureCountTest::write(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    writer.write(&buffer, &document);
    buffer.close();
    return buffer.data();
}

PDFDocument FixtureCountTest::modify(const PDFDocument& document, const std::function<void(PDFDocumentBuilder*)>& function)
{
    PDFDocumentModifier modifier(&document);
    function(modifier.getBuilder());
    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return document;
    }
    return *modifier.getDocument();
}

void FixtureCountTest::scanEmptyDocument()
{
    FixtureCountData data = FixtureCountData::scan(nullptr);
    QVERIFY(data.getMarkers().empty());
    QCOMPARE(data.getTotalCount(), 0);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 612, 792));
    PDFDocument document = builder.build();
    data = FixtureCountData::scan(&document);
    QVERIFY(data.getMarkers().empty());
    QVERIFY(data.getTypes().empty());
    QCOMPARE(data.getCount("A1"), 0);
    QVERIFY(data.getPagesWithMarkers().empty());
}

void FixtureCountTest::createAndCountMarkers()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    builder.appendPage(QRectF(0, 0, 2592, 1728));

    const FixtureType a1 = type("A1", FixtureMarkerShape::Circle, Qt::red, "2x4 LED troffer");
    const FixtureType b2 = type("B2", FixtureMarkerShape::Square, Qt::blue, "Downlight");

    for (int i = 0; i < 5; ++i)
    {
        FixtureCountEditor::createMarker(&builder, page1, QPointF(100 + 50 * i, 100), 12.0, a1);
    }
    for (int i = 0; i < 3; ++i)
    {
        FixtureCountEditor::createMarker(&builder, page1, QPointF(100 + 50 * i, 300), 12.0, b2);
    }
    for (int i = 0; i < 2; ++i)
    {
        FixtureCountEditor::createMarker(&builder, page2, QPointF(100 + 50 * i, 300), 12.0, a1);
    }

    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);

    QCOMPARE(data.getMarkers().size(), size_t(10));
    QCOMPARE(data.getCount("A1"), 7);
    QCOMPARE(data.getCount("A1", 0), 5);
    QCOMPARE(data.getCount("A1", 1), 2);
    QCOMPARE(data.getCount("A1", 2), 0);
    QCOMPARE(data.getCount("B2"), 3);
    QCOMPARE(data.getCount("B2", 0), 3);
    QCOMPARE(data.getCount("B2", 1), 0);
    QCOMPARE(data.getCount("C3"), 0);
    QCOMPARE(data.getTotalCount(), 10);
    QCOMPARE(data.getTotalCount(0), 8);
    QCOMPARE(data.getTotalCount(1), 2);
    QCOMPARE(data.getTotalCount(2), 0);
    QCOMPARE(data.getPagesWithMarkers(), (std::vector<PDFInteger>{ 0, 1 }));
    QCOMPARE(data.getMarkersOfType("B2").size(), size_t(3));

    // Types in the order of the first use, with their properties
    QCOMPARE(data.getTypes().size(), size_t(2));
    QCOMPARE(data.getTypes()[0].name, QString("A1"));
    QCOMPARE(data.getTypes()[0].description, QString("2x4 LED troffer"));
    QCOMPARE(data.getTypes()[0].shape, FixtureMarkerShape::Circle);
    QCOMPARE(data.getTypes()[0].color, QColor(Qt::red));
    QCOMPARE(data.getTypes()[1].name, QString("B2"));
    QCOMPARE(data.getTypes()[1].shape, FixtureMarkerShape::Square);
    QCOMPARE(data.getTypes()[1].color, QColor(Qt::blue));
}

void FixtureCountTest::markersOfAllShapes()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));

    for (int i = 0; i < int(FixtureMarkerShape::LastShape); ++i)
    {
        const FixtureMarkerShape shape = FixtureMarkerShape(i);
        const PDFObjectReference annotation = FixtureCountEditor::createMarker(&builder, page, QPointF(100 + 100 * i, 100), 20.0, type(QString("S%1").arg(i), shape));
        QVERIFY(annotation.isValid());
    }

    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);
    QCOMPARE(data.getTypes().size(), size_t(FixtureMarkerShape::LastShape));

    for (int i = 0; i < int(FixtureMarkerShape::LastShape); ++i)
    {
        QCOMPARE(data.getTypes()[i].shape, FixtureMarkerShape(i));

        // Center of the marker is the clicked point for all shapes
        const FixtureMarker& marker = data.getMarkers()[i];
        QVERIFY(qAbs(marker.getCenter().x() - (100 + 100 * i)) < 1.0);
        QVERIFY(qAbs(marker.getCenter().y() - 100) < 1.0);
        QVERIFY(marker.rect.width() >= 19.0);
    }

    PDFDocumentDataLoaderDecorator loader(&document);
    const std::vector<QByteArray> expectedSubtypes = { "Circle", "Square", "Polygon", "Polygon" };
    for (int i = 0; i < int(FixtureMarkerShape::LastShape); ++i)
    {
        const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(data.getMarkers()[i].annotation));
        QCOMPARE(loader.readNameFromDictionary(dictionary, "Subtype"), expectedSubtypes[i]);
    }
}

void FixtureCountTest::markerProperties()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference annotation = FixtureCountEditor::createMarker(&builder, page, QPointF(200, 200), 12.0, type("A1", FixtureMarkerShape::Circle, QColor(0, 128, 255), "Troffer"));
    const PDFDocument document = builder.build();

    PDFDocumentDataLoaderDecorator loader(&document);
    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotation));
    QVERIFY(dictionary);

    // Other viewers show the type in the markup list
    QCOMPARE(loader.readTextStringFromDictionary(dictionary, "Subj", QString()), QString("Fixture A1"));
    QCOMPARE(loader.readTextStringFromDictionary(dictionary, "Contents", QString()), QString("A1 - Troffer"));
    QCOMPARE(loader.readTextStringFromDictionary(dictionary, FixtureCountData::FIXTURE_TYPE_KEY, QString()), QString("A1"));
    QCOMPARE(loader.readNameFromDictionary(dictionary, FixtureCountData::FIXTURE_SHAPE_KEY), QByteArray("Circle"));

    // Transparent interior, so the symbol under the marker stays visible
    QCOMPARE(loader.readNumberFromDictionary(dictionary, "ca", 1.0), FixtureCountEditor::FILL_OPACITY);

    // Appearance stream is created, so other viewers display the marker
    QVERIFY(dictionary->hasKey("AP"));

    // Marker is in the annotations of the page
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().front(), annotation);
}

void FixtureCountTest::findMarker()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.appendPage(QRectF(0, 0, 612, 792));
    FixtureCountEditor::createMarker(&builder, page1, QPointF(100, 100), 10.0, type("A1"));
    FixtureCountEditor::createMarker(&builder, page1, QPointF(108, 100), 10.0, type("B2"));
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);

    const FixtureMarker* marker = data.findMarker(0, QPointF(100, 100), 0.0);
    QVERIFY(marker);
    QCOMPARE(marker->typeName, QString("A1"));

    // Overlapping markers - the nearest center wins
    marker = data.findMarker(0, QPointF(106, 100), 0.0);
    QVERIFY(marker);
    QCOMPARE(marker->typeName, QString("B2"));

    QVERIFY(!data.findMarker(0, QPointF(300, 300), 0.0));
    QVERIFY(!data.findMarker(1, QPointF(100, 100), 0.0));
    QVERIFY(!data.findMarker(0, QPointF(100, 112), 0.0));
    QVERIFY(data.findMarker(0, QPointF(100, 112), 10.0));
}

void FixtureCountTest::removeMarker()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    FixtureCountEditor::createMarker(&builder, page, QPointF(100, 100), 10.0, type("A1"));
    FixtureCountEditor::createMarker(&builder, page, QPointF(200, 100), 10.0, type("A1"));
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);
    QCOMPARE(data.getCount("A1"), 2);

    const FixtureMarker marker = *data.findMarker(0, QPointF(200, 100), 0.0);
    const PDFDocument modified = modify(document, [&](PDFDocumentBuilder* builder) { QVERIFY(FixtureCountEditor::removeMarker(builder, &document, marker)); });
    const FixtureCountData modifiedData = FixtureCountData::scan(&modified);
    QCOMPARE(modifiedData.getCount("A1"), 1);
    QVERIFY(modifiedData.findMarker(0, QPointF(100, 100), 0.0));
    QVERIFY(!modifiedData.findMarker(0, QPointF(200, 100), 0.0));

    // Original document is not changed (the undo returns to it)
    QCOMPARE(FixtureCountData::scan(&document).getCount("A1"), 2);

    FixtureMarker invalidMarker = marker;
    invalidMarker.pageIndex = 5;
    PDFDocumentModifier modifier(&document);
    QVERIFY(!FixtureCountEditor::removeMarker(modifier.getBuilder(), &document, invalidMarker));
}

void FixtureCountTest::changeMarkerType()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    FixtureCountEditor::createMarker(&builder, page, QPointF(100, 100), 16.0, type("A1"));
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);
    const FixtureMarker marker = data.getMarkers().front();

    const FixtureType b2 = type("B2", FixtureMarkerShape::Triangle, Qt::green, "Wall pack");
    PDFDocument modified = document;

    // Repeated change must keep the position and the size of the marker
    for (int i = 0; i < 3; ++i)
    {
        const FixtureCountData currentData = FixtureCountData::scan(&modified);
        const FixtureMarker currentMarker = currentData.getMarkers().front();
        modified = modify(modified, [&](PDFDocumentBuilder* builder) { QVERIFY(FixtureCountEditor::changeMarkerType(builder, &modified, currentMarker, i % 2 ? type("A1") : b2)); });
    }

    const FixtureCountData modifiedData = FixtureCountData::scan(&modified);
    QCOMPARE(modifiedData.getMarkers().size(), size_t(1));
    QCOMPARE(modifiedData.getCount("A1"), 0);
    QCOMPARE(modifiedData.getCount("B2"), 1);
    QCOMPARE(modifiedData.getTypes().front().shape, FixtureMarkerShape::Triangle);
    QCOMPARE(modifiedData.getTypes().front().description, QString("Wall pack"));

    const FixtureMarker& changedMarker = modifiedData.getMarkers().front();
    QVERIFY(qAbs(changedMarker.getCenter().x() - marker.getCenter().x()) < 0.5);
    QVERIFY(qAbs(changedMarker.getCenter().y() - marker.getCenter().y()) < 0.5);
    QVERIFY(qAbs(changedMarker.rect.width() - marker.rect.width()) < 2.5);
    QCOMPARE(changedMarker.size, 16.0);
    QCOMPARE(modified.getCatalog()->getPage(0)->getAnnotations().size(), size_t(1));
}

void FixtureCountTest::ignoresOrdinaryAnnotations()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.createAnnotationCircle(page, QRectF(10, 10, 20, 20), 1.0, Qt::red, Qt::red, "Author", "Subject", "Contents");
    builder.createAnnotationSquare(page, QRectF(50, 10, 20, 20), 1.0, Qt::red, Qt::red, "Author", "Subject", "Contents");
    FixtureCountEditor::createMarker(&builder, page, QPointF(100, 100), 10.0, type("A1"));
    const PDFDocument document = builder.build();

    const FixtureCountData data = FixtureCountData::scan(&document);
    QCOMPARE(data.getMarkers().size(), size_t(1));
    QCOMPARE(data.getTotalCount(), 1);
}

void FixtureCountTest::savedAndReopened()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    FixtureCountEditor::createMarker(&builder, page, QPointF(100, 100), 10.0, type("A1", FixtureMarkerShape::Diamond, QColor(255, 0, 255), "Pendant ž"));
    FixtureCountEditor::createMarker(&builder, page, QPointF(200, 100), 10.0, type("A1", FixtureMarkerShape::Diamond, QColor(255, 0, 255), "Pendant ž"));
    FixtureCountEditor::createMarker(&builder, page, QPointF(300, 100), 10.0, type("EX-1", FixtureMarkerShape::Square, Qt::green));
    const PDFDocument document = builder.build();

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument reopened = reader.readFromBuffer(write(document));
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    const FixtureCountData data = FixtureCountData::scan(&reopened);
    QCOMPARE(data.getCount("A1"), 2);
    QCOMPARE(data.getCount("EX-1"), 1);
    QCOMPARE(data.getTypes()[0].description, QString("Pendant ž"));
    QCOMPARE(data.getTypes()[0].shape, FixtureMarkerShape::Diamond);
    QCOMPARE(data.getTypes()[0].color, QColor(255, 0, 255));
}

void FixtureCountTest::sheetNamesFromBookmarks()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference page3 = builder.appendPage(QRectF(0, 0, 612, 792));

    PDFOutlineItem root;
    QSharedPointer<PDFOutlineItem> electrical(new PDFOutlineItem());
    electrical->setTitle("Electrical");

    QSharedPointer<PDFOutlineItem> sheet1(new PDFOutlineItem());
    sheet1->setTitle("E-101  Lighting Plan - Level 1");
    sheet1->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page1), PDFDestination())));

    QSharedPointer<PDFOutlineItem> sheet3(new PDFOutlineItem());
    sheet3->setTitle("E-102 Lighting Plan - Level 2");
    sheet3->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page3), PDFDestination())));

    // Second bookmark of the same page does not replace the first one
    QSharedPointer<PDFOutlineItem> detail(new PDFOutlineItem());
    detail->setTitle("Detail 3");
    detail->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page3), PDFDestination())));

    electrical->addChild(sheet1);
    electrical->addChild(sheet3);
    electrical->addChild(detail);
    root.addChild(electrical);
    builder.setOutline(&root);

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromBuffer(write(builder.build()));
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    const QStringList names = FixtureCountReport::getSheetNames(&document);
    QCOMPARE(names, (QStringList{ "E-101 Lighting Plan - Level 1", "Page 2", "E-102 Lighting Plan - Level 2" }));
    QVERIFY(FixtureCountReport::getSheetNames(nullptr).isEmpty());
}

void FixtureCountTest::countsInSpaces()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 2592, 1728));

    const FixtureType a1 = type("A1", FixtureMarkerShape::Circle, Qt::red, "Pole light");
    const FixtureType b2 = type("B2", FixtureMarkerShape::Square, Qt::blue, "Wall pack");

    // Lot 2 on both sheets, Lot 10 with a building inside of it on sheet 1
    PDFSpaces::createSpace(&builder, page1, QPolygonF(QRectF(0, 0, 1000, 1000)), "Lot 10", Qt::blue, QString());
    PDFSpaces::createSpace(&builder, page1, QPolygonF(QRectF(400, 400, 200, 200)), "Building", Qt::red, QString());
    PDFSpaces::createSpace(&builder, page1, QPolygonF(QRectF(1000, 0, 1000, 1000)), "Lot 2", Qt::green, QString());
    PDFSpaces::createSpace(&builder, page2, QPolygonF(QRectF(0, 0, 1000, 1000)), "Lot 2", Qt::green, QString());

    FixtureCountEditor::createMarker(&builder, page1, QPointF(100, 100), 12.0, a1);
    FixtureCountEditor::createMarker(&builder, page1, QPointF(200, 100), 12.0, a1);
    FixtureCountEditor::createMarker(&builder, page1, QPointF(500, 500), 12.0, b2);
    FixtureCountEditor::createMarker(&builder, page1, QPointF(1500, 500), 12.0, a1);
    FixtureCountEditor::createMarker(&builder, page2, QPointF(500, 500), 12.0, a1);
    FixtureCountEditor::createMarker(&builder, page2, QPointF(500, 1500), 12.0, b2);

    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);

    // Spaces are not markers
    QCOMPARE(data.getMarkers().size(), size_t(6));
    QCOMPARE(data.getSpaces().size(), size_t(4));
    QCOMPARE(data.getSpaceNames(), QStringList({ "Building", "Lot 2", "Lot 10" }));
    QVERIFY(data.hasMarkersInSpaces());

    QCOMPARE(data.getSpaceCount("A1", "Lot 10"), 2);
    QCOMPARE(data.getSpaceCount("B2", "Lot 10"), 0);
    QCOMPARE(data.getSpaceCount("B2", "Building"), 1);
    QCOMPARE(data.getSpaceCount("A1", "Lot 2"), 2);
    QCOMPARE(data.getSpaceCount(QString(), "Lot 2"), 2);
    QCOMPARE(data.getSpaceCount("B2", QString()), 1);
    QCOMPARE(data.getSpaceCount(QString(), QString()), 1);

    // Table: types, one column for each space and the markers outside of all spaces
    const std::vector<QStringList> table = FixtureCountReport::createSpaceTable({ a1, b2 }, data);
    QCOMPARE(table.size(), size_t(4));
    QCOMPARE(table[0], QStringList({ "Type", "Description", "Building", "Lot 2", "Lot 10", PDFSpaces::getNoSpaceText(), "Total" }));
    QCOMPARE(table[1], QStringList({ "A1", "Pole light", "0", "2", "2", "0", "4" }));
    QCOMPARE(table[2], QStringList({ "B2", "Wall pack", "1", "0", "0", "1", "2" }));
    QCOMPARE(table[3], QStringList({ "Total", "", "1", "2", "2", "1", "6" }));

    // Without spaces there is no table
    PDFDocumentBuilder plainBuilder;
    const PDFObjectReference plainPage = plainBuilder.appendPage(QRectF(0, 0, 100, 100));
    FixtureCountEditor::createMarker(&plainBuilder, plainPage, QPointF(50, 50), 12.0, a1);
    const PDFDocument plainDocument = plainBuilder.build();
    const FixtureCountData plainData = FixtureCountData::scan(&plainDocument);
    QVERIFY(!plainData.hasMarkersInSpaces());
    QVERIFY(FixtureCountReport::createSpaceTable({ a1 }, plainData).empty());
}

void FixtureCountTest::tableAndCsv()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference page3 = builder.appendPage(QRectF(0, 0, 612, 792));
    const FixtureType a1 = type("A1", FixtureMarkerShape::Circle, Qt::red, "2x4 troffer");
    const FixtureType b2 = type("B2", FixtureMarkerShape::Square, Qt::blue, "Downlight, 6\"");
    const FixtureType c3 = type("C3", FixtureMarkerShape::Diamond, Qt::green, "Unused");

    FixtureCountEditor::createMarker(&builder, page1, QPointF(100, 100), 10.0, a1);
    FixtureCountEditor::createMarker(&builder, page1, QPointF(200, 100), 10.0, a1);
    FixtureCountEditor::createMarker(&builder, page3, QPointF(100, 100), 10.0, a1);
    FixtureCountEditor::createMarker(&builder, page3, QPointF(200, 100), 10.0, b2);
    FixtureCountEditor::createMarker(&builder, page3, QPointF(300, 100), 10.0, type("D4"));
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);
    const QStringList sheetNames = { "E-101", "E-102", "E-103" };

    // Type C3 without markers is listed, type D4, which is only in the document, too.
    // Page without markers has no column.
    const std::vector<QStringList> table = FixtureCountReport::createTable({ a1, b2, c3 }, data, sheetNames);
    QCOMPARE(table.size(), size_t(6));
    QCOMPARE(table[0], (QStringList{ "Type", "Description", "E-101", "E-103", "Total" }));
    QCOMPARE(table[1], (QStringList{ "A1", "2x4 troffer", "2", "1", "3" }));
    QCOMPARE(table[2], (QStringList{ "B2", "Downlight, 6\"", "0", "1", "1" }));
    QCOMPARE(table[3], (QStringList{ "C3", "Unused", "0", "0", "0" }));
    QCOMPARE(table[4], (QStringList{ "D4", "", "0", "1", "1" }));
    QCOMPARE(table[5], (QStringList{ "Total", "", "2", "3", "5" }));

    const QString csv = FixtureCountReport::createCsv(table);
    const QStringList lines = csv.split("\r\n", Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), 6);
    QCOMPARE(lines[0], QString("Type,Description,E-101,E-103,Total"));
    QCOMPARE(lines[2], QString("B2,\"Downlight, 6\"\"\",0,1,1"));
    QCOMPARE(lines[5], QString("Total,,2,3,5"));
}

void FixtureCountTest::csvEscaping()
{
    QCOMPARE(FixtureCountReport::escapeCsvField("A1"), QString("A1"));
    QCOMPARE(FixtureCountReport::escapeCsvField("a,b"), QString("\"a,b\""));
    QCOMPARE(FixtureCountReport::escapeCsvField("6\" can"), QString("\"6\"\" can\""));
    QCOMPARE(FixtureCountReport::escapeCsvField("line\nbreak"), QString("\"line\nbreak\""));
    QCOMPARE(FixtureCountReport::escapeCsvField(" padded"), QString("\" padded\""));
    QCOMPARE(FixtureCountReport::escapeCsvField(QString()), QString());
}

void FixtureCountTest::defaultTypesDiffer()
{
    // Consecutive default types must be distinguishable by the color or the shape
    for (int i = 0; i < 40; ++i)
    {
        const FixtureType first = FixtureType::createDefaultType(i);
        QVERIFY(first.isValid());
        QVERIFY(first.color.isValid());

        for (int j = i + 1; j < 40; ++j)
        {
            const FixtureType second = FixtureType::createDefaultType(j);
            QVERIFY(first.name != second.name);
            QVERIFY2(first.color != second.color || first.shape != second.shape, qPrintable(QString("%1 %2").arg(i).arg(j)));
        }
    }

    for (int i = 0; i < int(FixtureMarkerShape::LastShape); ++i)
    {
        const FixtureMarkerShape shape = FixtureMarkerShape(i);
        QCOMPARE(FixtureType::getShapeFromKey(FixtureType::getShapeKey(shape)), shape);
        QVERIFY(!FixtureType::getShapeName(shape).isEmpty());
    }
    QCOMPARE(FixtureType::getShapeFromKey("Unknown"), FixtureMarkerShape::Circle);
}

void FixtureCountTest::shapePolygons()
{
    const QRectF rect(10, 20, 30, 30);
    for (int i = 0; i < int(FixtureMarkerShape::LastShape); ++i)
    {
        const QPolygonF polygon = FixtureType::getShapePolygon(FixtureMarkerShape(i), rect);
        QVERIFY(polygon.size() >= 3);

        // All shapes fill the rectangle
        const QRectF boundingRect = polygon.boundingRect();
        QVERIFY(qAbs(boundingRect.left() - rect.left()) < 0.01);
        QVERIFY(qAbs(boundingRect.right() - rect.right()) < 0.01);
        QVERIFY(qAbs(boundingRect.top() - rect.top()) < 0.01);
        QVERIFY(qAbs(boundingRect.bottom() - rect.bottom()) < 0.01);
    }

    // Triangle points up on the page (y axis of the page goes up)
    const QPolygonF triangle = FixtureType::getShapePolygon(FixtureMarkerShape::Triangle, rect);
    QCOMPARE(triangle.size(), 3);
    QCOMPARE(triangle[2], QPointF(25, 50));

    // On a page rotated by 90 degrees clockwise (/Rotate 90) the screen up is the page -x, so
    // the triangle points to -x and is upright on the screen, by 270 degrees to +x
    const QPolygonF rotated90 = FixtureType::getShapePolygon(FixtureMarkerShape::Triangle, rect, 90);
    QVERIFY(qAbs(rotated90[2].x() - 10.0) < 0.01 && qAbs(rotated90[2].y() - 35.0) < 0.01);
    const QPolygonF rotated270 = FixtureType::getShapePolygon(FixtureMarkerShape::Triangle, rect, -90);
    QVERIFY(qAbs(rotated270[2].x() - 40.0) < 0.01 && qAbs(rotated270[2].y() - 35.0) < 0.01);
    const QPolygonF rotated180 = FixtureType::getShapePolygon(FixtureMarkerShape::Triangle, rect, 180);
    QVERIFY(qAbs(rotated180[2].x() - 25.0) < 0.01 && qAbs(rotated180[2].y() - 20.0) < 0.01);

    // A marker created on a rotated page is upright on the screen too
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 400, 300));
    builder.setPageRotation(page, PageRotation::Rotate90);
    FixtureType type;
    type.name = "T";
    type.shape = FixtureMarkerShape::Triangle;
    PDFDocument document = builder.build();
    QCOMPARE(FixtureCountEditor::getPageRotation(&document, 0), 90);
    QCOMPARE(FixtureCountEditor::getPageRotation(&document, 1), 0);
    PDFDocumentBuilder markerBuilder(&document);
    const PDFObjectReference marker = FixtureCountEditor::createMarker(&markerBuilder, page, QPointF(100, 100), 20.0, type, 90);
    const PDFDocument markedDocument = markerBuilder.build();
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&markedDocument.getStorage(), marker);
    const PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.get());
    QVERIFY(polygon);
    const std::vector<QPointF>& vertices = polygon->getVertices();
    QVERIFY(vertices.size() >= 3);
    const auto leftmost = std::min_element(vertices.cbegin(), vertices.cend(), [](const QPointF& l, const QPointF& r) { return l.x() < r.x(); });
    QVERIFY(qAbs(leftmost->x() - 90.0) < 0.01 && qAbs(leftmost->y() - 100.0) < 0.01);
}

void FixtureCountTest::drawFixtureSymbol(QPainter& painter, QPointF center, qreal angle)
{
    // Asymmetric symbol (2x4 troffer with a tag line), so the rotations differ
    painter.save();
    painter.translate(center);
    painter.rotate(angle);
    painter.setPen(QPen(Qt::black, 2.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(QRectF(-20, -10, 40, 20));
    painter.drawLine(QPointF(-20, -10), QPointF(20, 10));
    painter.drawLine(QPointF(20, -10), QPointF(28, -18));
    painter.restore();
}

void FixtureCountTest::drawOtherSymbol(QPainter& painter, QPointF center)
{
    // Downlight - a circle with a cross, which must not be found
    painter.save();
    painter.setPen(QPen(Qt::black, 2.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(center, 12, 12);
    painter.drawLine(center + QPointF(-12, 0), center + QPointF(12, 0));
    painter.drawLine(center + QPointF(0, -12), center + QPointF(0, 12));
    painter.restore();
}

std::vector<QPointF> FixtureCountTest::getFixturePositions(bool rotated)
{
    std::vector<QPointF> positions;
    for (int i = 0; i < 6; ++i)
    {
        positions.push_back(QPointF(100 + 150 * i, 100));
    }

    if (rotated)
    {
        for (int i = 0; i < 3; ++i)
        {
            positions.push_back(QPointF(100 + 150 * i, 400));
        }
    }
    return positions;
}

QImage FixtureCountTest::createSheetImage()
{
    QImage image(1000, 600, QImage::Format_RGB32);
    image.fill(Qt::white);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);

    // Walls of the plan
    painter.setPen(QPen(Qt::black, 4.0));
    painter.drawRect(QRect(20, 20, 960, 560));
    painter.drawLine(QPoint(20, 300), QPoint(980, 300));

    for (const QPointF& position : getFixturePositions(false))
    {
        drawFixtureSymbol(painter, position, 0.0);
    }

    // Rotated fixtures
    drawFixtureSymbol(painter, QPointF(100, 400), 90.0);
    drawFixtureSymbol(painter, QPointF(250, 400), 180.0);
    drawFixtureSymbol(painter, QPointF(400, 400), 270.0);

    // Other symbols and text
    for (int i = 0; i < 4; ++i)
    {
        drawOtherSymbol(painter, QPointF(600 + 100 * i, 400));
    }
    painter.setFont(QFont("Arial", 12));
    painter.drawText(QPointF(600, 500), "OFFICE 101");
    painter.drawText(QPointF(100, 220), "A1");
    painter.end();

    return image;
}

int FixtureCountTest::countMatchesNear(const std::vector<FixtureSymbolFinder::Match>& matches, const std::vector<QPointF>& points, qreal tolerance)
{
    int count = 0;
    for (const QPointF& point : points)
    {
        const bool found = std::any_of(matches.cbegin(), matches.cend(), [&](const FixtureSymbolFinder::Match& match)
        {
            return QLineF(match.center, point).length() < tolerance;
        });

        if (found)
        {
            ++count;
        }
    }
    return count;
}

void FixtureCountTest::changeMarkerTypeInPlace()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    FixtureCountEditor::createMarker(&builder, page, QPointF(100, 100), 16.0, type("A1", FixtureMarkerShape::Circle, Qt::red, "Troffer"));
    const PDFDocument document = builder.build();
    const FixtureMarker marker = FixtureCountData::scan(&document).getMarkers().front();

    // Type of the same shape (renamed, another color) - the annotation is kept,
    // so the replies to the marker and its geometry are not lost
    const FixtureType renamedType = type("A1E", FixtureMarkerShape::Circle, Qt::blue, QString());
    const PDFDocument modified = modify(document, [&](PDFDocumentBuilder* builder) { QVERIFY(FixtureCountEditor::changeMarkerType(builder, &document, marker, renamedType)); });

    const FixtureCountData modifiedData = FixtureCountData::scan(&modified);
    QCOMPARE(modifiedData.getMarkers().size(), size_t(1));
    QCOMPARE(modifiedData.getCount("A1"), 0);
    QCOMPARE(modifiedData.getCount("A1E"), 1);

    const FixtureMarker& changedMarker = modifiedData.getMarkers().front();
    QCOMPARE(changedMarker.annotation, marker.annotation);
    QCOMPARE(changedMarker.rect, marker.rect);
    QCOMPARE(changedMarker.size, marker.size);

    const FixtureType changedType = modifiedData.getTypes().front();
    QCOMPARE(changedType.name, QString("A1E"));
    QCOMPARE(changedType.color.rgb(), QColor(Qt::blue).rgb());
    QCOMPARE(changedType.shape, FixtureMarkerShape::Circle);
    QVERIFY(changedType.description.isEmpty());

    // Another shape needs another annotation
    const PDFDocument reshaped = modify(modified, [&](PDFDocumentBuilder* builder) { QVERIFY(FixtureCountEditor::changeMarkerType(builder, &modified, changedMarker, type("A1E", FixtureMarkerShape::Square))); });
    const FixtureCountData reshapedData = FixtureCountData::scan(&reshaped);
    QCOMPARE(reshapedData.getMarkers().size(), size_t(1));
    QCOMPARE(reshapedData.getTypes().front().shape, FixtureMarkerShape::Square);
    QVERIFY(reshapedData.getMarkers().front().annotation != marker.annotation);
}

void FixtureCountTest::sheetNamesFromPageLabels()
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 612, 792));
    builder.appendPage(QRectF(0, 0, 612, 792));
    builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference page4 = builder.appendPage(QRectF(0, 0, 612, 792));

    // Labels as AutoCAD writes them, a plain sheet number and a plain page number
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();
    factory << PDFInteger(0);
    factory.beginDictionary();
    factory.beginDictionaryItem("P");
    factory << QString("[1] Light LT-1");
    factory.endDictionaryItem();
    factory.endDictionary();
    factory << PDFInteger(1);
    factory.beginDictionary();
    factory.beginDictionaryItem("P");
    factory << QString("E-102");
    factory.endDictionaryItem();
    factory.endDictionary();
    factory << PDFInteger(2);
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << WrapName("D");
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(builder.getCatalogReference(), factory.takeObject());

    // Bookmark has the precedence over the label
    PDFOutlineItem root;
    QSharedPointer<PDFOutlineItem> sheet4(new PDFOutlineItem());
    sheet4->setTitle("E-501 Details");
    sheet4->setAction(PDFActionPtr(new PDFActionGoTo(PDFDestination::createFit(page4), PDFDestination())));
    root.addChild(sheet4);
    builder.setOutline(&root);

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromBuffer(write(builder.build()));
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    const QStringList names = FixtureCountReport::getSheetNames(&document);
    QCOMPARE(names, (QStringList{ "Light LT-1", "E-102", "Page 3", "E-501 Details" }));
}

void FixtureCountTest::csvFormulaInjection()
{
    // Text from the document must not be evaluated as a formula by a spreadsheet
    QCOMPARE(FixtureCountReport::escapeCsvField("=HYPERLINK(\"http://x\")"), QString("\"'=HYPERLINK(\"\"http://x\"\")\""));
    QCOMPARE(FixtureCountReport::escapeCsvField("+1"), QString("'+1"));
    QCOMPARE(FixtureCountReport::escapeCsvField("-A"), QString("'-A"));
    QCOMPARE(FixtureCountReport::escapeCsvField("@SUM(A1)"), QString("'@SUM(A1)"));
    QCOMPARE(FixtureCountReport::escapeCsvField("E-101"), QString("E-101"));
    QCOMPARE(FixtureCountReport::escapeCsvField("12"), QString("12"));
}

void FixtureCountTest::csvSeparatorOfLocale()
{
    // Spreadsheets in the locales with the decimal comma expect a semicolon
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale(QLocale::English, QLocale::UnitedStates)), QChar(','));
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale(QLocale::English, QLocale::UnitedKingdom)), QChar(','));
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale(QLocale::German, QLocale::Germany)), QChar(';'));
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale(QLocale::French, QLocale::France)), QChar(';'));
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale(QLocale::Czech, QLocale::CzechRepublic)), QChar(';'));
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale(QLocale::Spanish, QLocale::Spain)), QChar(';'));
    QCOMPARE(PDFSysUtils::getListSeparator(QLocale::c()), QChar(','));

    const QChar systemSeparator = PDFSysUtils::getSystemListSeparator();
    QVERIFY(!systemSeparator.isLetterOrNumber() && !systemSeparator.isSpace() && systemSeparator != QChar('"'));

    // Fields with any of the separators are quoted, so the file is read
    // correctly whichever separator the spreadsheet expects
    QCOMPARE(FixtureCountReport::escapeCsvField("a;b"), QString("\"a;b\""));
    QCOMPARE(FixtureCountReport::escapeCsvField("a\tb"), QString("\"a\tb\""));

    const std::vector<QStringList> table = { { "Type", "Description", "E-101", "Total" },
                                             { "B2", "Downlight, 6\"", "3", "3" },
                                             { "C3", "Wall pack; LED", "1", "1" },
                                             { "Total", "", "4", "4" } };
    const QStringList lines = FixtureCountReport::createCsv(table, QChar(';')).split("\r\n", Qt::SkipEmptyParts);
    QCOMPARE(lines.size(), 4);
    QCOMPARE(lines[0], QString("Type;Description;E-101;Total"));
    QCOMPARE(lines[1], QString("B2;\"Downlight, 6\"\"\";3;3"));
    QCOMPARE(lines[2], QString("C3;\"Wall pack; LED\";1;1"));
    QCOMPARE(lines[3], QString("Total;;4;4"));
}

void FixtureCountTest::findSimilarSymbols()
{
    const QImage image = createSheetImage();

    // Sample is the first fixture, with some whitespace around it
    const QRect sampleRect(70, 75, 70, 50);
    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::find(image, sampleRect, FixtureSymbolFinder::Settings());

    const std::vector<QPointF> expected = getFixturePositions(true);
    QCOMPARE(countMatchesNear(matches, expected, 8.0), int(expected.size()));
    QCOMPARE(matches.size(), expected.size());

    for (const FixtureSymbolFinder::Match& match : matches)
    {
        QVERIFY(match.score >= FixtureSymbolFinder::Settings().threshold);
    }
}

void FixtureCountTest::findSimilarSymbolsWithoutRotations()
{
    const QImage image = createSheetImage();

    FixtureSymbolFinder::Settings settings;
    settings.rotations = false;
    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::find(image, QRect(70, 75, 70, 50), settings);

    const std::vector<QPointF> expected = getFixturePositions(false);
    QCOMPARE(countMatchesNear(matches, expected, 8.0), int(expected.size()));

    // Symbols rotated by 90 and 270 degrees are not found. The symbol rotated
    // by 180 degrees differs only by the short tag line, so it can be found.
    QCOMPARE(countMatchesNear(matches, { QPointF(100, 400), QPointF(400, 400) }, 15.0), 0);
    QVERIFY(matches.size() <= expected.size() + 1);
}

void FixtureCountTest::findSimilarSymbolsEmptySample()
{
    const QImage image = createSheetImage();

    // Blank paper, the sample outside of the image and a tiny sample find nothing
    QVERIFY(FixtureSymbolFinder::find(image, QRect(500, 150, 40, 40), FixtureSymbolFinder::Settings()).empty());
    QVERIFY(FixtureSymbolFinder::find(image, QRect(2000, 2000, 40, 40), FixtureSymbolFinder::Settings()).empty());
    QVERIFY(FixtureSymbolFinder::find(QImage(), QRect(0, 0, 10, 10), FixtureSymbolFinder::Settings()).empty());

    // Ink bounding rectangle of the sample
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    const QRect inkRect = FixtureSymbolFinder::getInkBoundingRect(grayImage, QRect(70, 75, 70, 50));
    QVERIFY(inkRect.left() >= 77 && inkRect.left() <= 80);
    QVERIFY(inkRect.right() >= 120 && inkRect.right() <= 130);
    QVERIFY(FixtureSymbolFinder::getInkBoundingRect(grayImage, QRect(500, 150, 40, 40)).isEmpty());
}

void FixtureCountTest::findSimilarSymbolsAnyAngle()
{
    // Fixtures on site plans point in all directions
    const std::vector<std::pair<QPointF, qreal>> fixtures =
    {
        { QPointF(100, 100), 0.0 }, { QPointF(250, 100), 30.0 }, { QPointF(400, 100), 65.0 }, { QPointF(550, 100), 137.0 },
        { QPointF(700, 100), 200.0 }, { QPointF(850, 100), 311.0 }, { QPointF(100, 250), 7.0 }, { QPointF(250, 250), 352.0 }
    };

    QImage image(1000, 400, QImage::Format_RGB32);
    image.fill(Qt::white);

    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        for (const auto& fixture : fixtures)
        {
            drawFixtureSymbol(painter, fixture.first, fixture.second);
        }
        for (int i = 0; i < 4; ++i)
        {
            drawOtherSymbol(painter, QPointF(500 + 100 * i, 250));
        }
    }

    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::find(image, QRect(70, 75, 70, 50), FixtureSymbolFinder::Settings());
    QCOMPARE(matches.size(), fixtures.size());

    for (const auto& fixture : fixtures)
    {
        auto it = std::find_if(matches.cbegin(), matches.cend(), [&](const FixtureSymbolFinder::Match& match) { return QLineF(match.center, fixture.first).length() < 8.0; });
        QVERIFY2(it != matches.cend(), qPrintable(QString("Fixture rotated by %1 degrees was not found.").arg(fixture.second)));

        qreal angleDifference = std::fmod(std::abs(it->angle - fixture.second), 360.0);
        angleDifference = std::min(angleDifference, 360.0 - angleDifference);
        QVERIFY2(angleDifference < 6.0, qPrintable(QString("Fixture rotated by %1 degrees was found with the angle %2.").arg(fixture.second).arg(it->angle)));
    }
}

void FixtureCountTest::findSymmetricSymbols()
{
    // Poles of site lighting plans are drawn as small filled dots
    std::vector<QPointF> dots;
    for (int i = 0; i < 12; ++i)
    {
        dots.push_back(QPointF(60 + 70 * i + (i % 3) * 0.4, 60 + (i % 4) * 45 + (i % 2) * 0.3));
    }

    QImage image(900, 400, QImage::Format_RGB32);
    image.fill(Qt::white);

    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (const QPointF& dot : dots)
        {
            painter.drawEllipse(dot, 5.0, 5.0);
        }

        // Shapes, which look like the dot only partially: filled rectangles
        // (labels), thick lines and their ends, a large dot, a ring
        painter.drawRect(QRectF(100, 300, 60, 10));
        painter.drawRect(QRectF(300, 280, 10, 60));
        painter.drawEllipse(QPointF(500, 320), 14.0, 14.0);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Qt::black, 9.0, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(600, 300), QPointF(800, 350));
        painter.setPen(QPen(Qt::black, 1.5));
        painter.drawEllipse(QPointF(420, 320), 5.0, 5.0);
    }

    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::find(image, QRect(53, 53, 15, 15), FixtureSymbolFinder::Settings());
    QCOMPARE(countMatchesNear(matches, dots, 3.0), int(dots.size()));
    QCOMPARE(matches.size(), dots.size());
}

void FixtureCountTest::findSymbolsByInkColor()
{
    // Black fixtures crossed by thick colored lines (isolines of light levels)
    // on a colored background
    QImage image = createSheetImage();

    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
        painter.fillRect(QRect(0, 0, 500, 600), QColor(200, 230, 200));
        painter.setPen(QPen(Qt::blue, 5.0));
        painter.drawLine(QPointF(40, 130), QPointF(960, 70));
        painter.setPen(QPen(Qt::red, 5.0));
        painter.drawLine(QPointF(60, 360), QPointF(460, 440));
        painter.drawEllipse(QPointF(250, 100), 30.0, 22.0);
    }

    const QRect sampleRect(70, 75, 70, 50);
    const QImage inkImage = FixtureSymbolFinder::createInkImage(image, sampleRect);
    QCOMPARE(inkImage.format(), QImage::Format_Grayscale8);
    QCOMPARE(inkImage.size(), image.size());

    // Black ink is kept, colored ink and the background are white
    QVERIFY(qGray(inkImage.pixel(80, 90)) < 64);        // edge of the fixture
    QVERIFY(qGray(inkImage.pixel(700, 87)) > 224);      // blue line
    QVERIFY(qGray(inkImage.pixel(250, 122)) > 192);     // red ellipse
    QVERIFY(qGray(inkImage.pixel(300, 200)) > 192);     // green background
    QVERIFY(qGray(inkImage.pixel(700, 200)) > 224);     // white paper

    // Colored lines leave gaps in the fixtures of the ink image (a raster image
    // can't be drawn without them as a page), so a lower threshold is used
    FixtureSymbolFinder::Settings settings;
    settings.threshold = 0.8;
    const std::vector<QPointF> expected = getFixturePositions(true);
    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::find(inkImage, sampleRect, settings);
    QCOMPARE(countMatchesNear(matches, expected, 8.0), int(expected.size()));
    QCOMPARE(matches.size(), expected.size());

    // An image without any ink in the sample is only converted
    const QImage plainImage = FixtureSymbolFinder::createInkImage(image, QRect(600, 150, 20, 20));
    QCOMPARE(plainImage, image.convertToFormat(QImage::Format_Grayscale8));
}

void FixtureCountTest::precompiledPageWithoutImagesAndText()
{
    // Photo under the drawing and text are removed from the page before the search
    QImage photo(10, 10, QImage::Format_RGB32);
    photo.fill(Qt::darkGreen);

    QPainterPath line;
    line.moveTo(10, 50);
    line.lineTo(90, 50);

    QPainterPath text;
    text.addRect(QRectF(20, 10, 20, 20));

    pdf::PDFPrecompiledPage page;
    page.addSaveGraphicState();
    page.addSetWorldMatrix(QTransform::fromScale(100, 100));
    page.addImage(photo);
    page.addRestoreGraphicState();
    page.addPath(QPen(Qt::black, 4.0), QBrush(Qt::NoBrush), line, false);
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), text, true);

    auto draw = [](const pdf::PDFPrecompiledPage& pageToDraw)
    {
        QImage image(100, 100, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        pageToDraw.draw(&painter, QRectF(0, 0, 100, 100), QTransform(), pdf::PDFRenderer::None, 1.0);
        painter.end();
        return image;
    };

    const QImage fullImage = draw(page);
    QVERIFY(qGray(fullImage.pixel(50, 50)) < 64);       // line
    QVERIFY(qGray(fullImage.pixel(30, 20)) < 64);       // text
    QVERIFY(fullImage.pixel(80, 80) != qRgb(255, 255, 255));    // photo

    pdf::PDFPrecompiledPage vectorPage = page;
    vectorPage.removeImages();
    const QImage vectorImage = draw(vectorPage);
    QVERIFY(qGray(vectorImage.pixel(50, 50)) < 64);
    QVERIFY(qGray(vectorImage.pixel(30, 20)) < 64);
    QCOMPARE(vectorImage.pixel(80, 80), qRgb(255, 255, 255));

    vectorPage.removeText();
    const QImage reducedImage = draw(vectorPage);
    QVERIFY(qGray(reducedImage.pixel(50, 50)) < 64);
    QCOMPARE(reducedImage.pixel(30, 20), qRgb(255, 255, 255));
    QCOMPARE(reducedImage.pixel(80, 80), qRgb(255, 255, 255));

    // The original page is not changed
    QCOMPARE(draw(page), fullImage);
}

void FixtureCountTest::addPoleSymbol(pdf::PDFPrecompiledPage& page, QPointF center, qreal angle, qreal scale, bool mirrored)
{
    // Pole of a site plan (in points): a filled head, an L shaped arm and a dot,
    // so the rotations and the mirror image differ
    QTransform transform;
    transform.translate(center.x(), center.y());
    transform.rotate(angle);
    transform.scale(mirrored ? -scale : scale, scale);

    QPainterPath head;
    head.addRect(QRectF(-3.0, -2.0, 6.0, 4.0));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), transform.map(head), false);

    QPainterPath arm;
    arm.moveTo(3.0, 0.0);
    arm.lineTo(5.5, 0.0);
    arm.lineTo(5.5, 2.0);
    page.addPath(QPen(Qt::black, 0.5), QBrush(Qt::NoBrush), transform.map(arm), false);

    QPainterPath dot;
    dot.addEllipse(QPointF(-4.5, 1.2), 0.8, 0.8);
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), transform.map(dot), false);

}

void FixtureCountTest::addLine(pdf::PDFPrecompiledPage& page, const std::vector<QPointF>& points, QColor color, qreal width, bool asSegments)
{
    // A polyline as one path, or as separate paths of the segments in a mixed
    // order and direction (as some CAD programs write isolines)
    if (!asSegments)
    {
        QPainterPath path;
        path.moveTo(points.front());
        for (size_t i = 1; i < points.size(); ++i)
        {
            path.lineTo(points[i]);
        }
        page.addPath(QPen(color, width), QBrush(Qt::NoBrush), path, false);
        return;
    }

    for (size_t i = 1; i < points.size(); i += 2)
    {
        QPainterPath path;
        path.moveTo(points[i]);
        path.lineTo(points[i - 1]);
        page.addPath(QPen(color, width), QBrush(Qt::NoBrush), path, false);
    }
    for (size_t i = 2; i < points.size(); i += 2)
    {
        QPainterPath path;
        path.moveTo(points[i - 1]);
        path.lineTo(points[i]);
        page.addPath(QPen(color, width), QBrush(Qt::NoBrush), path, false);
    }
}

std::vector<FixtureSymbolFinder::Match> FixtureCountTest::findOnPage(const pdf::PDFPrecompiledPage& compiledPage, QRectF sampleRect, const FixtureSymbolFinder::Settings& settings)
{
    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 600, 400));
    const PDFDocument document = builder.build();
    const PDFPage* page = document.getCatalog()->getPage(0);
    return FixtureSymbolFinder::findOnPage(compiledPage, page, sampleRect, pdf::PDFRenderer::getDefaultFeatures(), settings);
}

void FixtureCountTest::removeLargePaths()
{
    auto draw = [](const pdf::PDFPrecompiledPage& page)
    {
        QImage image(600, 400, QImage::Format_Grayscale8);
        image.fill(Qt::white);
        QPainter painter(&image);
        page.draw(&painter, QRectF(0, 0, 600, 400), QTransform(), pdf::PDFRenderer::None, 1.0);
        painter.end();
        return image;
    };

    auto isInk = [](const QImage& image, int x, int y) { return qGray(image.pixel(x, y)) < 128; };

    pdf::PDFPrecompiledPage page;

    // Long line as a single path, as a chain of segments in a mixed order,
    // a small symbol drawn as a chain of segments
    addLine(page, { QPointF(10, 20), QPointF(590, 20) }, Qt::black, 3.0, false);
    std::vector<QPointF> chain;
    for (int i = 0; i <= 40; ++i)
    {
        chain.emplace_back(10 + 14.5 * i, 60 + 3.0 * std::sin(i * 0.5));
    }
    addLine(page, chain, Qt::black, 3.0, true);
    addLine(page, { QPointF(100, 100), QPointF(110, 100), QPointF(110, 110), QPointF(100, 110), QPointF(100, 100) }, Qt::black, 3.0, true);

    // Large path with a small subpath, large filled area with a small hole
    QPainterPath mixed;
    mixed.moveTo(10, 150);
    mixed.lineTo(590, 150);
    mixed.addRect(QRectF(200, 180, 10, 10));
    page.addPath(QPen(Qt::black, 3.0), QBrush(Qt::NoBrush), mixed, false);

    QPainterPath area;
    area.addRect(QRectF(300, 250, 200, 100));
    area.addRect(QRectF(390, 290, 10, 10));
    area.setFillRule(Qt::OddEvenFill);
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), area, false);

    // Text is not changed
    QPainterPath text;
    text.addRect(QRectF(20, 300, 200, 10));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), text, true);

    const QImage before = draw(page);
    QVERIFY(isInk(before, 300, 20));
    QVERIFY(isInk(before, 300, 150));
    QVERIFY(isInk(before, 450, 300));

    pdf::PDFPrecompiledPage reduced = page;
    reduced.removeLargePaths(30.0);
    const QImage after = draw(reduced);

    QVERIFY(!isInk(after, 300, 20));      // long line
    for (int x = 20; x < 580; x += 10)
    {
        QVERIFY2(!isInk(after, x, 57) && !isInk(after, x, 60) && !isInk(after, x, 63), "chain of segments");
    }
    QVERIFY(isInk(after, 100, 105));      // small chain (symbol)
    QVERIFY(isInk(after, 105, 100));
    QVERIFY(!isInk(after, 300, 150));     // large subpath
    QVERIFY(isInk(after, 200, 185));      // small subpath of a large path
    QVERIFY(!isInk(after, 450, 300));     // large area
    QVERIFY(!isInk(after, 395, 295));     // hole of the large area does not become a filled square
    QVERIFY(isInk(after, 100, 305));      // text

    // The original page is not changed
    QCOMPARE(draw(page), before);
}

void FixtureCountTest::removePathsOfOtherColors()
{
    pdf::PDFPrecompiledPage page;
    addLine(page, { QPointF(10, 20), QPointF(590, 20) }, Qt::black, 3.0, false);
    addLine(page, { QPointF(10, 40), QPointF(590, 40) }, QColor(30, 30, 30), 3.0, false);
    addLine(page, { QPointF(10, 60), QPointF(590, 60) }, QColor(127, 127, 127), 3.0, false);
    addLine(page, { QPointF(10, 80), QPointF(590, 80) }, Qt::blue, 3.0, false);

    QPainterPath filled;
    filled.addRect(QRectF(10, 100, 100, 20));
    page.addPath(QPen(Qt::red, 1.0), QBrush(Qt::black), filled, false);

    QPainterPath patterned;
    patterned.addRect(QRectF(10, 150, 100, 20));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::red, Qt::Dense3Pattern), patterned, false);

    QPainterPath text;
    text.addRect(QRectF(10, 200, 100, 20));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::gray), text, true);

    page.removePathsOfOtherColors(Qt::black, 48);

    QImage image(600, 400, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    page.draw(&painter, QRectF(0, 0, 600, 400), QTransform(), pdf::PDFRenderer::None, 1.0);
    painter.end();

    QVERIFY(qGray(image.pixel(300, 20)) < 64);          // black
    QVERIFY(qGray(image.pixel(300, 40)) < 64);          // almost black
    QCOMPARE(image.pixel(300, 60), qRgb(255, 255, 255)); // gray
    QCOMPARE(image.pixel(300, 80), qRgb(255, 255, 255)); // blue
    QVERIFY(qGray(image.pixel(50, 110)) < 64);          // filled by black, red border
    QVERIFY(image.pixel(50, 160) != qRgb(255, 255, 255) || image.pixel(51, 160) != qRgb(255, 255, 255)); // pattern
    QCOMPARE(image.pixel(50, 210), qRgb(255, 255, 255)); // gray text
}

void FixtureCountTest::findOnPageRotatedAndMirrored()
{
    // Poles pointing in all directions, also mirrored and a little larger
    const std::vector<QPointF> fixtures = { QPointF(60, 60), QPointF(160, 60), QPointF(260, 60), QPointF(360, 60), QPointF(460, 60), QPointF(60, 160), QPointF(160, 160) };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    addPoleSymbol(page, fixtures[0], 0.0);
    addPoleSymbol(page, fixtures[1], 37.0);
    addPoleSymbol(page, fixtures[2], 90.0);
    addPoleSymbol(page, fixtures[3], 213.0);
    addPoleSymbol(page, fixtures[4], 0.0, 1.0, true);
    addPoleSymbol(page, fixtures[5], 128.0, 1.0, true);
    addPoleSymbol(page, fixtures[6], 300.0, 1.06);

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52, 54, 16, 12));
    QCOMPARE(countMatchesNear(matches, fixtures, 1.5), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());

    auto findMatch = [&](QPointF point)
    {
        return *std::find_if(matches.cbegin(), matches.cend(), [&](const FixtureSymbolFinder::Match& match) { return QLineF(match.center, point).length() < 1.5; });
    };

    // Angles of the page (y axis up) are clockwise in the image, the mirror image is reported
    const FixtureSymbolFinder::Match rotated = findMatch(fixtures[2]);
    QVERIFY(!rotated.mirrored);
    QVERIFY(qAbs(std::remainder(rotated.angle - 270.0, 360.0)) < 3.0);
    QVERIFY(findMatch(fixtures[4]).mirrored);
    QVERIFY(findMatch(fixtures[5]).mirrored);
    QVERIFY(!findMatch(fixtures[1]).mirrored);
    QVERIFY(qAbs(findMatch(fixtures[6]).scale - 1.06) < 0.04);
    QVERIFY(qAbs(findMatch(fixtures[0]).scale - 1.0) < 0.03);
    for (const FixtureSymbolFinder::Match& match : matches)
    {
        QVERIFY(match.score >= FixtureSymbolFinder::Settings().threshold);
    }
}

void FixtureCountTest::findOnPageCrossedByLines()
{
    // Poles crossed by lines of the drawing (a curb as a single path, an isoline
    // as a chain of segments, a colored isoline), by gray calculation points
    // and partially covered by a short line running into the symbol
    const std::vector<QPointF> fixtures = { QPointF(60, 60), QPointF(160, 100), QPointF(260, 140), QPointF(360, 180), QPointF(460, 220), QPointF(160, 300) };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    addPoleSymbol(page, fixtures[0], 0.0);
    addPoleSymbol(page, fixtures[1], 20.0);
    addPoleSymbol(page, fixtures[2], 75.0);
    addPoleSymbol(page, fixtures[3], 160.0);
    addPoleSymbol(page, fixtures[4], 250.0);
    addPoleSymbol(page, fixtures[5], 10.0);

    addLine(page, { QPointF(10, 95), QPointF(590, 105) }, Qt::black, 0.7, false);

    std::vector<QPointF> isoline;
    for (int i = 0; i <= 60; ++i)
    {
        const qreal angle = i * 2.0 * M_PI / 60.0;
        isoline.emplace_back(260 + 60 * std::cos(angle) - 60, 140 + 40 * std::sin(angle));
    }
    addLine(page, isoline, Qt::black, 0.5, true);

    addLine(page, { QPointF(300, 150), QPointF(420, 210) }, Qt::blue, 1.5, false);

    for (int i = -1; i <= 1; ++i)
    {
        QPainterPath plus;
        plus.moveTo(458 + 2 * i, 222);
        plus.lineTo(462 + 2 * i, 222);
        page.addPath(QPen(QColor(128, 128, 128), 0.4), QBrush(Qt::NoBrush), plus, false);
    }

    // Short line (not removed as a large path) running into the symbol
    addLine(page, { QPointF(150, 307), QPointF(162, 299) }, Qt::black, 0.6, false);

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52, 54, 16, 12));
    QCOMPARE(countMatchesNear(matches, fixtures, 1.5), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());
}

void FixtureCountTest::findOnPageRejectsOtherSymbols()
{
    // Symbols of the same shape, but of another size (other fixture types),
    // a round head and a square are not found
    const std::vector<QPointF> fixtures = { QPointF(60, 60), QPointF(160, 60), QPointF(260, 60) };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    addPoleSymbol(page, fixtures[0], 0.0);
    addPoleSymbol(page, fixtures[1], 45.0);
    addPoleSymbol(page, fixtures[2], 180.0);
    addPoleSymbol(page, QPointF(60, 160), 0.0, 1.35);
    addPoleSymbol(page, QPointF(160, 160), 90.0, 0.72);

    QPainterPath roundHead;
    roundHead.addEllipse(QPointF(360, 160), 3.0, 3.0);
    roundHead.addEllipse(QPointF(355.5, 161.2), 0.8, 0.8);
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), roundHead, false);
    QPainterPath roundHeadArm;
    roundHeadArm.moveTo(363.0, 160.0);
    roundHeadArm.lineTo(365.5, 160.0);
    roundHeadArm.lineTo(365.5, 162.0);
    page.addPath(QPen(Qt::black, 0.5), QBrush(Qt::NoBrush), roundHeadArm, false);

    QPainterPath square;
    square.addRect(QRectF(450, 150, 8, 8));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), square, false);

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52, 54, 16, 12));
    QCOMPARE(countMatchesNear(matches, fixtures, 1.5), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());
}

void FixtureCountTest::findOnPageWithoutMirrors()
{
    const std::vector<QPointF> fixtures = { QPointF(60, 60), QPointF(160, 60) };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    addPoleSymbol(page, fixtures[0], 0.0);
    addPoleSymbol(page, fixtures[1], 60.0);
    addPoleSymbol(page, QPointF(260, 60), 0.0, 1.0, true);
    addPoleSymbol(page, QPointF(360, 60), 200.0, 1.0, true);

    FixtureSymbolFinder::Settings settings;
    settings.mirrors = false;
    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52, 54, 16, 12), settings);
    QCOMPARE(countMatchesNear(matches, fixtures, 1.5), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());

    // A symmetric symbol is found once, the mirror image is the symbol rotated
    pdf::PDFPrecompiledPage symmetricPage;
    symmetricPage.addSetWorldMatrix(QTransform());
    for (const QPointF& point : { QPointF(60, 60), QPointF(160, 60), QPointF(260, 60) })
    {
        QPainterPath head;
        head.addRect(QRectF(point.x() - 3.0, point.y() - 2.0, 6.0, 4.0));
        symmetricPage.addPath(QPen(Qt::NoPen), QBrush(Qt::black), head, false);
        QPainterPath arm;
        arm.moveTo(point + QPointF(3.0, 0.0));
        arm.lineTo(point + QPointF(6.0, 0.0));
        symmetricPage.addPath(QPen(Qt::black, 0.5), QBrush(Qt::NoBrush), arm, false);
    }

    const std::vector<FixtureSymbolFinder::Match> symmetricMatches = findOnPage(symmetricPage, QRectF(54, 55, 14, 10));
    QCOMPARE(symmetricMatches.size(), size_t(3));
}

void FixtureCountTest::findOnPageSampleCrossedByLine()
{
    // The sample itself lies on a line, the line is not a part of the sample
    const std::vector<QPointF> fixtures = { QPointF(60, 60), QPointF(160, 120), QPointF(260, 180), QPointF(360, 240) };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        addPoleSymbol(page, fixtures[i], 33.0 * i);
    }
    addLine(page, { QPointF(10, 61), QPointF(590, 61) }, Qt::black, 0.7, false);

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52, 54, 16, 12));
    QCOMPARE(countMatchesNear(matches, fixtures, 1.5), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());
}

void FixtureCountTest::addHeadSymbol(pdf::PDFPrecompiledPage& page, QPointF pole, qreal angle)
{
    // Single head: a square on a short arm with the pole dot
    QTransform transform;
    transform.translate(pole.x(), pole.y());
    transform.rotate(angle);

    QPainterPath head;
    head.addRect(QRectF(-7.5, -2.5, 5.0, 5.0));
    page.addPath(QPen(Qt::black, 0.6), QBrush(Qt::NoBrush), transform.map(head), false);

    QPainterPath arm;
    arm.moveTo(-2.5, 0.0);
    arm.lineTo(-0.9, 0.0);
    page.addPath(QPen(Qt::black, 0.6), QBrush(Qt::NoBrush), transform.map(arm), false);

    QPainterPath dot;
    dot.addEllipse(QPointF(0.0, 0.0), 0.9, 0.9);
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), transform.map(dot), false);
}

void FixtureCountTest::addCross(pdf::PDFPrecompiledPage& page, QPointF center)
{
    // Calculation point of a lighting plan, its lines are separate paths
    for (const QPointF& arm : { QPointF(2.5, 0.0), QPointF(0.0, 2.5) })
    {
        QPainterPath path;
        path.moveTo(center - arm);
        path.lineTo(center + arm);
        page.addPath(QPen(Qt::black, 0.5), QBrush(Qt::NoBrush), path, false);
    }
}

void FixtureCountTest::addCircle(pdf::PDFPrecompiledPage& page, QPointF center, qreal radius)
{
    QPainterPath path;
    path.addEllipse(center, radius, radius);
    page.addPath(QPen(Qt::black, 0.5), QBrush(Qt::NoBrush), path, false);
}

void FixtureCountTest::findOnPageDoubleHeadsNotSingle()
{
    // A single head is a square on a short arm with the pole dot, a double head
    // is two single heads back to back sharing the pole dot. The halves of the double
    // heads are not single heads.
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    const std::vector<std::pair<QPointF, qreal>> singles = { { QPointF(60, 60), 0.0 }, { QPointF(160, 60), 90.0 }, { QPointF(360, 60), 270.0 } };
    std::vector<QPointF> singleCenters;
    for (const auto& single : singles)
    {
        addHeadSymbol(page, single.first, single.second);
        singleCenters.push_back(QTransform().translate(single.first.x(), single.first.y()).rotate(single.second).map(QPointF(-4.2, 0.0)));
    }

    const std::vector<std::pair<QPointF, qreal>> doubles = { { QPointF(60, 200), 90.0 }, { QPointF(200, 200), 270.0 }, { QPointF(340, 200), 45.0 }, { QPointF(480, 200), 135.0 } };
    for (const auto& pair : doubles)
    {
        addHeadSymbol(page, pair.first, pair.second);
        addHeadSymbol(page, pair.first, pair.second + 180.0);
    }

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(51.5, 56.5, 10.5, 7.0));
    QCOMPARE(countMatchesNear(matches, singleCenters, 2.0), int(singleCenters.size()));
    QCOMPARE(matches.size(), singleCenters.size());
}

void FixtureCountTest::findOnPageDoubleHeadWithCoveredHead()
{
    // Horizontal double heads. One of the heads is covered by other drawing, so only the
    // other head looks like a single head - it is still a half of the double head.
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    const std::vector<std::pair<QPointF, qreal>> singles = { { QPointF(60, 60), 0.0 }, { QPointF(160, 60), 90.0 }, { QPointF(360, 60), 270.0 } };
    std::vector<QPointF> singleCenters;
    for (const auto& single : singles)
    {
        addHeadSymbol(page, single.first, single.second);
        singleCenters.push_back(QTransform().translate(single.first.x(), single.first.y()).rotate(single.second).map(QPointF(-4.2, 0.0)));
    }

    // Lines over the right head relative to the pole (the first double head is not covered)
    using Lines = std::vector<QLineF>;
    const std::vector<std::pair<QPointF, Lines>> doubles =
    {
        { QPointF(60, 200), Lines() },
        { QPointF(160, 200), { QLineF(5.0, -4.0, 5.0, 4.0) } },
        { QPointF(260, 200), { QLineF(2.5, -3.0, 2.5, 3.0) } },
        { QPointF(360, 200), { QLineF(2.5, 2.5, 7.5, 2.5) } },
        { QPointF(460, 200), { QLineF(3.0, -3.0, 7.0, 3.0), QLineF(3.0, 3.0, 7.0, -3.0) } }
    };
    for (const auto& [pole, lines] : doubles)
    {
        addHeadSymbol(page, pole, 0.0);
        addHeadSymbol(page, pole, 180.0);
        for (const QLineF& line : lines)
        {
            addLine(page, { pole + line.p1(), pole + line.p2() }, Qt::black, 0.8, false);
        }
    }

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(51.5, 56.5, 10.5, 7.0));
    QCOMPARE(countMatchesNear(matches, singleCenters, 2.0), int(singleCenters.size()));
    QCOMPARE(matches.size(), singleCenters.size());
}

void FixtureCountTest::findOnPageSampleWithForeignMark_data()
{
    QTest::addColumn<bool>("isCross");

    QTest::newRow("calculation point") << true;
    QTest::newRow("survey marker") << false;
}

void FixtureCountTest::findOnPageSampleWithForeignMark()
{
    // The rectangle of the sample catches also a mark of the drawing, which stands
    // alone at other places of the sheet. It is not a part of the symbol.
    QFETCH(bool, isCross);

    auto addMark = [isCross](pdf::PDFPrecompiledPage& page, QPointF center)
    {
        if (isCross)
        {
            addCross(page, center);
        }
        else
        {
            addCircle(page, center, 2.5);
        }
    };

    const std::vector<QPointF> fixtures = { QPointF(60, 60), QPointF(160, 120), QPointF(260, 180), QPointF(360, 240), QPointF(460, 300), QPointF(120, 320) };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        addPoleSymbol(page, fixtures[i], 41.0 * i);
    }

    addMark(page, QPointF(62.0, 65.7));
    for (int i = 0; i < 12; ++i)
    {
        addMark(page, QPointF(40.0 + 45.0 * i, 370.0));
    }

    const QRectF sampleRect(52, 54, 16, 15);
    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, sampleRect);
    QCOMPARE(countMatchesNear(matches, fixtures, 2.0), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());

    // The mark hides the other symbols without the removal
    FixtureSymbolFinder::Settings settings;
    settings.removeForeignShapes = false;
    QVERIFY(findOnPage(page, sampleRect, settings).size() < fixtures.size());
}

void FixtureCountTest::findOnPageKeepsMarksOfSymbol()
{
    // A pole with a circle is another symbol than the pole without it, although
    // the same circle is used alone too: it lies at the same place of each symbol
    const QPointF circleOffset(2.0, 5.7);
    const std::vector<std::pair<QPointF, qreal>> fixtures = { { QPointF(60, 60), 0.0 }, { QPointF(160, 120), 70.0 }, { QPointF(260, 180), 140.0 }, { QPointF(360, 240), 210.0 } };
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    std::vector<QPointF> centers;
    for (const auto& [center, angle] : fixtures)
    {
        const QTransform transform = QTransform().translate(center.x(), center.y()).rotate(angle);
        addPoleSymbol(page, center, angle);
        addCircle(page, transform.map(circleOffset), 2.5);
        centers.push_back(transform.map(QPointF(0.0, 3.0)));
    }

    for (const QPointF& center : { QPointF(460, 60), QPointF(460, 160), QPointF(100, 300) })
    {
        addPoleSymbol(page, center, 20.0);
    }
    for (int i = 0; i < 12; ++i)
    {
        addCircle(page, QPointF(40.0 + 45.0 * i, 370.0), 2.5);
    }

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52, 54, 16, 15));
    QCOMPARE(countMatchesNear(matches, centers, 2.5), int(centers.size()));
    QCOMPARE(matches.size(), centers.size());
}

void FixtureCountTest::addBlockSymbol(pdf::PDFPrecompiledPage& page, QPointF center, qreal angle, const std::vector<qreal>& heads, bool pole, bool mirrored, qreal switchHeight)
{
    // Symbol written by a CAD program as separate paths: a circle of the pole made of
    // segments, for each head a white area covering the drawing, its outline drawn as
    // four lines, a switch on one side (it isn't mirror symmetric) and two lines of
    // the arm. The coordinates are rounded as in the plotted files.
    QTransform transform;
    transform.translate(center.x(), center.y());
    transform.rotate(angle);
    transform.scale(mirrored ? -1.0 : 1.0, 1.0);

    auto map = [&transform](const QTransform& headTransform, const QPointF& point)
    {
        const QPointF mappedPoint = transform.map(headTransform.map(point));
        return QPointF(std::round(mappedPoint.x() / 0.18) * 0.18, std::round(mappedPoint.y() / 0.18) * 0.18);
    };
    auto addPolygon = [&](const QTransform& headTransform, const std::vector<QPointF>& points, const QPen& pen, const QBrush& brush)
    {
        QPainterPath path;
        path.moveTo(map(headTransform, points.front()));
        for (size_t i = 1; i < points.size(); ++i)
        {
            path.lineTo(map(headTransform, points[i]));
        }
        page.addPath(pen, brush, path, false);
    };

    if (pole)
    {
        std::vector<QPointF> circle;
        for (int i = 0; i <= 32; ++i)
        {
            circle.emplace_back(1.5 * std::cos(qDegreesToRadians(11.25 * i)), 1.5 * std::sin(qDegreesToRadians(11.25 * i)));
        }
        addPolygon(QTransform(), circle, QPen(Qt::black, 0.36), Qt::NoBrush);
    }

    const QPen pen(Qt::black, 1.0);
    for (const qreal head : heads)
    {
        QTransform headTransform;
        headTransform.rotate(head);
        const std::vector<QPointF> corners = { QPointF(4.0, -2.2), QPointF(9.4, -2.2), QPointF(9.4, 2.2), QPointF(4.0, 2.2), QPointF(4.0, -2.2) };
        addPolygon(headTransform, corners, Qt::NoPen, Qt::white);
        for (size_t i = 1; i < corners.size(); ++i)
        {
            addPolygon(headTransform, { corners[i - 1], corners[i] }, pen, Qt::NoBrush);
        }
        if (switchHeight > 0.0)
        {
            addPolygon(headTransform, { QPointF(5.5, 2.2), QPointF(5.5, 2.2 + switchHeight), QPointF(8.5, 2.2 + switchHeight) }, pen, Qt::NoBrush);
        }
        addPolygon(headTransform, { QPointF(1.5, 0.6), QPointF(4.0, 0.6) }, pen, Qt::NoBrush);
        addPolygon(headTransform, { QPointF(1.5, -0.6), QPointF(4.0, -0.6) }, pen, Qt::NoBrush);
    }
}

void FixtureCountTest::addDenseLines(pdf::PDFPrecompiledPage& page, const QRectF& rect)
{
    // Dashed lines in two directions in the color of the symbols (a loading dock)
    int counter = 0;
    for (qreal y = rect.top(); y < rect.bottom(); y += 1.7)
    {
        for (qreal x = rect.left(); x < rect.right(); x += 3.1)
        {
            ++counter;
            addLine(page, { QPointF(x, y), QPointF(x + 1.0 + 0.35 * (counter % 5), y) }, Qt::black, 1.0, false);
            if (counter % 3 == 0)
            {
                addLine(page, { QPointF(x, y), QPointF(x + 0.4, y + 2.0 + 0.3 * (counter % 7)) }, Qt::black, 1.0, false);
            }
        }
    }
}

void FixtureCountTest::vectorPaths()
{
    pdf::PDFPrecompiledPage page;
    page.addSaveGraphicState();
    page.addSetWorldMatrix(QTransform::fromTranslate(100.0, 50.0));

    QPainterPath lines;
    lines.moveTo(0.0, 0.0);
    lines.lineTo(10.0, 0.0);
    lines.moveTo(0.0, 5.0);
    lines.lineTo(10.0, 5.0);
    lines.lineTo(10.0, 9.0);
    page.addPath(QPen(Qt::red, 2.0), Qt::NoBrush, lines, false);

    QPainterPath text;
    text.addRect(QRectF(0.0, 0.0, 5.0, 5.0));
    page.addPath(Qt::NoPen, Qt::black, text, true);
    page.addRestoreGraphicState();

    QPainterPath area;
    area.addRect(QRectF(20.0, 20.0, 5.0, 4.0));
    page.addPath(Qt::NoPen, Qt::blue, area, false);

    // All subpaths in the order of the drawing in the page coordinates, without the text
    const pdf::PDFPrecompiledPage::VectorPaths paths = page.getVectorPaths();
    QCOMPARE(paths.size(), size_t(3));
    QCOMPARE(paths[0].points, std::vector<QPointF>({ QPointF(100.0, 50.0), QPointF(110.0, 50.0) }));
    QCOMPARE(paths[1].points, std::vector<QPointF>({ QPointF(100.0, 55.0), QPointF(110.0, 55.0), QPointF(110.0, 59.0) }));
    QCOMPARE(paths[2].points.front(), QPointF(20.0, 20.0));
    QCOMPARE(paths[0].subpath.first, paths[1].subpath.first);
    QVERIFY(paths[0].subpath.second < paths[1].subpath.second);
    QVERIFY(paths[1].subpath.first < paths[2].subpath.first);
    QVERIFY(paths[0].style == paths[1].style);
    QVERIFY(paths[0].style != paths[2].style);
}

void FixtureCountTest::blockFinder()
{
    // Copies of the symbol on other lines, turned and mirrored, one of them partially covered
    pdf::PDFPrecompiledPage page;
    addDenseLines(page, QRectF(30.0, 30.0, 300.0, 200.0));
    const std::vector<QPointF> fixtures = { QPointF(60.0, 60.0), QPointF(120.0, 60.0), QPointF(180.0, 60.0), QPointF(240.0, 60.0), QPointF(60.0, 140.0), QPointF(120.0, 140.0) };
    const std::vector<qreal> angles = { 0.0, 90.0, 37.0, 200.0, 0.0, 128.0 };
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        addBlockSymbol(page, fixtures[i], angles[i], { 0.0 }, true, i >= 4);
        addLine(page, { QPointF(400.0, 10.0 + 5.0 * qreal(i)), QPointF(500.0, 12.0) }, Qt::black, 1.0, false);
    }
    addLine(page, { QPointF(100.0, 62.0), QPointF(140.0, 66.0) }, Qt::black, 3.0, false);

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    const FixtureBlockFinder::Block block = FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 56.0, 14.0, 9.0));
    QVERIFY(block.isValid());

    // The lines under the symbol do not belong to it: a circle, an area, six lines and a switch
    QCOMPARE(block.paths.size(), size_t(9));

    FixtureBlockFinder::Result result = FixtureBlockFinder::find(block, drawing, FixtureBlockFinder::Settings(), nullptr);
    QCOMPARE(result.matches.size(), fixtures.size());
    QVERIFY(result.otherSymbols.empty());
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        // The center of the pole of the sample is moved to the center of the pole
        const auto it = std::find_if(result.matches.cbegin(), result.matches.cend(), [&](const FixtureBlockFinder::Match& match) { return QLineF(match.transform.map(fixtures[0]), fixtures[i]).length() < 0.3; });
        QVERIFY(it != result.matches.cend());
        QCOMPARE(it->mirrored, i >= 4);
        QVERIFY(it->score >= 0.95);
        QVERIFY(it->extra <= 0.1);

        QTransform expected;
        expected.rotate(angles[i]);
        expected.scale(i >= 4 ? -1.0 : 1.0, 1.0);
        const QPointF direction = it->transform.map(fixtures[0] + QPointF(9.0, 3.0)) - it->transform.map(fixtures[0]);
        QVERIFY(QLineF(direction, expected.map(QPointF(9.0, 3.0))).length() < 0.4);
    }

    result = FixtureBlockFinder::find(block, drawing, { true, false }, nullptr);
    QCOMPARE(result.matches.size(), size_t(4));
    result = FixtureBlockFinder::find(block, drawing, { false, false }, nullptr);
    QCOMPARE(result.matches.size(), size_t(1));

    // The switches are on the other sides, when the sample is mirrored
    const FixtureBlockFinder::Block mirroredBlock = FixtureBlockFinder::createBlock(drawing, QRectF(49.0, 136.0, 14.0, 9.0));
    QVERIFY(mirroredBlock.isValid());
    result = FixtureBlockFinder::find(mirroredBlock, drawing, { true, false }, nullptr);
    QCOMPARE(result.matches.size(), size_t(2));

    FixtureCountTestOperationControl control;
    control.cancelled = true;
    result = FixtureBlockFinder::find(block, drawing, FixtureBlockFinder::Settings(), &control);
    QVERIFY(result.matches.empty() && result.otherSymbols.empty());
}

void FixtureCountTest::blockFinderOtherSymbols()
{
    // Wall fixtures, single heads, double heads and four heads drawn by the same lines
    pdf::PDFPrecompiledPage page;
    for (int i = 0; i < 4; ++i)
    {
        const qreal x = 60.0 + 60.0 * i;
        addBlockSymbol(page, QPointF(x, 60.0), 90.0 * i, { 0.0 }, false);
        addBlockSymbol(page, QPointF(x, 120.0), 90.0 * i, { 0.0 }, true);
        addBlockSymbol(page, QPointF(x, 180.0), 90.0 * i, { 0.0, 180.0 }, true);
        addBlockSymbol(page, QPointF(x, 240.0), 90.0 * i, { 0.0, 90.0, 180.0, 270.0 }, true);
    }

    // The same wall fixture covered by a black area is another symbol
    addBlockSymbol(page, QPointF(360.0, 60.0), 0.0, { 0.0 }, false);
    QPainterPath area;
    area.addRect(QRectF(363.0, 57.0, 4.0, 6.0));
    page.addPath(Qt::NoPen, Qt::black, area, false);
    addLine(page, { QPointF(400.0, 10.0), QPointF(500.0, 12.0) }, Qt::black, 1.0, false);

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    const std::vector<std::pair<QRectF, qreal>> samples = { { QRectF(60.5, 56.0, 10.0, 9.0), 60.0 },
                                                            { QRectF(57.0, 116.0, 14.0, 9.0), 120.0 },
                                                            { QRectF(49.0, 175.0, 22.0, 10.0), 180.0 },
                                                            { QRectF(49.0, 229.0, 22.0, 22.0), 240.0 } };
    for (const auto& [sampleRect, y] : samples)
    {
        const FixtureBlockFinder::Block block = FixtureBlockFinder::createBlock(drawing, sampleRect);
        QVERIFY(block.isValid());

        const FixtureBlockFinder::Result result = FixtureBlockFinder::find(block, drawing, FixtureBlockFinder::Settings(), nullptr);
        QCOMPARE(result.matches.size(), size_t(4));
        for (const FixtureBlockFinder::Match& match : result.matches)
        {
            QVERIFY(qAbs(match.center.y() - y) < 12.0);
            QVERIFY(match.center.x() < 300.0);
        }
        for (const FixtureBlockFinder::Match& match : result.otherSymbols)
        {
            QVERIFY(qAbs(match.center.y() - y) > 12.0);
        }
    }
}

void FixtureCountTest::blockFinderReplacedLines()
{
    // The switch of three symbols is drawn a little differently (as a small arc turned
    // and rounded by the plotter), three other symbols have no switch
    pdf::PDFPrecompiledPage page;
    for (int i = 0; i < 3; ++i)
    {
        const qreal x = 60.0 + 60.0 * i;
        addBlockSymbol(page, QPointF(x, 60.0), 90.0 * i, { 0.0 }, true);
        addBlockSymbol(page, QPointF(x, 120.0), 90.0 * i, { 0.0 }, true, false, 1.9);
        addBlockSymbol(page, QPointF(x, 180.0), 90.0 * i, { 0.0 }, true, false, 0.0);
    }

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    const FixtureBlockFinder::Block block = FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 56.0, 14.0, 9.0));
    QVERIFY(block.isValid());

    const FixtureBlockFinder::Result result = FixtureBlockFinder::find(block, drawing, FixtureBlockFinder::Settings(), nullptr);
    QCOMPARE(result.matches.size(), size_t(6));
    QCOMPARE(result.otherSymbols.size(), size_t(3));
    for (const FixtureBlockFinder::Match& match : result.matches)
    {
        QVERIFY(match.center.y() < 140.0);
        QVERIFY(match.score > 0.9);
    }
    for (const FixtureBlockFinder::Match& match : result.otherSymbols)
    {
        QVERIFY(match.center.y() > 160.0);
    }
}

void FixtureCountTest::blockFinderSimpleSymbols()
{
    // A dot, a cross, a part of a pattern and an empty place are not blocks
    pdf::PDFPrecompiledPage page;
    addCircle(page, QPointF(60.0, 60.0), 3.0);
    addCross(page, QPointF(120.0, 60.0));
    addDenseLines(page, QRectF(30.0, 130.0, 100.0, 60.0));

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    QVERIFY(!drawing.empty());
    QVERIFY(!FixtureBlockFinder::createBlock(drawing, QRectF(55.0, 55.0, 10.0, 10.0)).isValid());
    QVERIFY(!FixtureBlockFinder::createBlock(drawing, QRectF(115.0, 55.0, 10.0, 10.0)).isValid());
    QVERIFY(!FixtureBlockFinder::createBlock(drawing, QRectF(80.0, 150.0, 14.0, 9.0)).isValid());
    QVERIFY(!FixtureBlockFinder::createBlock(drawing, QRectF(300.0, 300.0, 10.0, 10.0)).isValid());
    QVERIFY(!FixtureBlockFinder::createBlock(FixtureBlockFinder::Drawing(), QRectF(55.0, 55.0, 10.0, 10.0)).isValid());

    const FixtureBlockFinder::Result result = FixtureBlockFinder::find(FixtureBlockFinder::Block(), drawing, FixtureBlockFinder::Settings(), nullptr);
    QVERIFY(result.matches.empty() && result.otherSymbols.empty());
}

void FixtureCountTest::blockFinderSampleRectangle()
{
    // A fixture at a wall drawn by short dashes as outlines, which are longer than the fixture
    pdf::PDFPrecompiledPage page;
    addBlockSymbol(page, QPointF(60.0, 60.0), 0.0, { 0.0 }, true);
    addLine(page, { QPointF(400.0, 10.0), QPointF(500.0, 12.0) }, Qt::black, 1.0, false);
    addLine(page, { QPointF(400.0, 20.0), QPointF(500.0, 22.0) }, Qt::black, 1.0, false);
    for (int i = 0; i < 4; ++i)
    {
        addLine(page, { QPointF(400.0, 30.0 + 5.0 * i), QPointF(500.0, 32.0) }, Qt::black, 1.0, false);
    }
    for (int i = 0; i < 12; ++i)
    {
        const qreal x = 57.0 + (i % 4) * 3.4;
        addLine(page, { QPointF(x, 65.5), QPointF(x + 3.0, 65.5), QPointF(x + 3.0, 66.0), QPointF(x, 66.0), QPointF(x, 65.5) }, Qt::black, 0.2, false);
    }

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    const FixtureBlockFinder::Block block = FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 56.0, 14.0, 9.0));
    QVERIFY(block.isValid());

    // The dashes are left out
    const FixtureBlockFinder::Block blockAtWall = FixtureBlockFinder::createBlock(drawing, QRectF(56.5, 54.5, 14.5, 12.0));
    QVERIFY(blockAtWall.isValid());
    QCOMPARE(blockAtWall.paths.size(), block.paths.size());
    QCOMPARE(blockAtWall.rect, block.rect);

    // The rectangle isn't drawn exactly around the symbol, its center can lie a little outside of the symbol
    const FixtureBlockFinder::Block shiftedBlock = FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 50.0, 14.0, 15.0));
    QVERIFY(shiftedBlock.isValid());
    QVERIFY(!shiftedBlock.rect.contains(QRectF(57.0, 50.0, 14.0, 15.0).center()));
    QCOMPARE(shiftedBlock.paths.size(), block.paths.size());

    // But it isn't somewhere else in the rectangle
    QVERIFY(!FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 30.0, 14.0, 35.0)).isValid());
}

void FixtureCountTest::blockFinderDrawnInOtherWay()
{
    // The lines of the arm of the last symbol are drawn as outlines of thick lines
    // after the other lines, the symbol before it has nothing at their places
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    for (int i = 0; i < 3; ++i)
    {
        addBlockSymbol(page, QPointF(60.0 + 60.0 * i, 60.0), 90.0 * i, { 0.0 }, true);
    }

    pdf::PDFPrecompiledPage symbolPage;
    addBlockSymbol(symbolPage, QPointF(0.0, 0.0), 0.0, { 0.0 }, true);
    const std::vector<pdf::PDFPrecompiledPage::VectorPath> paths = symbolPage.getVectorPaths();
    QCOMPARE(paths.size(), size_t(9));

    auto addIncompleteSymbol = [&](const QPointF& center, bool addOutlines)
    {
        for (int i = 0; i < 10; ++i)
        {
            addLine(page, { QPointF(400.0, center.y() + 3.0 * i), QPointF(500.0, center.y() + 2.0 * i) }, Qt::black, 1.0, false);
        }

        // The lines of the arm are the last two paths
        for (size_t i = 0; i < paths.size(); ++i)
        {
            QPainterPath path;
            path.addPolygon(QPolygonF(QList<QPointF>(paths[i].points.cbegin(), paths[i].points.cend())).translated(center));
            if (i < 7)
            {
                page.addPath(i == 1 ? QPen(Qt::NoPen) : QPen(Qt::black, i == 0 ? 0.36 : 1.0), i == 1 ? QBrush(Qt::white) : QBrush(Qt::NoBrush), path, false);
            }
        }
        if (addOutlines)
        {
            for (const size_t i : { size_t(7), size_t(8) })
            {
                const QRectF rect = QPolygonF(QList<QPointF>(paths[i].points.cbegin(), paths[i].points.cend())).translated(center).boundingRect().adjusted(0.0, -0.3, 0.0, 0.3);
                addLine(page, { rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft(), rect.topLeft() }, Qt::black, 0.1, false);
            }
        }
    };
    addIncompleteSymbol(QPointF(60.0, 140.0), false);
    addIncompleteSymbol(QPointF(120.0, 140.0), true);

    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    const FixtureBlockFinder::Block block = FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 56.0, 14.0, 9.0));
    QVERIFY(block.isValid());

    const FixtureBlockFinder::Result result = FixtureBlockFinder::find(block, drawing, FixtureBlockFinder::Settings(), nullptr);
    QCOMPARE(result.matches.size(), size_t(4));
    QCOMPARE(std::count_if(result.matches.cbegin(), result.matches.cend(), [](const FixtureBlockFinder::Match& match) { return match.score < 0.93; }), 1);
    QVERIFY(std::any_of(result.matches.cbegin(), result.matches.cend(), [](const FixtureBlockFinder::Match& match) { return match.score < 0.93 && QLineF(match.center, QPointF(125.0, 140.6)).length() < 2.0; }));
}

void FixtureCountTest::blockFinderDrawnPart()
{
    pdf::PDFPrecompiledPage page;
    addBlockSymbol(page, QPointF(60.0, 60.0), 0.0, { 0.0 }, true);
    const FixtureBlockFinder::Drawing drawing = FixtureBlockFinder::createDrawing(page);
    const FixtureBlockFinder::Block block = FixtureBlockFinder::createBlock(drawing, QRectF(57.0, 56.0, 14.0, 9.0));
    QVERIFY(block.isValid());

    // The same symbol with the lines in the opposite order, divided to segments and turned
    QTransform place;
    place.translate(200.0, 100.0);
    place.rotate(37.0);
    FixtureBlockFinder::Drawing segments;
    for (auto it = drawing.crbegin(); it != drawing.crend(); ++it)
    {
        for (size_t i = 1; i < it->points.size(); ++i)
        {
            FixtureBlockFinder::Path segment = *it;
            segment.points = { place.map(it->points[i]), place.map(it->points[i - 1]) };
            segments.push_back(segment);
        }
    }
    const FixtureBlockFinder::Lines lines(segments, 10.0);
    QCOMPARE(FixtureBlockFinder::getDrawnPart(block, lines, place), 1.0);
    QCOMPARE(FixtureBlockFinder::getDrawnPart(block, lines, place, true), 1.0);

    // The place found in an image is not accurate
    const QPointF center = place.map(block.rect.center());
    const QTransform inaccuratePlace = place * QTransform::fromTranslate(-center.x(), -center.y()) * QTransform().rotate(3.0) * QTransform::fromTranslate(center.x() + 0.7, center.y() - 0.5);
    QVERIFY(FixtureBlockFinder::getDrawnPart(block, lines, inaccuratePlace) > 0.9);
    QVERIFY(FixtureBlockFinder::getDrawnPart(block, lines, inaccuratePlace, true) < 0.9);

    // Nothing is drawn there, a half of the lines is drawn there, invalid symbol
    QCOMPARE(FixtureBlockFinder::getDrawnPart(block, lines, QTransform()), 0.0);
    const FixtureBlockFinder::Lines halfOfLines(FixtureBlockFinder::Drawing(segments.cbegin(), std::next(segments.cbegin(), 5)), 10.0);
    const double part = FixtureBlockFinder::getDrawnPart(block, halfOfLines, place);
    QVERIFY(part > 0.1 && part < 0.8);
    QCOMPARE(FixtureBlockFinder::getDrawnPart(FixtureBlockFinder::Block(), lines, place), 0.0);
}

void FixtureCountTest::findOnPageLookAlikeWithoutLines()
{
    // A fixture drawn by thick lines looks nearly as a black shape, so black shapes of
    // the same size (an arrowhead, a thick dash) are similar to it
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    const std::vector<QPointF> fixtures = { QPointF(60.0, 60.0), QPointF(140.0, 60.0), QPointF(220.0, 60.0) };
    const std::vector<QPointF> shapes = { QPointF(60.0, 140.0), QPointF(140.0, 140.0), QPointF(220.0, 140.0) };

    auto addThickSymbol = [&page](const QPointF& center)
    {
        const std::vector<QPointF> corners = { QPointF(-6.0, -2.5), QPointF(6.0, -2.5), QPointF(6.0, 2.5), QPointF(-6.0, 2.5), QPointF(-6.0, -2.5) };
        for (size_t i = 1; i < corners.size(); ++i)
        {
            addLine(page, { center + corners[i - 1], center + corners[i] }, Qt::black, 2.4, false);
        }
        addLine(page, { center + QPointF(-6.0, -2.5), center + QPointF(6.0, 2.5) }, Qt::black, 2.4, false);
        addLine(page, { center + QPointF(-6.0, 2.5), center + QPointF(6.0, -2.5) }, Qt::black, 2.4, false);
    };
    for (const QPointF& center : fixtures)
    {
        addThickSymbol(center);
        addLine(page, { QPointF(400.0, center.x()), QPointF(500.0, center.x()) }, Qt::black, 1.0, false);
    }
    for (const QPointF& center : shapes)
    {
        QPainterPath path;
        path.addRect(QRectF(center - QPointF(7.2, 3.7), QSizeF(14.4, 7.4)));
        page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), path, false);
    }

    const QRectF sampleRect(51.0, 54.0, 18.0, 12.0);
    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, sampleRect);
    QCOMPARE(countMatchesNear(matches, fixtures, 1.0), int(fixtures.size()));
    QCOMPARE(matches.size(), fixtures.size());

    FixtureSymbolFinder::Settings settings;
    settings.searchBlocks = false;
    settings.threshold = 0.6;
    const std::vector<FixtureSymbolFinder::Match> imageMatches = findOnPage(page, sampleRect, settings);
    QVERIFY(countMatchesNear(imageMatches, shapes, 1.0) > 0);
    settings.searchBlocks = true;
    const std::vector<FixtureSymbolFinder::Match> checkedMatches = findOnPage(page, sampleRect, settings);
    QCOMPARE(countMatchesNear(checkedMatches, shapes, 1.0), 0);
    QCOMPARE(countMatchesNear(checkedMatches, fixtures, 1.0), int(fixtures.size()));
}

void FixtureCountTest::findOnPageScannedSheet()
{
    // A sheet, which is a picture: the lines crossing the poles can't be removed
    const std::vector<QPointF> poles = { QPointF(60.0, 60.0), QPointF(160.0, 60.0), QPointF(260.0, 60.0), QPointF(360.0, 60.0), QPointF(460.0, 60.0) };
    const std::vector<QPointF> others = { QPointF(60.0, 200.0), QPointF(160.0, 200.0) };

    QImage sheet(1200, 800, QImage::Format_RGB32);
    sheet.fill(Qt::white);
    QPainter painter(&sheet);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(QTransform(2.0, 0.0, 0.0, -2.0, 0.0, 800.0));
    for (size_t i = 0; i < poles.size(); ++i)
    {
        painter.save();
        painter.translate(poles[i]);
        painter.rotate(90.0 * qreal(i));
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawEllipse(QPointF(-3.0, 0.0), 2.5, 2.5);
        painter.setPen(QPen(Qt::black, 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(-1.0, 0.0), QPointF(2.0, 0.0));
        painter.drawRect(QRectF(2.0, -2.5, 5.0, 5.0));
        if (i == 2 || i == 4)
        {
            painter.setPen(QPen(Qt::black, 1.6));
            painter.drawLine(QPointF(1.0, -20.0), QPointF(7.0, 20.0));
        }
        painter.restore();
    }
    painter.setBrush(Qt::black);
    painter.drawRect(QRectF(others[0] - QPointF(6.0, 2.5), QSizeF(12.0, 5.0)));
    painter.drawEllipse(others[1], 4.0, 4.0);
    painter.end();

    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    page.addSaveGraphicState();
    page.addSetWorldMatrix(QTransform::fromScale(600.0, 400.0));
    page.addImage(sheet);
    page.addRestoreGraphicState();

    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, QRectF(52.0, 54.0, 17.0, 12.0));
    QCOMPARE(countMatchesNear(matches, poles, 3.0), int(poles.size()));
    QCOMPARE(matches.size(), poles.size());

    // They are less similar than the symbols of a drawing have to be
    const double threshold = FixtureSymbolFinder::Settings().threshold;
    QVERIFY(std::any_of(matches.cbegin(), matches.cend(), [threshold](const FixtureSymbolFinder::Match& match) { return !FixtureSymbolFinder::isSimilar(match, threshold); }));
}

void FixtureCountTest::findOnPageBlocksOnDenseLines()
{
    // Wall fixtures on a loading dock and on blank paper, the same fixtures on poles
    // and a wall fixture drawn in another order of the lines (only its image is similar)
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());
    addDenseLines(page, QRectF(30.0, 30.0, 300.0, 100.0));
    const std::vector<QPointF> fixtures = { QPointF(60.0, 60.0), QPointF(120.0, 60.0), QPointF(180.0, 60.0), QPointF(240.0, 60.0), QPointF(60.0, 200.0), QPointF(120.0, 200.0) };
    std::vector<QPointF> centers;
    for (size_t i = 0; i < fixtures.size(); ++i)
    {
        const qreal angle = 90.0 * qreal(i);
        addBlockSymbol(page, fixtures[i], angle, { 0.0 }, false);
        QTransform transform;
        transform.rotate(angle);
        centers.push_back(fixtures[i] + transform.map(QPointF(5.45, 0.6)));
        addBlockSymbol(page, QPointF(60.0 + 60.0 * qreal(i), 280.0), angle, { 0.0 }, true);
    }

    const QRectF sampleRect(60.5, 56.0, 10.0, 9.0);
    const std::vector<FixtureSymbolFinder::Match> matches = findOnPage(page, sampleRect);
    QCOMPARE(countMatchesNear(matches, centers, 1.0), int(centers.size()));
    QCOMPARE(matches.size(), centers.size());

    // Angles in the image are clockwise
    const auto it = std::find_if(matches.cbegin(), matches.cend(), [&](const FixtureSymbolFinder::Match& match) { return QLineF(match.center, centers[1]).length() < 1.0; });
    QVERIFY(it != matches.cend());
    QVERIFY(!it->mirrored);
    QVERIFY(qAbs(std::remainder(it->angle - 270.0, 360.0)) < 2.0);

    // The image alone finds less of them, or also the fixtures on the poles
    FixtureSymbolFinder::Settings settings;
    settings.searchBlocks = false;
    const std::vector<FixtureSymbolFinder::Match> imageMatches = findOnPage(page, sampleRect, settings);
    QVERIFY(countMatchesNear(imageMatches, centers, 1.0) != int(centers.size()) || imageMatches.size() != centers.size());
}

void FixtureCountTest::vectorShapes()
{
    pdf::PDFPrecompiledPage page;
    page.addSetWorldMatrix(QTransform());

    // Cross of two paths, a square drawn by separate lines, two circles in one
    // path, a text and a line larger than the size
    addCross(page, QPointF(50, 50));
    addLine(page, { QPointF(100, 100), QPointF(110, 100), QPointF(110, 110), QPointF(100, 110), QPointF(100, 100) }, Qt::black, 0.5, true);
    QPainterPath circles;
    circles.addEllipse(QPointF(200, 200), 3.0, 3.0);
    circles.addEllipse(QPointF(300, 200), 3.0, 3.0);
    page.addPath(QPen(Qt::red, 0.5), QBrush(Qt::NoBrush), circles, false);
    QPainterPath text;
    text.addRect(QRectF(400, 100, 5, 5));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), text, true);
    addLine(page, { QPointF(10, 300), QPointF(500, 300) }, Qt::black, 0.5, false);

    const pdf::PDFPrecompiledPage::VectorShapes shapes = page.getVectorShapes(20.0);
    QCOMPARE(shapes.size(), size_t(4));

    auto findShape = [&shapes](QPointF center)
    {
        auto it = std::find_if(shapes.cbegin(), shapes.cend(), [center](const pdf::PDFPrecompiledPage::VectorShape& shape) { return QLineF(shape.center, center).length() < 0.1; });
        return it != shapes.cend() ? *it : pdf::PDFPrecompiledPage::VectorShape();
    };

    const pdf::PDFPrecompiledPage::VectorShape cross = findShape(QPointF(50, 50));
    QVERIFY(cross.isCross);
    QCOMPARE(cross.subpaths.size(), size_t(2));
    QVERIFY(qAbs(cross.length - 10.0) < 0.01);

    const pdf::PDFPrecompiledPage::VectorShape square = findShape(QPointF(105, 105));
    QVERIFY(!square.isCross);
    QVERIFY(!square.isLine);
    QCOMPARE(square.subpaths.size(), size_t(4));
    QVERIFY(qAbs(square.length - 40.0) < 0.01);

    const pdf::PDFPrecompiledPage::VectorShape circle = findShape(QPointF(200, 200));
    QCOMPARE(circle.subpaths.size(), size_t(1));
    QCOMPARE(QColor(circle.style.penColor), QColor(Qt::red));
    QVERIFY(qAbs(circle.length - findShape(QPointF(300, 200)).length) < 0.01);

    // Only the shapes are removed, the copy of the page is not changed
    pdf::PDFPrecompiledPage cleanPage = page;
    cleanPage.removeVectorShapes({ cross, circle });
    auto isInkAt = [](const pdf::PDFPrecompiledPage& drawnPage, int x, int y)
    {
        QImage image(600, 400, QImage::Format_Grayscale8);
        image.fill(Qt::white);
        QPainter painter(&image);
        drawnPage.draw(&painter, QRectF(0, 0, 600, 400), QTransform(), pdf::PDFRenderer::None, 1.0);
        painter.end();

        for (int dy = -1; dy <= 1; ++dy)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (qGray(image.pixel(x + dx, y + dy)) < 250)
                {
                    return true;
                }
            }
        }
        return false;
    };
    QVERIFY(isInkAt(page, 50, 50));
    QVERIFY(isInkAt(page, 203, 200));
    QVERIFY(!isInkAt(cleanPage, 50, 50));
    QVERIFY(!isInkAt(cleanPage, 203, 200));
    QVERIFY(isInkAt(cleanPage, 303, 200));
    QVERIFY(isInkAt(cleanPage, 105, 100));
    QVERIFY(isInkAt(cleanPage, 402, 102));
    QVERIFY(isInkAt(cleanPage, 250, 300));
    QCOMPARE(cleanPage.getVectorShapes(20.0).size(), size_t(2));
}

void FixtureCountTest::findLargeSample()
{
    // A large sample in an image is confirmed in a reduced image
    QImage image(1600, 900, QImage::Format_RGB32);
    image.fill(Qt::white);
    const std::vector<std::pair<QPointF, qreal>> fixtures = { { QPointF(250, 250), 0.0 }, { QPointF(800, 300), 40.0 }, { QPointF(1300, 600), 200.0 } };

    {
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        for (const auto& fixture : fixtures)
        {
            painter.save();
            painter.translate(fixture.first);
            painter.rotate(fixture.second);
            painter.scale(4.0, 4.0);
            drawFixtureSymbol(painter, QPointF(0, 0), 0.0);
            painter.restore();
        }
    }

    // Matches are reported at the center of the ink of the sample, which is
    // not the origin of the symbol
    const QRect sampleRect(150, 150, 240, 140);
    const QImage grayImage = image.convertToFormat(QImage::Format_Grayscale8);
    const QPointF offset = QRectF(FixtureSymbolFinder::getInkBoundingRect(grayImage, sampleRect)).center() - fixtures.front().first;
    std::vector<QPointF> points;
    for (const auto& fixture : fixtures)
    {
        QTransform rotation;
        rotation.rotate(fixture.second);
        points.push_back(fixture.first + rotation.map(offset));
    }

    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::find(image, sampleRect, FixtureSymbolFinder::Settings());
    QCOMPARE(countMatchesNear(matches, points, 12.0), int(points.size()));
    QCOMPARE(matches.size(), points.size());
}

std::vector<QPointF> FixtureCountTest::getSetFixturePositions(int pageIndex)
{
    // Positions in the page coordinates (y axis up) of the sheet 1224 x 792 pt
    if (pageIndex < 2)
    {
        return { QPointF(150, 600), QPointF(400, 600), QPointF(650, 400), QPointF(900, 200) };
    }
    return { };
}

std::shared_ptr<const PDFDocument> FixtureCountTest::createPlanSet()
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter writer(&buffer);
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QSizeF(1224, 792), QPageSize::Point));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));

        QPainter painter(&writer);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal angles[] = { 0.0, 90.0, 33.0, 180.0 };
        for (int pageIndex = 0; pageIndex < 3; ++pageIndex)
        {
            if (pageIndex > 0)
            {
                writer.newPage();
            }

            const std::vector<QPointF> positions = getSetFixturePositions(pageIndex);
            for (size_t i = 0; i < positions.size(); ++i)
            {
                // Symbols of 36 x 27 pt, the painter has the y axis down
                painter.save();
                painter.translate(positions[i].x(), 792 - positions[i].y());
                painter.scale(0.75, 0.75);
                drawFixtureSymbol(painter, QPointF(0, 0), angles[i % std::size(angles)]);
                painter.restore();
            }

            for (int i = 0; i < 3; ++i)
            {
                painter.save();
                painter.translate(300 + 250 * i + 40 * pageIndex, 792 - 100);
                painter.scale(0.5, 0.5);
                drawOtherSymbol(painter, QPointF(0, 0));
                painter.restore();
            }
        }
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    PDFDocument document = reader.readFromBuffer(buffer.data());
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return nullptr;
    }
    return std::make_shared<const PDFDocument>(std::move(document));
}

FixtureSimilarSearch::Job FixtureCountTest::createSetJob(const std::shared_ptr<const PDFDocument>& document)
{
    FixtureSimilarSearch::Job job;
    job.document = document;
    job.samplePageIndex = 0;
    const QPointF sampleCenter = getSetFixturePositions(0).front();
    job.sampleRect = QRectF(sampleCenter - QPointF(24, 18), QSizeF(48, 36));
    job.pageIndices = { 0, 1, 2 };
    job.features = pdf::PDFRenderer::getDefaultFeatures();
    job.features.setFlag(pdf::PDFRenderer::DisplayAnnotations, false);
    return job;
}

void FixtureCountTest::preparedSampleSameAsSinglePage()
{
    const std::shared_ptr<const PDFDocument> document = createPlanSet();
    QVERIFY(document);
    const FixtureSimilarSearch::Job job = createSetJob(document);

    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity optionalContentActivity(document.get(), pdf::OCUsage::View, nullptr);
    pdf::PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(document.get()), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    pdf::PDFCMSGeneric cms;
    pdf::PDFRenderer renderer(document.get(), &fontCache, &iccProfileCache, &cms, &optionalContentActivity, job.features, pdf::PDFMeshQualitySettings());
    pdf::PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, 0);
    const PDFPage* page = document->getCatalog()->getPage(0);

    // The search of the prepared sample on its own sheet is the search of the sheet
    const std::vector<FixtureSymbolFinder::Match> single = FixtureSymbolFinder::findOnPage(compiledPage, page, job.sampleRect, job.features, job.settings);
    const FixtureSymbolFinder::Sample sample = FixtureSymbolFinder::prepareSample(compiledPage, page, job.sampleRect, job.features, job.settings);
    QVERIFY(sample.isValid());
    const std::vector<FixtureSymbolFinder::Match> prepared = FixtureSymbolFinder::findOnPage(sample, compiledPage, page, job.features, job.settings, nullptr);
    QCOMPARE(prepared.size(), single.size());
    for (size_t i = 0; i < single.size(); ++i)
    {
        QCOMPARE(prepared[i].center, single[i].center);
        QCOMPARE(prepared[i].score, single[i].score);
    }
    QVERIFY(countMatchesNear(single, getSetFixturePositions(0), 8.0) >= 3);
    QCOMPARE(countMatchesNear(single, getSetFixturePositions(0), 8.0), int(single.size()));

    // Empty rectangle has no sample
    QVERIFY(!FixtureSymbolFinder::prepareSample(compiledPage, page, QRectF(1000, 700, 10, 10), job.features, job.settings).isValid());
    QVERIFY(FixtureSymbolFinder::findOnPage(FixtureSymbolFinder::Sample(), compiledPage, page, job.features, job.settings, nullptr).empty());
}

void FixtureCountTest::similarSearchAllSheets()
{
    const std::shared_ptr<const PDFDocument> document = createPlanSet();
    QVERIFY(document);

    std::vector<std::pair<int, int>> progress;
    const FixtureSimilarSearch::Result result = FixtureSimilarSearch::run(createSetJob(document), nullptr, [&](int searched, int count) { progress.emplace_back(searched, count); });
    QVERIFY(result.isSampleValid);
    QVERIFY(!result.isCancelled);
    QCOMPARE(result.pageCount, 3);
    QCOMPARE(result.pages.size(), size_t(3));

    // The same drawing on the second sheet gives the same symbols as on the sheet
    // of the sample, the downlights are not found
    for (int i = 0; i < 3; ++i)
    {
        QCOMPARE(result.pages[i].pageIndex, PDFInteger(i));
    }
    const std::vector<QPointF>& sampleSheetCenters = result.pages[0].centers;
    QVERIFY(sampleSheetCenters.size() >= 3);
    QCOMPARE(result.pages[1].centers, sampleSheetCenters);
    QVERIFY(result.pages[2].centers.empty());
    for (const QPointF& center : sampleSheetCenters)
    {
        const std::vector<QPointF> truth = getSetFixturePositions(0);
        QVERIFY(std::any_of(truth.cbegin(), truth.cend(), [&](const QPointF& point) { return QLineF(center, point).length() < 8.0; }));
    }

    // Progress before each sheet and at the end
    QCOMPARE(progress.front(), std::make_pair(0, 3));
    QCOMPARE(progress.back(), std::make_pair(3, 3));

    // The sheet of the sample first, then the other sheets in the given order
    FixtureSimilarSearch::Job job = createSetJob(document);
    job.samplePageIndex = 1;
    job.sampleRect = QRectF(getSetFixturePositions(1).front() - QPointF(24, 18), QSizeF(48, 36));
    job.pageIndices = { 1, 0, 2, 7 };
    const FixtureSimilarSearch::Result otherResult = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QVERIFY(otherResult.isSampleValid);
    QCOMPARE(otherResult.pages.size(), size_t(3)); // invalid page 7 skipped
    QCOMPARE(otherResult.pages[0].pageIndex, PDFInteger(1));
    QCOMPARE(otherResult.pages[1].pageIndex, PDFInteger(0));
    QCOMPARE(otherResult.pages[0].centers, otherResult.pages[1].centers);
    QCOMPARE(otherResult.pages[0].centers, sampleSheetCenters);
    QVERIFY(otherResult.pages[2].centers.empty());

    // No symbol in the rectangle
    job.sampleRect = QRectF(1000, 700, 10, 10);
    QVERIFY(!FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback()).isSampleValid);
}

void FixtureCountTest::similarSearchCancelled()
{
    const std::shared_ptr<const PDFDocument> document = createPlanSet();
    QVERIFY(document);

    // Cancelled before the start - nothing is found
    FixtureCountTestOperationControl control;
    control.cancelled = true;
    FixtureSimilarSearch::Result result = FixtureSimilarSearch::run(createSetJob(document), &control, FixtureSimilarSearch::ProgressCallback());
    QVERIFY(result.isCancelled);
    QVERIFY(result.pages.empty());

    // Cancelled after the first sheet - only the complete sheet is reported
    control.cancelled = false;
    result = FixtureSimilarSearch::run(createSetJob(document), &control, [&](int searched, int) { control.cancelled = searched >= 1; });
    QVERIFY(result.isSampleValid);
    QVERIFY(result.isCancelled);
    QCOMPARE(result.pages.size(), size_t(1));
    QVERIFY(result.pages[0].centers.size() >= 3);

    // Cancelled search of a sheet returns nothing
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity optionalContentActivity(document.get(), pdf::OCUsage::View, nullptr);
    pdf::PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(document.get()), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    pdf::PDFCMSGeneric cms;
    const FixtureSimilarSearch::Job job = createSetJob(document);
    pdf::PDFRenderer renderer(document.get(), &fontCache, &iccProfileCache, &cms, &optionalContentActivity, job.features, pdf::PDFMeshQualitySettings());
    pdf::PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, 0);
    const PDFPage* page = document->getCatalog()->getPage(0);
    const FixtureSymbolFinder::Sample sample = FixtureSymbolFinder::prepareSample(compiledPage, page, job.sampleRect, job.features, job.settings);
    control.cancelled = true;
    QVERIFY(FixtureSymbolFinder::findOnPage(sample, compiledPage, page, job.features, job.settings, &control).empty());
}

void FixtureCountTest::similarSearchInWorkerThread()
{
    const std::shared_ptr<const PDFDocument> document = createPlanSet();
    QVERIFY(document);

    FixtureSimilarSearch search(nullptr);
    QSignalSpy finishedSpy(&search, &FixtureSimilarSearch::finished);
    QSignalSpy progressSpy(&search, &FixtureSimilarSearch::progressChanged);

    QVERIFY(search.start(createSetJob(document)));
    QVERIFY(search.isRunning());
    QVERIFY(!search.start(createSetJob(document))); // one search at a time
    QVERIFY(finishedSpy.wait(60000));
    QVERIFY(!search.isRunning());
    QCOMPARE(search.getResult().pages.size(), size_t(3));
    QCOMPARE(search.getResult().pages[1].centers, search.getResult().pages[0].centers);
    QVERIFY(!search.getResult().pages[1].centers.empty());
    QVERIFY(!progressSpy.isEmpty());
    QCOMPARE(progressSpy.last().at(0).toInt(), 3);

    // Cancelled search finishes too
    finishedSpy.clear();
    QVERIFY(search.start(createSetJob(document)));
    search.cancel();
    QVERIFY(finishedSpy.wait(60000));
    QVERIFY(search.getResult().isCancelled);
    QVERIFY(search.getResult().pages.size() < 3);

    // Destroyed while searching - waits for the worker
    {
        FixtureSimilarSearch runningSearch(nullptr);
        QVERIFY(runningSearch.start(createSetJob(document)));
    }
}

void FixtureCountTest::tinySampleOnDenseSheet()
{
    // A dense sheet (hatching of short strokes over the whole ARCH D sheet) and a
    // sample of 6 pt: the coarse search runs over an image of millions of pixels,
    // it must stay fast and it must be cancellable
    pdf::PDFPrecompiledPage compiledPage;
    QRandomGenerator random(7);
    QPainterPath hatch;
    for (int i = 0; i < 600000; ++i)
    {
        const QPointF point(36 + random.bounded(2520.0), 36 + random.bounded(1656.0));
        const qreal angle = random.bounded(M_PI);
        const qreal length = 2.0 + random.bounded(4.0);
        hatch.moveTo(point);
        hatch.lineTo(point + QPointF(std::cos(angle), std::sin(angle)) * length);
    }
    compiledPage.addPath(QPen(Qt::black, 0.4), Qt::NoBrush, hatch, false);

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFDocument document = builder.build();
    const PDFPage* page = document.getCatalog()->getPage(0);

    const QRectF sampleRect(1000, 900, 6, 6);
    pdf::PDFRenderer::Features features = pdf::PDFRenderer::getDefaultFeatures();

    QElapsedTimer timer;
    timer.start();
    const std::vector<FixtureSymbolFinder::Match> matches = FixtureSymbolFinder::findOnPage(compiledPage, page, sampleRect, features, FixtureSymbolFinder::Settings());
    const qint64 time = timer.elapsed();
    qInfo().noquote() << QString("Tiny sample on a dense sheet: %1 matches in %2 ms").arg(matches.size()).arg(time);

    // Cancelled search stops quickly
    FixtureCountTestOperationControl control;
    const FixtureSymbolFinder::Sample sample = FixtureSymbolFinder::prepareSample(compiledPage, page, sampleRect, features, FixtureSymbolFinder::Settings());
    control.cancelled = true;
    timer.restart();
    QVERIFY(FixtureSymbolFinder::findOnPage(sample, compiledPage, page, features, FixtureSymbolFinder::Settings(), &control).empty());
    QVERIFY(timer.elapsed() < 2000);
}

void FixtureCountTest::fixtureTags()
{
    QVERIFY(FixtureTag::isTag("A"));
    QVERIFY(FixtureTag::isTag("B2"));
    QVERIFY(FixtureTag::isTag("SA-1"));
    QVERIFY(FixtureTag::isTag("1A"));
    QVERIFY(FixtureTag::isTag("P1/2"));
    QVERIFY(!FixtureTag::isTag(QString()));
    QVERIFY(!FixtureTag::isTag("2.5"));     // light level
    QVERIFY(!FixtureTag::isTag("12"));      // mounting height
    QVERIFY(!FixtureTag::isTag("Ab"));      // ordinary word
    QVERIFY(!FixtureTag::isTag("-A"));
    QVERIFY(!FixtureTag::isTag("A B"));
    QVERIFY(!FixtureTag::isTag("ABCDEFGHI")); // too long

    FixtureTag::Tags tags;
    tags.push_back({ "A", QPointF(110, 100), 8.0 });
    tags.push_back({ "B", QPointF(200, 100), 8.0 });
    tags.push_back({ "C", QPointF(104, 110), 4.0 });

    // The nearest tag within its distance from the edge of the symbol
    QCOMPARE(FixtureTag::findTag(tags, QPointF(100, 100), 4.0), QString("A"));
    QCOMPARE(FixtureTag::findTag(tags, QPointF(197, 100), 4.0), QString("B"));
    QCOMPARE(FixtureTag::findTag(tags, QPointF(103, 104), 1.0), QString("C"));
    QVERIFY(FixtureTag::findTag(tags, QPointF(150, 100), 4.0).isEmpty());
    QVERIFY(FixtureTag::findTag(FixtureTag::Tags(), QPointF(100, 100), 4.0).isEmpty());

    // A long tag is measured to its text, not to its center
    FixtureTag::Tags longTags;
    longTags.push_back({ "SL2BHS", QPointF(130, 100), 8.0, QPointF(20, 0) });
    QCOMPARE(FixtureTag::findTag(longTags, QPointF(100, 100), 4.0), QString("SL2BHS"));
    QVERIFY(FixtureTag::findTag(longTags, QPointF(100, 140), 4.0).isEmpty());

    // A road name passing the symbol does not beat the short tag next to it
    longTags.push_back({ "R-717", QPointF(125, 108), 8.0, QPointF(30, 0) });
    longTags.push_back({ "A", QPointF(110, 100), 8.0, QPointF(3, 0) });
    QCOMPARE(FixtureTag::findTag(longTags, QPointF(100, 100), 4.0), QString("A"));
    QVERIFY(FixtureTag::isSameTag("sa-1", "SA-1"));
    QVERIFY(!FixtureTag::isSameTag("A", "A1"));
}

std::vector<QPointF> FixtureCountTest::getTaggedPositions(QChar tag)
{
    if (tag == QChar('A'))
    {
        return { QPointF(150, 600), QPointF(300, 550), QPointF(450, 640), QPointF(600, 500), QPointF(250, 300), QPointF(700, 250) };
    }
    return { QPointF(200, 450), QPointF(500, 350), QPointF(850, 600), QPointF(900, 200) };
}

std::shared_ptr<const PDFDocument> FixtureCountTest::createTaggedSheet(bool withUntaggedDot)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    {
        QPdfWriter writer(&buffer);
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QSizeF(1224, 792), QPageSize::Point));
        writer.setPageMargins(QMarginsF(0, 0, 0, 0));

        QPainter painter(&writer);
        painter.setRenderHint(QPainter::Antialiasing);
        QFont tagFont("Helvetica");
        tagFont.setPixelSize(8);
        QFont valueFont("Courier");
        valueFont.setPixelSize(5);

        auto drawDot = [&](QPointF position, const QString& tag)
        {
            // Painter has the y axis down
            const QPointF center(position.x(), 792 - position.y());
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::black);
            painter.drawEllipse(center, 4.0, 4.0);

            // Tag right of the dot, a light level of the grid over it
            painter.setPen(Qt::black);
            painter.setFont(tagFont);
            if (!tag.isEmpty())
            {
                painter.drawText(center + QPointF(6, 3), tag);
            }
            painter.setFont(valueFont);
            painter.drawText(center + QPointF(2, 5), "2.5");
            painter.drawText(center + QPointF(10, 1), "1.7");
        };

        for (const QPointF& position : getTaggedPositions('A'))
        {
            drawDot(position, "A");
        }
        for (const QPointF& position : getTaggedPositions('B'))
        {
            drawDot(position, "B");
        }

        if (withUntaggedDot)
        {
            drawDot(getUntaggedPosition(), QString());
        }

        // Dot A partially covered by a short bar (smaller than the symbol, so it is not removed)
        drawDot(getCoveredTaggedPosition(), "A");
        const QPointF coveredCenter(getCoveredTaggedPosition().x(), 792 - getCoveredTaggedPosition().y());
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawRect(QRectF(coveredCenter + QPointF(-4, 2.5), QSizeF(8, 1.5)));
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    PDFDocument document = reader.readFromBuffer(buffer.data());
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        return nullptr;
    }
    return std::make_shared<const PDFDocument>(std::move(document));
}

void FixtureCountTest::similarSearchSameTag()
{
    const std::shared_ptr<const PDFDocument> document = createTaggedSheet();
    QVERIFY(document);

    FixtureSimilarSearch::Job job;
    job.document = document;
    job.samplePageIndex = 0;
    const QPointF sampleCenter = getTaggedPositions('A').front();
    job.sampleRect = QRectF(sampleCenter - QPointF(5, 5), QSizeF(10, 10));
    job.pageIndices = { 0 };
    job.features = pdf::PDFRenderer::getDefaultFeatures();
    job.features.setFlag(pdf::PDFRenderer::DisplayAnnotations, false);

    auto countNear = [](const std::vector<QPointF>& centers, const std::vector<QPointF>& points)
    {
        return int(std::count_if(points.cbegin(), points.cend(), [&](const QPointF& point)
        {
            return std::any_of(centers.cbegin(), centers.cend(), [&](const QPointF& center) { return QLineF(center, point).length() < 3.0; });
        }));
    };

    std::vector<QPointF> truthA = getTaggedPositions('A');
    const std::vector<QPointF> truthB = getTaggedPositions('B');

    // Without the tags, the dots of both types are found, the covered dot is not similar enough
    job.matchTag = false;
    FixtureSimilarSearch::Result result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QVERIFY(result.isSampleValid);
    QVERIFY(result.sampleTag.isEmpty());
    QCOMPARE(result.pages.size(), size_t(1));
    QCOMPARE(countNear(result.pages[0].centers, truthA), int(truthA.size()));
    QCOMPARE(countNear(result.pages[0].centers, truthB), int(truthB.size()));
    QCOMPARE(countNear(result.pages[0].centers, { getCoveredTaggedPosition() }), 0);
    QCOMPARE(result.pages[0].otherTagCount, 0);

    // With the tags, only the dots A are found (the tag is read without the light
    // levels drawn over it), also the covered one
    job.matchTag = true;
    result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QCOMPARE(result.sampleTag, QString("A"));
    QCOMPARE(result.pages.size(), size_t(1));
    truthA.push_back(getCoveredTaggedPosition());
    QCOMPARE(countNear(result.pages[0].centers, truthA), int(truthA.size()));
    QCOMPARE(countNear(result.pages[0].centers, truthB), 0);
    QCOMPARE(result.pages[0].centers.size(), truthA.size());
    QCOMPARE(result.pages[0].otherTagCount, int(truthB.size()));

    // Sample B
    job.sampleRect = QRectF(truthB.front() - QPointF(5, 5), QSizeF(10, 10));
    result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QCOMPARE(result.sampleTag, QString("B"));
    QCOMPARE(countNear(result.pages[0].centers, truthB), int(truthB.size()));
    QCOMPARE(result.pages[0].centers.size(), truthB.size());

    // Samples A and B together: each dot is found once, in the group of its tag,
    // and no look-alike is skipped, because the other group finds it
    job.sampleRect = QRectF(sampleCenter - QPointF(5, 5), QSizeF(10, 10));
    job.additionalSampleRects = { QRectF(truthB.front() - QPointF(5, 5), QSizeF(10, 10)) };
    result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QVERIFY(result.isSampleValid);
    QCOMPARE(result.invalidSampleCount, 0);
    QCOMPARE(result.groupTags, std::vector<QString>({ QString("A"), QString("B") }));
    QCOMPARE(result.pages.size(), size_t(1));
    const FixtureSimilarSearch::PageResult& pageResult = result.pages[0];
    QCOMPARE(pageResult.centers.size(), truthA.size() + truthB.size());
    QCOMPARE(pageResult.groups.size(), pageResult.centers.size());
    QCOMPARE(pageResult.otherTagCount, 0);
    std::vector<QPointF> centersA;
    std::vector<QPointF> centersB;
    for (size_t i = 0; i < pageResult.centers.size(); ++i)
    {
        (pageResult.groups[i] == 0 ? centersA : centersB).push_back(pageResult.centers[i]);
    }
    QCOMPARE(countNear(centersA, truthA), int(truthA.size()));
    QCOMPARE(countNear(centersB, truthB), int(truthB.size()));

    // Two samples of the same kind without the tags: the clean dot and the covered
    // dot form one group, so also the covered dot is found
    job.matchTag = false;
    job.additionalSampleRects = { QRectF(getCoveredTaggedPosition() - QPointF(5, 5), QSizeF(10, 10)) };
    result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QCOMPARE(result.groupTags.size(), size_t(1));
    QCOMPARE(countNear(result.pages[0].centers, truthA), int(truthA.size()));
    QCOMPARE(countNear(result.pages[0].centers, truthB), int(truthB.size()));

    // An empty rectangle is reported as invalid, the valid sample is still searched
    job.matchTag = true;
    job.additionalSampleRects = { QRectF(QPointF(1, 1), QSizeF(1, 1)) };
    result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QVERIFY(result.isSampleValid);
    QCOMPARE(result.invalidSampleCount, 1);
    QCOMPARE(result.pages[0].centers.size(), truthA.size());
}

void FixtureCountTest::similarSearchUntaggedSampleFirst()
{
    // The first sample is a dot, whose rectangle finds no tag, the second one is a dot
    // with the tag B: the dots with the tag B belong to the group B, not to the group
    // of the sample drawn first
    const std::shared_ptr<const PDFDocument> document = createTaggedSheet(true);
    QVERIFY(document);

    FixtureSimilarSearch::Job job;
    job.document = document;
    job.samplePageIndex = 0;
    job.sampleRect = QRectF(getUntaggedPosition() - QPointF(5, 5), QSizeF(10, 10));
    const std::vector<QPointF> truthB = getTaggedPositions('B');
    job.additionalSampleRects = { QRectF(truthB.front() - QPointF(5, 5), QSizeF(10, 10)) };
    job.pageIndices = { 0 };
    job.features = pdf::PDFRenderer::getDefaultFeatures();
    job.features.setFlag(pdf::PDFRenderer::DisplayAnnotations, false);

    const FixtureSimilarSearch::Result result = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
    QCOMPARE(result.groupTags, std::vector<QString>({ QString(), QString("B") }));
    QCOMPARE(result.pages.size(), size_t(1));

    const FixtureSimilarSearch::PageResult& pageResult = result.pages[0];
    QCOMPARE(pageResult.groups.size(), pageResult.centers.size());
    int countB = 0;
    for (size_t i = 0; i < pageResult.centers.size(); ++i)
    {
        const bool isB = std::any_of(truthB.cbegin(), truthB.cend(), [&](const QPointF& point) { return QLineF(point, pageResult.centers[i]).length() < 3.0; });
        QCOMPARE(pageResult.groups[i], isB ? 1 : 0);
        countB += isB ? 1 : 0;
    }
    QCOMPARE(countB, int(truthB.size()));
}

void FixtureCountTest::countedSymbols()
{
    const FixtureType type = FixtureType::createDefaultType(0);
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 500));
    FixtureCountEditor::createMarker(&builder, page, QPointF(102, 100), 12.0, type);
    FixtureCountEditor::createMarker(&builder, page, QPointF(300, 101), 12.0, type);
    FixtureCountEditor::createMarker(&builder, page, QPointF(300, 99), 12.0, type);
    FixtureCountEditor::createMarker(&builder, page, QPointF(408, 100), 12.0, type);
    FixtureCountEditor::createMarker(&builder, page, QPointF(411, 100), 12.0, type);
    const PDFDocument document = builder.build();
    const FixtureCountData data = FixtureCountData::scan(&document);
    QCOMPARE(data.getMarkers().size(), size_t(5));

    // One marker counts one fixture: the fixture 20 points from a counted one was
    // skipped, when the sample rectangle was drawn loosely
    QCOMPARE(data.findCountedSymbols(0, { QPointF(100, 100), QPointF(120, 100), QPointF(200, 100) }, 30.0), std::vector<bool>({ true, false, false }));

    // Two markers on one symbol (a pole and its head) do not count the neighbour
    QCOMPARE(data.findCountedSymbols(0, { QPointF(320, 100), QPointF(300, 100) }, 30.0), std::vector<bool>({ false, true }));

    // Two fixtures counted by inaccurate clicks have a marker each
    QCOMPARE(data.findCountedSymbols(0, { QPointF(400, 100), QPointF(420, 100) }, 15.0), std::vector<bool>({ true, true }));

    // Another page, no symbols
    QCOMPARE(data.findCountedSymbols(1, { QPointF(100, 100) }, 30.0), std::vector<bool>({ false }));
    QVERIFY(data.findCountedSymbols(0, { }, 30.0).empty());
}

void FixtureCountTest::typesOfOtherTabs()
{
    auto createType = [](const char* name)
    {
        FixtureType type = FixtureType::createDefaultType(0);
        type.name = QString::fromLatin1(name);
        return type;
    };
    auto getNames = [](const FixtureTypes& types)
    {
        QStringList names;
        for (const FixtureType& type : types)
        {
            names << type.name;
        }
        return names;
    };

    // Both tabs have loaded A and B, the other tab has added C, this tab adds D
    QCOMPARE(getNames(FixtureType::mergeStoredTypes({ createType("A"), createType("B"), createType("D") }, { createType("A"), createType("B"), createType("C") }, { "A", "B" })),
             QStringList({ "A", "B", "D", "C" }));

    // This tab removes B (or renames it to E), the type C of the other tab stays
    QCOMPARE(getNames(FixtureType::mergeStoredTypes({ createType("A"), createType("E") }, { createType("A"), createType("B"), createType("C") }, { "A", "B" })),
             QStringList({ "A", "E", "C" }));

    // The same type added in both tabs is stored once
    QCOMPARE(getNames(FixtureType::mergeStoredTypes({ createType("A"), createType("C") }, { createType("A"), createType("C") }, { "A" })), QStringList({ "A", "C" }));
}

void FixtureCountTest::realDocumentBenchmark()
{
    // Precision and recall of the search on real sheets. The cases are described
    // by a JSON file: { "cases": [ { "name", "file", "page" (from 0), "sample":
    // [x1, y1, x2, y2], "truth": [[x, y], ...], "ignore": [[x1, y1, x2, y2], ...],
    // "tolerance" } ] } in the page coordinates. Matches inside the ignored
    // rectangles (legends, schedules) are neither right nor wrong.
    const QString benchmarkFileName = qEnvironmentVariable("PDF4QT_FIXTURE_FINDER_BENCHMARK");
    if (benchmarkFileName.isEmpty())
    {
        QSKIP("Set PDF4QT_FIXTURE_FINDER_BENCHMARK to a JSON file with the cases");
    }

    QFile benchmarkFile(benchmarkFileName);
    QVERIFY(benchmarkFile.open(QIODevice::ReadOnly));
    const QJsonObject benchmark = QJsonDocument::fromJson(benchmarkFile.readAll()).object();
    const QString directory = QFileInfo(benchmarkFileName).absolutePath();

    auto toRect = [](const QJsonValue& value)
    {
        const QJsonArray array = value.toArray();
        return QRectF(QPointF(array.at(0).toDouble(), array.at(1).toDouble()), QPointF(array.at(2).toDouble(), array.at(3).toDouble())).normalized();
    };

    QJsonArray dump;
    int totalTruePositives = 0;
    int totalFalsePositives = 0;
    int totalFalseNegatives = 0;
    qint64 totalTime = 0;

    for (const QJsonValue& caseValue : benchmark.value("cases").toArray())
    {
        const QJsonObject caseObject = caseValue.toObject();
        const QString fileName = QDir(directory).absoluteFilePath(caseObject.value("file").toString());
        const PDFInteger pageIndex = caseObject.value("page").toInt();

        pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        const pdf::PDFDocument document = reader.readFromFile(fileName);
        QVERIFY2(reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK, qPrintable(fileName));

        pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        pdf::PDFICCProfileCache iccProfileCache;
        pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
        pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(&document), &optionalContentActivity);
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);
        // Color management of the editor (PDF4QT_FIXTURE_FINDER_BENCHMARK_CMS=1) or the generic one
        pdf::PDFCMSManager cmsManager(nullptr);
        cmsManager.setDocument(&document);
        pdf::PDFCMSPointer cms(new pdf::PDFCMSGeneric());
        if (qEnvironmentVariable("PDF4QT_FIXTURE_FINDER_BENCHMARK_CMS") == "1")
        {
            cms = cmsManager.getCurrentCMS();
        }

        pdf::PDFRenderer::Features features = pdf::PDFRenderer::getDefaultFeatures();
        features.setFlag(pdf::PDFRenderer::DisplayAnnotations, false);
        pdf::PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, features, pdf::PDFMeshQualitySettings());
        pdf::PDFPrecompiledPage compiledPage;
        renderer.compile(&compiledPage, size_t(pageIndex));
        const pdf::PDFPage* page = document.getCatalog()->getPage(pageIndex);
        QVERIFY(page);

        // One sample ("sample") or more samples ("samples", searched together)
        std::vector<QRectF> sampleRects;
        if (caseObject.contains("samples"))
        {
            for (const QJsonValue& value : caseObject.value("samples").toArray())
            {
                sampleRects.push_back(toRect(value));
            }
        }
        else
        {
            sampleRects.push_back(toRect(caseObject.value("sample")));
        }
        QVERIFY(!sampleRects.empty());
        const QRectF sampleRect = sampleRects.front();
        const qreal tolerance = caseObject.value("tolerance").toDouble(qMax(sampleRect.width(), sampleRect.height()) * 0.5);

        std::vector<QPointF> truth;
        for (const QJsonValue& value : caseObject.value("truth").toArray())
        {
            truth.emplace_back(value.toArray().at(0).toDouble(), value.toArray().at(1).toDouble());
        }

        std::vector<QRectF> ignoredRects;
        for (const QJsonValue& value : caseObject.value("ignore").toArray())
        {
            ignoredRects.push_back(toRect(value));
        }

        // The search of Find Similar (also the tags of the symbols), only on the page of the sample
        FixtureSimilarSearch::Job pageJob;
        pageJob.document = std::make_shared<const pdf::PDFDocument>(document);
        pageJob.samplePageIndex = pageIndex;
        pageJob.sampleRect = sampleRect;
        pageJob.additionalSampleRects.assign(std::next(sampleRects.cbegin()), sampleRects.cend());
        pageJob.features = features;
        pageJob.cms = cms;
        pageJob.sampleCompiledPage = std::make_shared<const pdf::PDFPrecompiledPage>(compiledPage);
        pageJob.pageIndices = { pageIndex };
        pageJob.matchTag = qEnvironmentVariable("PDF4QT_FIXTURE_FINDER_BENCHMARK_TAGS") != "0";
        if (qEnvironmentVariableIsSet("PDF4QT_FIXTURE_FINDER_BENCHMARK_THRESHOLD"))
        {
            pageJob.settings.threshold = qEnvironmentVariable("PDF4QT_FIXTURE_FINDER_BENCHMARK_THRESHOLD").toDouble();
        }

        QElapsedTimer timer;
        timer.start();
        const FixtureSimilarSearch::Result pageSearchResult = FixtureSimilarSearch::run(pageJob, nullptr, FixtureSimilarSearch::ProgressCallback());
        const qint64 time = timer.elapsed();
        std::vector<FixtureSymbolFinder::Match> matches;
        for (const FixtureSimilarSearch::PageResult& pageResult : pageSearchResult.pages)
        {
            for (const QPointF& center : pageResult.centers)
            {
                FixtureSymbolFinder::Match match;
                match.center = center;
                matches.push_back(match);
            }
        }

        // Each true symbol is matched with the nearest found symbol at most once
        std::vector<bool> isTruthFound(truth.size(), false);
        int truePositives = 0;
        int falsePositives = 0;
        QJsonArray dumpMatches;
        for (const FixtureSymbolFinder::Match& match : matches)
        {
            int nearest = -1;
            qreal nearestDistance = tolerance;
            for (size_t i = 0; i < truth.size(); ++i)
            {
                const qreal distance = QLineF(match.center, truth[i]).length();
                if (!isTruthFound[i] && distance <= nearestDistance)
                {
                    nearest = int(i);
                    nearestDistance = distance;
                }
            }

            QString verdict;
            if (nearest >= 0)
            {
                isTruthFound[nearest] = true;
                ++truePositives;
                verdict = "tp";
            }
            else if (std::any_of(ignoredRects.cbegin(), ignoredRects.cend(), [&](const QRectF& rect) { return rect.contains(match.center); }))
            {
                verdict = "ignored";
            }
            else
            {
                ++falsePositives;
                verdict = "fp";
            }

            dumpMatches.append(QJsonObject{ { "x", match.center.x() }, { "y", match.center.y() }, { "score", match.score }, { "angle", match.angle }, { "verdict", verdict } });
        }

        QJsonArray dumpMissed;
        for (size_t i = 0; i < truth.size(); ++i)
        {
            if (!isTruthFound[i])
            {
                dumpMissed.append(QJsonArray{ truth[i].x(), truth[i].y() });
            }
        }

        const int falseNegatives = int(dumpMissed.size());
        totalTruePositives += truePositives;
        totalFalsePositives += falsePositives;
        totalFalseNegatives += falseNegatives;
        totalTime += time;

        const int otherTagCount = pageSearchResult.pages.empty() ? 0 : pageSearchResult.pages.front().otherTagCount;
        qInfo().noquote() << QString("%1: %2 symbols, found %3, wrong %4, missed %5, %6 ms, tag '%7', other tags skipped %8").arg(caseObject.value("name").toString()).arg(truth.size()).arg(truePositives).arg(falsePositives).arg(falseNegatives).arg(time).arg(QStringList(pageSearchResult.groupTags.cbegin(), pageSearchResult.groupTags.cend()).join(QStringLiteral(" "))).arg(otherTagCount);

        // The search of all sheets of the set by the same sample, as Find on All Sheets
        if (qEnvironmentVariableIsSet("PDF4QT_FIXTURE_FINDER_BENCHMARK_ALL_SHEETS"))
        {
            FixtureSimilarSearch::Job job;
            job.document = std::make_shared<const pdf::PDFDocument>(document);
            job.samplePageIndex = pageIndex;
            job.sampleRect = sampleRect;
            job.features = features;
            job.pageIndices.push_back(pageIndex);
            for (PDFInteger i = 0; i < PDFInteger(document.getCatalog()->getPageCount()); ++i)
            {
                if (i != pageIndex)
                {
                    job.pageIndices.push_back(i);
                }
            }

            const FixtureSimilarSearch::Result setResult = FixtureSimilarSearch::run(job, nullptr, FixtureSimilarSearch::ProgressCallback());
            QStringList counts;
            for (const FixtureSimilarSearch::PageResult& pageResult : setResult.pages)
            {
                counts << QString("page %1: %2").arg(pageResult.pageIndex + 1).arg(pageResult.centers.size());
            }
            qInfo().noquote() << QString("    all %1 sheets in %2 ms: %3").arg(setResult.pageCount).arg(setResult.time).arg(counts.join(", "));
        }
        dump.append(QJsonObject{ { "name", caseObject.value("name") }, { "matches", dumpMatches }, { "missed", dumpMissed }, { "time", time } });
    }

    const int found = totalTruePositives + totalFalsePositives;
    const int expected = totalTruePositives + totalFalseNegatives;
    qInfo().noquote() << QString("Total: precision %1 % (%2 of %3 found are right), recall %4 % (%2 of %5 symbols found), %6 ms")
                         .arg(found > 0 ? 100.0 * totalTruePositives / found : 100.0, 0, 'f', 1).arg(totalTruePositives).arg(found)
                         .arg(expected > 0 ? 100.0 * totalTruePositives / expected : 100.0, 0, 'f', 1).arg(expected).arg(totalTime);

    const QString dumpFileName = qEnvironmentVariable("PDF4QT_FIXTURE_FINDER_BENCHMARK_DUMP");
    if (!dumpFileName.isEmpty())
    {
        QFile dumpFile(dumpFileName);
        QVERIFY(dumpFile.open(QIODevice::WriteOnly | QIODevice::Truncate));
        dumpFile.write(QJsonDocument(dump).toJson());
    }
}

QTEST_MAIN(FixtureCountTest)

#include "tst_fixturecounttest.moc"
