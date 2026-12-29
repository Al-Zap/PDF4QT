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

#include "pdfspaces.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfcms.h"
#include "pdfprogress.h"
#include "pdfmarkupslist.h"
#include "pdfmeasure.h"
#include "pdfestimate.h"
#include "pdfmarkupslistwidget.h"

#include <QtTest>
#include <QBuffer>
#include <QComboBox>
#include <QImage>
#include <QPainter>
#include <QTableView>
#include <QTemporaryDir>
#include <QToolButton>

using namespace pdf;

/// Tests of the spaces - named areas of the sheets, into which the takeoff is grouped
class SpacesTest : public QObject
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
    void createAndCollect();
    void nestedSpacesAndPoints();
    void markupsInSpaces();
    void summaryBySpace();
    void estimateBySpace();
    void renameSpaces();
    void savedAndReopened();
    void spaceNameIsDrawn();
    void movedSpaceStaysSpace();
    void widgetFiltersAndGroups();
    void pdfReportWithSpaces();

private:
    /// Plan set of two sheets 1584 x 1224 pt (22 x 17 in) with the scale 1 pt = 1 ft:
    /// Lot 10 (left half of sheet 1) with Building A inside of it, Lot 2 (right half
    /// of sheet 1) and Lot 2 again on sheet 2 (spaces of the same name are one space).
    /// Counted fixtures, a length and an area measurement and a cloud are placed in them.
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference lot10;
        PDFObjectReference building;
        PDFObjectReference lot2;
        PDFObjectReference lot2second;
        PDFObjectReference countInLot10;
        PDFObjectReference countInBuilding;
        PDFObjectReference countInLot2;
        PDFObjectReference countInLot2second;
        PDFObjectReference countOutside;
        PDFObjectReference trench;
        PDFObjectReference paving;
        PDFObjectReference cloud;
    };

    static TestDocument createTestDocument();
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure();
    static PDFObjectReference createCount(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF center, const QString& type);
    static const PDFMarkupsListItem* findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation);
    static PDFDocument writeAndRead(const PDFDocument& document);

    QTemporaryDir m_temporaryDirectory;
};

void SpacesTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("Spaces");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
}

void SpacesTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject SpacesTest::createMeasure()
{
    // One point of the page is one foot
    auto createFormat = [](PDFObjectFactory& factory, const char* unit)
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
        factory << 1.0;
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
    factory << QString("1 in = 72 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    createFormat(factory, "ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("D");
    createFormat(factory, "ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("A");
    createFormat(factory, "sq ft");
    factory.endDictionaryItem();
    factory.endDictionary();
    return factory.takeObject();
}

PDFObjectReference SpacesTest::createCount(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF center, const QString& type)
{
    const PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(center - QPointF(5, 5), QSizeF(10, 10)), 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
    PDFObjectFactory typeFactory;
    typeFactory << type;
    setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
    return marker;
}

const PDFMarkupsListItem* SpacesTest::findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation)
{
    auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
    return it != items.cend() ? &*it : nullptr;
}

PDFDocument SpacesTest::writeAndRead(const PDFDocument& document)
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

SpacesTest::TestDocument SpacesTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 1584, 1224));
    result.page2 = builder.appendPage(QRectF(0, 0, 1584, 1224));
    PDFViewport::addViewport(&builder, result.page1, PDFViewport::createViewport(QRectF(0, 0, 1584, 1224), "Site", createMeasure(), false));

    // Markups created before the spaces: the spaces must be drawn below them
    result.countInLot10 = createCount(builder, result.page1, QPointF(100, 100), "A1");
    result.countInBuilding = createCount(builder, result.page1, QPointF(300, 300), "A1");
    result.countInLot2 = createCount(builder, result.page1, QPointF(1000, 600), "A1");
    result.countInLot2second = createCount(builder, result.page2, QPointF(500, 500), "B2");
    result.countOutside = createCount(builder, result.page1, QPointF(1550, 1200), "A1");

    // Trench 820 ft in Lot 2, two of its vertices lie in the margin below the lots
    result.trench = builder.createAnnotationPolygon(result.page1, QPolygonF({ QPointF(900, 1210), QPointF(900, 900), QPointF(1100, 900), QPointF(1100, 1210) }), 1.0, QColor(), Qt::blue, "Alice", "Trench", "820 ft");
    setEntry(builder, result.trench, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.trench, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.trench, "Measure", createMeasure());

    // Paving 100 x 50 ft in Lot 10 (outside of the building)
    result.paving = builder.createAnnotationPolygon(result.page1, QPolygonF({ QPointF(50, 600), QPointF(150, 600), QPointF(150, 650), QPointF(50, 650) }), 1.0, QColor(), Qt::green, "Alice", "Paving", "A = 5000 sq ft");
    setEntry(builder, result.paving, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, result.paving, "Measure", createMeasure());

    result.cloud = builder.createAnnotationSquare(result.page2, QRectF(480, 480, 40, 40), 1.0, QColor(), Qt::red, "Bob", "Revision", "Check");

    // Spaces: lots split the sheet (lots are 1200 ft tall, the sheet has 24 ft margins)
    result.lot10 = PDFSpaces::createSpace(&builder, result.page1, QPolygonF({ QPointF(0, 0), QPointF(792, 0), QPointF(792, 1200), QPointF(0, 1200) }), "Lot 10", Qt::blue, "Alice");
    result.building = PDFSpaces::createSpace(&builder, result.page1, QPolygonF({ QPointF(200, 200), QPointF(400, 200), QPointF(400, 400), QPointF(200, 400), QPointF(200, 200) }), "Building A", Qt::red, "Alice");
    result.lot2 = PDFSpaces::createSpace(&builder, result.page1, QPolygonF({ QPointF(792, 0), QPointF(1584, 0), QPointF(1584, 1200), QPointF(792, 1200) }), "Lot 2", Qt::green, "Alice");
    result.lot2second = PDFSpaces::createSpace(&builder, result.page2, QPolygonF({ QPointF(0, 0), QPointF(1000, 0), QPointF(1000, 1000) }), "  Lot   2 ", Qt::green, "Alice");

    result.document = builder.build();
    return result;
}

void SpacesTest::createAndCollect()
{
    const TestDocument test = createTestDocument();
    const PDFSpaceList spaces = PDFSpaces::collect(&test.document);

    QCOMPARE(spaces.size(), size_t(4));
    QVERIFY(PDFSpaces::collect(nullptr).empty());

    // Ordered by the pages and by the order of the annotations (the last space created
    // on the page is the first annotation of the page)
    QCOMPARE(spaces[0].pageIndex, PDFInteger(0));
    QCOMPARE(spaces[3].pageIndex, PDFInteger(1));

    auto find = [&spaces](PDFObjectReference annotation)
    {
        auto it = std::find_if(spaces.cbegin(), spaces.cend(), [annotation](const PDFSpace& space) { return space.annotation == annotation; });
        return it != spaces.cend() ? &*it : nullptr;
    };

    const PDFSpace* lot10 = find(test.lot10);
    QVERIFY(lot10);
    QCOMPARE(lot10->name, QString("Lot 10"));
    QCOMPARE(lot10->polygon.size(), 4);
    QCOMPARE(lot10->color, QColor(Qt::blue));
    QCOMPARE(lot10->pageArea, 792.0 * 1200.0);

    // Scale of the viewport: 1 pt = 1 ft
    QVERIFY(lot10->hasArea());
    QCOMPARE(lot10->area, 792.0 * 1200.0);
    QCOMPARE(lot10->areaUnit, QString("sq ft"));
    QCOMPARE(lot10->perimeter, 2.0 * (792.0 + 1200.0));
    QCOMPARE(lot10->lengthUnit, QString("ft"));

    // Closing point of the outline is removed
    const PDFSpace* building = find(test.building);
    QVERIFY(building);
    QCOMPARE(building->polygon.size(), 4);

    // Name is simplified, sheet 2 has no scale
    const PDFSpace* lot2second = find(test.lot2second);
    QVERIFY(lot2second);
    QCOMPARE(lot2second->name, QString("Lot 2"));
    QVERIFY(!lot2second->hasArea());

    // Spaces are the first annotations of the page (drawn below the markers)
    const std::vector<PDFObjectReference>& annotations = test.document.getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(annotations.front(), test.lot2);
    QVERIFY(std::find(annotations.cbegin(), annotations.cbegin() + 3, test.lot10) != annotations.cbegin() + 3);

    // Parsed annotation knows it is a space, the space key is in the dictionary
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&test.document.getStorage(), test.lot10);
    const PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.data());
    QVERIFY(polygon);
    QVERIFY(polygon->isSpace());
    QCOMPARE(polygon->getContents(), QString("Lot 10"));
    QCOMPARE(polygon->getSubject(), QString("Space"));
    QVERIFY(qAbs(polygon->getFillOpacity() - PDFSpaces::FILL_OPACITY) < 1e-6);
    QVERIFY(PDFSpaces::isSpace(test.document.getDictionaryFromObject(test.document.getObjectByReference(test.lot10))));
    QVERIFY(!PDFSpaces::isSpace(test.document.getDictionaryFromObject(test.document.getObjectByReference(test.paving))));
    QVERIFY(!PDFSpaces::isSpace(nullptr));

    // Invalid input
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 100, 100));
    QVERIFY(!PDFSpaces::createSpace(&builder, page, QPolygonF({ QPointF(0, 0), QPointF(10, 0) }), "A", Qt::red, QString()).isValid());
    QVERIFY(!PDFSpaces::createSpace(&builder, PDFObjectReference(), QPolygonF({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 10) }), "A", Qt::red, QString()).isValid());

    // Empty name gets the default name
    const PDFObjectReference unnamed = PDFSpaces::createSpace(&builder, page, QPolygonF({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 10) }), "  ", Qt::red, QString());
    const PDFDocument unnamedDocument = builder.build();
    const PDFSpaceList unnamedSpaces = PDFSpaces::collect(&unnamedDocument);
    QCOMPARE(unnamedSpaces.size(), size_t(1));
    QCOMPARE(unnamedSpaces.front().annotation, unnamed);
    QCOMPARE(unnamedSpaces.front().name, QString("Space"));

    // Totals: spaces of the same name are summed, areas of unknown scale are not
    const PDFSpaceTotals totals = PDFSpaces::getTotals(spaces, { "E-1", "E-2" });
    QCOMPARE(totals.size(), size_t(3));
    QCOMPARE(totals[0].name, QString("Building A"));
    QCOMPARE(totals[1].name, QString("Lot 2"));
    QCOMPARE(totals[1].count, 2);
    QCOMPARE(totals[1].sheets, QStringList({ "E-1", "E-2" }));
    QVERIFY(totals[1].hasArea);
    QCOMPARE(totals[1].area, 792.0 * 1200.0);
    QCOMPARE(totals[2].name, QString("Lot 10"));
}

void SpacesTest::nestedSpacesAndPoints()
{
    const TestDocument test = createTestDocument();
    const PDFSpaceList spaces = PDFSpaces::collect(&test.document);

    // Natural order of the names: Lot 2 before Lot 10
    QCOMPARE(PDFSpaces::getSpaceNames(spaces), QStringList({ "Building A", "Lot 2", "Lot 10" }));
    QVERIFY(PDFSpaces::compareNames("Lot 2", "Lot 10") < 0);
    QVERIFY(PDFSpaces::compareNames("lot b", "Lot A") > 0);
    QVERIFY(PDFSpaces::compareNames("Lot 02", "Lot 10") < 0);
    QVERIFY(PDFSpaces::compareNames("Lot 2", "Lot 2A") < 0);
    QVERIFY(PDFSpaces::compareNames("Phase 1 North", "Phase 10") < 0);
    QVERIFY(PDFSpaces::compareNames(QString(), "Lot A") > 0);
    QVERIFY(PDFSpaces::compareNames("Lot A", QString()) < 0);
    QCOMPARE(PDFSpaces::compareNames(QString(), QString()), 0);

    // The smallest of the nested spaces wins
    const PDFSpace* space = PDFSpaces::findSpace(spaces, 0, QPointF(300, 300));
    QVERIFY(space);
    QCOMPARE(space->name, QString("Building A"));
    QCOMPARE(PDFSpaces::findSpace(spaces, 0, QPointF(100, 100))->name, QString("Lot 10"));
    QCOMPARE(PDFSpaces::findSpace(spaces, 0, QPointF(1000, 100))->name, QString("Lot 2"));
    QVERIFY(!PDFSpaces::findSpace(spaces, 0, QPointF(1000, 1210)));
    QVERIFY(!PDFSpaces::findSpace(spaces, 1, QPointF(100, 900)));      // outside of the triangle
    QCOMPARE(PDFSpaces::findSpace(spaces, 1, QPointF(900, 100))->name, QString("Lot 2"));
    QVERIFY(!PDFSpaces::findSpace(spaces, 5, QPointF(100, 100)));

    // Center decides; with the center outside, most of the other points
    QCOMPARE(PDFSpaces::findSpaceName(spaces, 0, { QPointF(100, 100), QPointF(1000, 100), QPointF(1000, 200) }), QString("Lot 10"));
    QCOMPARE(PDFSpaces::findSpaceName(spaces, 0, { QPointF(1000, 1210), QPointF(1000, 100), QPointF(1000, 200), QPointF(100, 100) }), QString("Lot 2"));
    // A run touching a space with one point of four stays outside
    QCOMPARE(PDFSpaces::findSpaceName(spaces, 0, { QPointF(1000, 1210), QPointF(1000, 100), QPointF(1000, 1220), QPointF(1100, 1220), QPointF(1200, 1220) }), QString());
    QCOMPARE(PDFSpaces::findSpaceName(spaces, 0, { }), QString());
    QCOMPARE(PDFSpaces::findSpaceName(PDFSpaceList(), 0, { QPointF(100, 100) }), QString());

    QCOMPARE(PDFSpaces::getDisplayName(QString()), PDFSpaces::getNoSpaceText());
    QCOMPARE(PDFSpaces::getDisplayName("Lot 2"), QString("Lot 2"));
    QVERIFY(PDFSpaces::getDefaultColor(0) != PDFSpaces::getDefaultColor(1));
    QCOMPARE(PDFSpaces::getDefaultColor(0), PDFSpaces::getDefaultColor(8));
}

void SpacesTest::markupsInSpaces()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    // Spaces are not markups
    QCOMPARE(items.size(), size_t(8));
    QVERIFY(!findItem(items, test.lot10));
    QVERIFY(!findItem(items, test.lot2second));

    QCOMPARE(findItem(items, test.countInLot10)->space, QString("Lot 10"));
    QCOMPARE(findItem(items, test.countInBuilding)->space, QString("Building A"));
    QCOMPARE(findItem(items, test.countInLot2)->space, QString("Lot 2"));
    QCOMPARE(findItem(items, test.countInLot2second)->space, QString("Lot 2"));
    QCOMPARE(findItem(items, test.countOutside)->space, QString());
    QCOMPARE(findItem(items, test.paving)->space, QString("Lot 10"));
    QCOMPARE(findItem(items, test.cloud)->space, QString("Lot 2"));

    // Trench: the center of its rectangle lies in Lot 2
    QCOMPARE(findItem(items, test.trench)->space, QString("Lot 2"));
    QCOMPARE(findItem(items, test.trench)->length, 820.0);

    QVERIFY(PDFMarkupsList::hasSpaces(items));
    QCOMPARE(PDFMarkupsList::getCellText(*findItem(items, test.countInLot2), PDFMarkupsList::ColumnSpace), QString("Lot 2"));
    QCOMPARE(PDFMarkupsList::getColumnTitle(PDFMarkupsList::ColumnSpace), QString("Space"));

    // Markups table (CSV) has the space after the page
    const std::vector<QStringList> table = PDFMarkupsList::createTable(items);
    const int spaceColumn = int(table.front().indexOf(QString("Space")));
    QCOMPARE(spaceColumn, 2);
    for (size_t i = 0; i < items.size(); ++i)
    {
        QCOMPARE(table[i + 1][spaceColumn], items[i].space);
    }

    // Document without spaces
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 100, 100));
    createCount(builder, page, QPointF(50, 50), "A1");
    const PDFDocument document = builder.build();
    const PDFMarkupsListItems plainItems = PDFMarkupsList::collect(&document);
    QCOMPARE(plainItems.size(), size_t(1));
    QVERIFY(plainItems.front().space.isEmpty());
    QVERIFY(!PDFMarkupsList::hasSpaces(plainItems));
}

void SpacesTest::summaryBySpace()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    // Without the spaces: A1 is one row
    const PDFMarkupsSummaryItems plain = PDFMarkupsList::summarize(items);
    QCOMPARE(plain.front().label, QString("A1"));
    QCOMPARE(plain.front().count, 4);
    QVERIFY(plain.front().space.isEmpty());
    QCOMPARE(PDFMarkupsList::createSummaryTable(plain).front().front(), QString("Item"));

    // By the spaces: natural order of the spaces, no space last, kinds inside of a space
    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items, true);
    QStringList rows;
    for (const PDFMarkupsSummaryItem& item : summary)
    {
        rows << QString("%1|%2|%3").arg(item.space, item.label).arg(item.count);
    }
    QCOMPARE(rows, QStringList({ "Building A|A1|1",
                                 "Lot 2|A1|1", "Lot 2|B2|1", "Lot 2|Trench|1", "Lot 2|Revision|1",
                                 "Lot 10|A1|1", "Lot 10|Paving|1",
                                 "|A1|1" }));

    auto findRow = [&summary](const QString& space, const QString& label)
    {
        auto it = std::find_if(summary.cbegin(), summary.cend(), [&](const PDFMarkupsSummaryItem& item) { return item.space == space && item.label == label; });
        return it != summary.cend() ? &*it : nullptr;
    };
    QCOMPARE(findRow("Lot 2", "Trench")->length, 820.0);
    QVERIFY(findRow("Lot 10", "Paving")->hasArea);
    QCOMPARE(findRow("Lot 10", "Paving")->area, 5000.0);

    // Table: the space is the first column, markups outside are "No Space"
    const std::vector<QStringList> table = PDFMarkupsList::createSummaryTable(summary);
    QCOMPARE(table.front()[0], QString("Space"));
    QCOMPARE(table.front()[1], QString("Item"));
    QCOMPARE(table[1][0], QString("Building A"));
    QCOMPARE(table[1][1], QString("A1"));
    QCOMPARE(table.back()[0], PDFSpaces::getNoSpaceText());

    // Grouping by spaces of markups without spaces gives the plain summary
    PDFMarkupsListItems outside = items;
    for (PDFMarkupsListItem& item : outside)
    {
        item.space.clear();
    }
    QCOMPARE(PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(outside, true)), PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(outside)));
}

void SpacesTest::estimateBySpace()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    PDFEstimateLibrary library;
    library.items = { PDFCostItem{ "fixture", "Fixture A1", PDFCostCategory::Material, "ea", 100.0 },
                      PDFCostItem{ "trench", "Trench", PDFCostCategory::Subcontract, "ft", 10.0 } };
    library.assemblies = { PDFAssembly{ "a1", "A1", PDFAssemblyBasis::Count, QString(), { { "fixture", 1.0 } } },
                           PDFAssembly{ "trench", "Trench", PDFAssemblyBasis::Length, "ft", { { "trench", 1.0 } } } };

    // Without the spaces: no space column, no subtotals
    const PDFEstimate plain = PDFEstimator::calculate(library, items);
    QVERIFY(!plain.hasSpaces());
    QCOMPARE(plain.subtotal, 4 * 100.0 + 8200.0);
    QCOMPARE(PDFEstimator::createTable(plain).front().size(), 9);

    // By the spaces: the same total, subtotals of the spaces in their order
    const PDFEstimate estimate = PDFEstimator::calculate(library, items, true);
    QVERIFY(estimate.hasSpaces());
    QCOMPARE(estimate.subtotal, plain.subtotal);
    QCOMPARE(estimate.spaceSubtotals.size(), size_t(4));
    QCOMPARE(estimate.spaceSubtotals[0], std::make_pair(QString("Building A"), 100.0));
    QCOMPARE(estimate.spaceSubtotals[1], std::make_pair(QString("Lot 2"), 100.0 + 8200.0));
    QCOMPARE(estimate.spaceSubtotals[2], std::make_pair(QString("Lot 10"), 100.0));
    QCOMPARE(estimate.spaceSubtotals[3], std::make_pair(QString(), 100.0));
    QCOMPARE(estimate.lines.front().space, QString("Building A"));

    // Table: the space is the last column, subtotals of the spaces before the totals
    const std::vector<QStringList> table = PDFEstimator::createTable(estimate);
    QCOMPARE(table.front().size(), 10);
    QCOMPARE(table.front().back(), QString("Space"));
    QCOMPARE(table[1].back(), QString("Building A"));
    const auto subtotalRow = std::find_if(table.cbegin(), table.cend(), [](const QStringList& row) { return row.size() > 7 && row[7] == QString("Space: Lot 2"); });
    QVERIFY(subtotalRow != table.cend());
    QCOMPARE((*subtotalRow)[8].toDouble(), 8300.0);
    QVERIFY(std::any_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.size() > 7 && row[7] == QString("Space: %1").arg(PDFSpaces::getNoSpaceText()); }));

    // Excel: subtotals of the spaces are formulas over the column of the space
    const QByteArray xlsx = PDFEstimator::createXlsx(estimate, "Spaces", false);
    QVERIFY(xlsx.contains("SUMIF($J$4:$J$"));

    // SUMIF ignores the case of the letters, such spaces are compared exactly
    PDFEstimate sameNames = estimate;
    sameNames.spaceSubtotals = { { "Lot 1", 10.0 }, { "LOT 1", 20.0 }, { "Lot 2", 30.0 } };
    const QByteArray sameNamesXlsx = PDFEstimator::createXlsx(sameNames, "Spaces", false);
    QCOMPARE(sameNamesXlsx.count("SUMPRODUCT(--EXACT($J$4:$J$"), 2);
    QCOMPARE(sameNamesXlsx.count("SUMIF($J$4:$J$"), 1);
    QVERIFY(xlsx.contains("Space: Lot 10"));
    QVERIFY(!PDFEstimator::createXlsx(plain, "Spaces", false).contains("$J$"));
}

void SpacesTest::renameSpaces()
{
    const TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFSpaceList spaces = PDFSpaces::collect(&test.document);

    QCOMPARE(PDFSpaces::renameSpaces(&builder, spaces, "Lot 2", "Phase 2"), 2);
    QVERIFY(!PDFSpaces::renameSpace(&builder, test.paving, "Phase 3"));

    const PDFDocument renamed = builder.build();
    QCOMPARE(PDFSpaces::getSpaceNames(PDFSpaces::collect(&renamed)), QStringList({ "Building A", "Lot 10", "Phase 2" }));
    QCOMPARE(findItem(PDFMarkupsList::collect(&renamed), test.countInLot2second)->space, QString("Phase 2"));

    // Paving was not changed
    PDFAnnotationPtr paving = PDFAnnotation::parse(&renamed.getStorage(), test.paving);
    QCOMPARE(paving->getContents(), QString("A = 5000 sq ft"));
}

void SpacesTest::savedAndReopened()
{
    const TestDocument test = createTestDocument();
    const PDFDocument reopened = writeAndRead(test.document);
    QVERIFY(reopened.getCatalog()->getPageCount() == 2);

    const PDFSpaceList spaces = PDFSpaces::collect(&reopened);
    QCOMPARE(PDFSpaces::getSpaceNames(spaces), QStringList({ "Building A", "Lot 2", "Lot 10" }));
    QCOMPARE(spaces.size(), size_t(4));

    // Spaces have an appearance stream, so other viewers draw them (with the name)
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&reopened.getStorage(), spaces.front().annotation);
    QVERIFY(annotation);
    QVERIFY(annotation->getAppearanceStreams().getAppearance().isStream() || annotation->getAppearanceStreams().getAppearance().isReference());

    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(PDFMarkupsList::collect(&reopened), true);
    QCOMPARE(summary.size(), size_t(8));
}

void SpacesTest::spaceNameIsDrawn()
{
    const TestDocument test = createTestDocument();

    // Building A: 200 x 200 square, the name is drawn in its middle by the color of the outline
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&test.document.getStorage(), test.building);
    QVERIFY(annotation);

    auto render = [&annotation](bool drawName)
    {
        QImage image(400, 400, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setTransform(QTransform(1, 0, 0, -1, -100, 500));
        AnnotationDrawParameters parameters;
        parameters.painter = &painter;
        parameters.annotation = annotation.data();
        if (drawName)
        {
            annotation->draw(parameters);
        }
        painter.end();
        return std::make_pair(image, parameters.boundingRectangle);
    };

    const auto [image, boundingRectangle] = render(true);
    QVERIFY(boundingRectangle.contains(QRectF(200, 200, 200, 200).adjusted(1, 1, -1, -1)));

    // Count the red pixels inside of the space away from the outline - the fill is
    // nearly transparent, so only the name is strongly red
    int namePixels = 0;
    int nameTop = 400;
    int nameBottom = 0;
    for (int y = 120; y < 280; ++y)
    {
        for (int x = 120; x < 280; ++x)
        {
            const QColor color = image.pixelColor(x, y);
            if (color.red() > 180 && color.green() < 100 && color.blue() < 100)
            {
                ++namePixels;
                nameTop = qMin(nameTop, y);
                nameBottom = qMax(nameBottom, y);
            }
        }
    }
    QVERIFY2(namePixels > 100, qPrintable(QString::number(namePixels)));

    // Text is centered vertically and readable (a tenth of the size of the space at least)
    QVERIFY(nameTop > 150 && nameBottom < 250);
    QVERIFY(nameBottom - nameTop >= 12);

    // Interior is light
    const QColor interior = image.pixelColor(130, 130);
    QVERIFY2(interior.green() > 180, qPrintable(interior.name()));
}

void SpacesTest::movedSpaceStaysSpace()
{
    const TestDocument test = createTestDocument();

    // Space moved by the annotation editor stays a space
    PDFDocumentBuilder builder(&test.document);
    QVERIFY(PDFAnnotationManipulator::transformAnnotation(&builder, test.building, QTransform::fromTranslate(1000, 0)));
    const PDFDocument moved = builder.build();

    const PDFSpaceList spaces = PDFSpaces::collect(&moved);
    auto it = std::find_if(spaces.cbegin(), spaces.cend(), [&test](const PDFSpace& space) { return space.annotation == test.building; });
    QVERIFY(it != spaces.cend());
    QCOMPARE(it->name, QString("Building A"));
    QCOMPARE(it->polygon.boundingRect(), QRectF(1200, 200, 200, 200));

    // Marker at 300, 300 is now in Lot 10, Building A moved into Lot 2
    QCOMPARE(findItem(PDFMarkupsList::collect(&moved), test.countInBuilding)->space, QString("Lot 10"));
}

struct SpacesListFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFWidgetAnnotationManager annotations{ widget.getDrawWidgetProxy(), nullptr };
    std::unique_ptr<pdfviewer::PDFMarkupsListWidget> list;

    explicit SpacesListFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        list.reset(new pdfviewer::PDFMarkupsListWidget(widget.getDrawWidgetProxy(), nullptr));
        PDFModifiedDocument modified(document, nullptr);
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        list->setDocument(modified);
    }

    ~SpacesListFixture()
    {
        list.reset();
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
    }

    int rowCount() const { return list->getTableView()->model()->rowCount(); }
};

void SpacesTest::widgetFiltersAndGroups()
{
    QTemporaryDir directory;
    const QString libraryFileName = QDir(directory.path()).filePath("estimate-library.json");
    PDFEstimateLibrary library;
    library.items = { PDFCostItem{ "fixture", "Fixture A1", PDFCostCategory::Material, "ea", 100.0 } };
    library.assemblies = { PDFAssembly{ "a1", "A1", PDFAssemblyBasis::Count, QString(), { { "fixture", 1.0 } } } };
    QVERIFY(PDFEstimateLibrary::save(library, libraryFileName));

    TestDocument test = createTestDocument();
    SpacesListFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();
    list->setEstimateLibraryFileName(libraryFileName);
    list->show();

    QCOMPARE(fixture.rowCount(), 8);

    // Space filter: spaces in the natural order and the markups outside of all spaces
    QComboBox* spaceFilter = list->getSpaceFilter();
    QVERIFY(spaceFilter->isVisible());
    QVERIFY(!list->getTableView()->isColumnHidden(PDFMarkupsList::ColumnSpace));
    QCOMPARE(spaceFilter->count(), 5);
    QCOMPARE(spaceFilter->itemText(1), QString("Building A"));
    QCOMPARE(spaceFilter->itemText(2), QString("Lot 2"));
    QCOMPARE(spaceFilter->itemText(3), QString("Lot 10"));
    QCOMPARE(spaceFilter->itemText(4), PDFSpaces::getNoSpaceText());

    spaceFilter->setCurrentIndex(2);
    QCOMPARE(fixture.rowCount(), 4);
    spaceFilter->setCurrentIndex(4);
    QCOMPARE(fixture.rowCount(), 1);
    QCOMPARE(list->getFilteredItems().front().annotation, test.countOutside);
    spaceFilter->setCurrentIndex(0);
    QCOMPARE(fixture.rowCount(), 8);

    // Summary and estimate grouped by the spaces, By Space switches it off
    QVERIFY(list->getBySpaceButton()->isVisible());
    QVERIFY(list->isGroupedBySpace());
    list->setSummaryVisible(true);
    QAbstractItemModel* summaryModel = list->getSummaryView()->model();
    QCOMPARE(summaryModel->headerData(0, Qt::Horizontal).toString(), QString("Space"));
    QCOMPARE(summaryModel->rowCount(), 8);
    QCOMPARE(list->getEstimate().spaceSubtotals.size(), size_t(4));

    list->getBySpaceButton()->setChecked(false);
    QVERIFY(!list->isGroupedBySpace());
    QCOMPARE(summaryModel->headerData(0, Qt::Horizontal).toString(), QString("Item"));
    QVERIFY(!list->getEstimate().hasSpaces());
    list->getBySpaceButton()->setChecked(true);

    // Summary CSV by the spaces
    const QString csvFileName = QDir(directory.path()).filePath("summary.csv");
    QString errorMessage;
    QVERIFY(list->exportCsv(csvFileName, true, &errorMessage));
    QFile csvFile(csvFileName);
    QVERIFY(csvFile.open(QFile::ReadOnly));
    const QString csv = QString::fromUtf8(csvFile.readAll());
    QVERIFY(csv.contains("Space"));
    QVERIFY(csv.contains("Lot 10"));

    // Estimate in Excel has the subtotals of the spaces
    const QString xlsxFileName = QDir(directory.path()).filePath("estimate.xlsx");
    QVERIFY(list->exportEstimate(xlsxFileName, &errorMessage));
    QVERIFY(QFileInfo(xlsxFileName).size() > 0);

    // Document without spaces hides the space controls
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 100, 100));
    createCount(builder, page, QPointF(50, 50), "A1");
    SpacesListFixture plainFixture(builder.build());
    plainFixture.list->show();
    QVERIFY(!plainFixture.list->getSpaceFilter()->isVisible());
    QVERIFY(!plainFixture.list->getBySpaceButton()->isVisible());
    QVERIFY(plainFixture.list->getTableView()->isColumnHidden(PDFMarkupsList::ColumnSpace));
    QVERIFY(!plainFixture.list->isGroupedBySpace());
}

void SpacesTest::pdfReportWithSpaces()
{
    const TestDocument test = createTestDocument();
    const QString fileName = QDir(m_temporaryDirectory.path()).filePath("report.pdf");
    QString errorMessage;
    QVERIFY2(PDFMarkupsList::writePdfReport(fileName, "Spaces", PDFMarkupsList::collect(&test.document), &errorMessage), qPrintable(errorMessage));

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    const PDFDocument report = reader.readFromFile(fileName);
    QVERIFY(report.getCatalog()->getPageCount() >= 1);
}

QTEST_MAIN(SpacesTest)
#include "tst_spacestest.moc"
