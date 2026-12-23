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

#include "pdftakeoffruns.h"
#include "pdfvoltagedrop.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffitemswidget.h"
#include "pdfmarkupslist.h"
#include "pdfmarkupcolumns.h"
#include "pdfestimate.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfannotation.h"

#include <QtTest>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QJsonDocument>
#include <QTableWidget>

using namespace pdf;

/// Tests of the conduit and wire runs with drops (PDFTakeoffRuns)
class TakeoffRunsTest : public QObject
{
    Q_OBJECT

private slots:
    void runItem();
    void geometry();
    void dropsDetected();
    void dropsOfMarkersAtOnePlace();
    void runFormulas();
    void circuitTotals();
    void voltageDrop();
    void voltageDropWithoutCircuits();
    void estimate();
    void itemDialog();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference page2;
        std::vector<PDFObjectReference> fixtures;   ///< Fixture markers at x = 100, 200, 300, 400 (y = 300), the last one on page 2
    };

    static TestDocument createTestDocument();
    static PDFObject createMeasure();
    static PDFObjectReference addRun(PDFDocumentBuilder& builder, PDFObjectReference page, const QPolygonF& points);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static void assign(PDFDocument& document, const std::vector<PDFObjectReference>& annotations, const PDFTakeoffItem& item);
    static void setInputs(PDFDocument& document, const std::vector<PDFObjectReference>& annotations, const PDFTakeoffPropertyList& inputs);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static const PDFMarkupsListItem* findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation);
    static PDFReal getNumber(const PDFMarkupsListItem& item, const QString& name);
};

void TakeoffRunsTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject TakeoffRunsTest::createMeasure()
{
    // 72 pt of the page = 10 ft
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
    createFormat(factory, "ft", 10.0 / 72.0);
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

PDFObjectReference TakeoffRunsTest::addRun(PDFDocumentBuilder& builder, PDFObjectReference page, const QPolygonF& points)
{
    const PDFObjectReference annotation = builder.createAnnotationPolygon(page, points, 1.0, QColor(), Qt::blue, "Alice", "Run", QString());
    setEntry(builder, annotation, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, annotation, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, annotation, PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY, PDFObject::createName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH));
    setEntry(builder, annotation, "Measure", createMeasure());
    return annotation;
}

TakeoffRunsTest::TestDocument TakeoffRunsTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));

    auto createCount = [&](PDFObjectReference page, QPointF center)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(page, QRectF(center - QPointF(6, 6), QSizeF(12, 12)), 1.0, Qt::yellow, Qt::black, "Alice", "Fixture SL1", "SL1");
        PDFObjectFactory typeFactory;
        typeFactory << QString("SL1");
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };
    result.fixtures.push_back(createCount(result.page, QPointF(100, 300)));
    result.fixtures.push_back(createCount(result.page, QPointF(200, 300)));
    result.fixtures.push_back(createCount(result.page, QPointF(300, 300)));
    result.fixtures.push_back(createCount(result.page2, QPointF(400, 300)));

    result.document = builder.build();
    return result;
}

void TakeoffRunsTest::assign(PDFDocument& document, const std::vector<PDFObjectReference>& annotations, const PDFTakeoffItem& item)
{
    PDFDocumentBuilder builder(&document);
    QCOMPARE(PDFTakeoffItems::assignItem(&builder, &document, annotations, item).size(), annotations.size());
    document = builder.build();
}

void TakeoffRunsTest::setInputs(PDFDocument& document, const std::vector<PDFObjectReference>& annotations, const PDFTakeoffPropertyList& inputs)
{
    PDFDocumentBuilder builder(&document);
    PDFTakeoffItems::setInputs(&builder, &document, annotations, inputs);
    document = builder.build();
}

PDFDocument TakeoffRunsTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    if (!writer.write(&buffer, &document))
    {
        return PDFDocument();
    }
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    return reader.readFromBuffer(buffer.data());
}

const PDFMarkupsListItem* TakeoffRunsTest::findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation)
{
    auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
    return it != items.cend() ? &*it : nullptr;
}

PDFReal TakeoffRunsTest::getNumber(const PDFMarkupsListItem& item, const QString& name)
{
    const PDFTakeoffFormulaContext context(item);
    const PDFExpression::Value value = context.getVariable(name);
    return value.isNumber() ? value.number : qQNaN();
}

void TakeoffRunsTest::runItem()
{
    // New run item: a length item with the run properties
    const PDFTakeoffItem item = PDFTakeoffRuns::createRunItem("Conduit 1 in", "Site Lighting/Runs");
    QVERIFY(item.isValid());
    QVERIFY(item.isRun());
    QCOMPARE(item.kind, PDFTakeoffItemKind::Length);
    QCOMPARE(item.folder, QString("Site Lighting/Runs"));
    for (int i = 0; i < int(PDFTakeoffRuns::Property::LastProperty); ++i)
    {
        QVERIFY(item.findProperty(PDFTakeoffRuns::getPropertyName(PDFTakeoffRuns::Property(i))));
    }
    QVERIFY(PDFTakeoffItems::validateProperties(item.properties).isEmpty());

    // JSON keeps the run, other kinds are never runs
    QCOMPARE(PDFTakeoffItem::fromJson(item.toJson()), item);
    PDFTakeoffItem count = item;
    count.kind = PDFTakeoffItemKind::Count;
    QVERIFY(!count.isRun());
    QVERIFY(!count.toJson().contains("run"));
    QJsonObject countJson = item.toJson();
    countJson["kind"] = "count";
    QVERIFY(!PDFTakeoffItem::fromJson(countJson).run);

    // Missing properties are added, existing ones are kept
    PDFTakeoffPropertyList properties = { { "Conductors", "5", QString() }, { "Depth", "24", "in" } };
    QCOMPARE(PDFTakeoffRuns::addMissingRunProperties(properties), int(item.properties.size()) - 1);
    QCOMPARE(properties.front().value, QString("5"));
    QCOMPARE(PDFTakeoffRuns::addMissingRunProperties(properties), 0);

    // Default item and the run item of a library
    const PDFTakeoffItem defaultItem = PDFTakeoffRuns::getDefaultRunItem();
    QCOMPARE(defaultItem.id, QString(PDFTakeoffRuns::DEFAULT_RUN_ITEM_ID));
    QVERIFY(defaultItem.isRun());
    PDFTakeoffItemLibrary library;
    QVERIFY(!PDFTakeoffRuns::findRunItem(library));
    library.items = { PDFTakeoffRuns::createRunItem("Run B", "Runs"), PDFTakeoffRuns::createRunItem("Run A", "Runs") };
    library.items.push_back(PDFTakeoffRuns::createRunItem("Run 0", "Z"));
    library.items.back().run = false;
    QCOMPARE(PDFTakeoffRuns::findRunItem(library)->name, QString("Run A"));

    // Example library has a run item linked to the assembly of the runs
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    const PDFTakeoffItemLibrary example = PDFTakeoffItemLibrary::createExample(&estimateLibrary);
    const PDFTakeoffItem* exampleRun = PDFTakeoffRuns::findRunItem(example);
    QVERIFY(exampleRun);
    QVERIFY(estimateLibrary.findAssembly(exampleRun->assemblyId));
    QCOMPARE(estimateLibrary.findAssembly(exampleRun->assemblyId)->name, exampleRun->name);

    // The markup keeps the run, also when written and read back; the document items too
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference run = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(300, 300) }));
    test.document = builder.build();
    assign(test.document, { run }, item);
    const PDFDocument reread = writeAndRead(test.document);
    const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(&reread, run);
    QVERIFY(assignment.isValid());
    QVERIFY(assignment.run);
    const PDFTakeoffItemList documentItems = PDFTakeoffItems::getDocumentItems(&reread);
    QCOMPARE(documentItems.size(), size_t(1));
    QVERIFY(documentItems.front().isRun());

    // Not a run any more: the entry is removed from the markup
    PDFTakeoffItem plain = item;
    plain.run = false;
    PDFDocumentBuilder updateBuilder(&test.document);
    QCOMPARE(PDFTakeoffItems::updateItemMarkups(&updateBuilder, &test.document, plain), 1);
    const PDFDocument updated = updateBuilder.build();
    QVERIFY(!PDFTakeoffItems::getAssignment(&updated, run).run);
    QVERIFY(!findItem(PDFMarkupsList::collect(&updated), run)->takeoffRun);
}

void TakeoffRunsTest::geometry()
{
    const QPolygonF polyline({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 100) });
    QCOMPARE(PDFTakeoffRuns::getDistance(polyline, QPointF(50, 10)), 10.0);
    QCOMPARE(PDFTakeoffRuns::getDistance(polyline, QPointF(110, 50)), 10.0);
    QCOMPARE(PDFTakeoffRuns::getDistance(polyline, QPointF(-3, -4)), 5.0);
    QVERIFY(std::isinf(PDFTakeoffRuns::getDistance(QPolygonF(), QPointF())));

    // Marker of 12 pt: touched up to 6 + 3 pt from the run
    QVERIFY(PDFTakeoffRuns::isTouching(polyline, QRectF(44, -6, 12, 12)));
    QVERIFY(PDFTakeoffRuns::isTouching(polyline, QRectF(44, 3, 12, 12)));
    QVERIFY(!PDFTakeoffRuns::isTouching(polyline, QRectF(44, 4, 12, 12)));
    QVERIFY(!PDFTakeoffRuns::isTouching(QPolygonF({ QPointF(0, 0) }), QRectF(-6, -6, 12, 12)));

    // Points of a polyline, a line and a polygon (closed)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference line = builder.createAnnotationLine(page, QRectF(0, 0, 200, 200), QPointF(10, 20), QPointF(110, 20), 1.0, Qt::blue, Qt::blue, "Alice", "Run", QString(), AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference polygon = builder.createAnnotationPolygon(page, QPolygonF({ QPointF(0, 0), QPointF(10, 0), QPointF(10, 10) }), 1.0, QColor(), Qt::blue, "Alice", "Run", QString());
    const PDFDocument document = builder.build();
    const PDFObjectStorage* storage = &document.getStorage();
    QCOMPARE(PDFTakeoffRuns::getRunPoints(storage, storage->getDictionaryFromObject(storage->getObject(line))), QPolygonF({ QPointF(10, 20), QPointF(110, 20) }));
    QCOMPARE(PDFTakeoffRuns::getRunPoints(storage, storage->getDictionaryFromObject(storage->getObject(polygon))).size(), 4);
    QVERIFY(PDFTakeoffRuns::getRunPoints(storage, nullptr).isEmpty());
}

void TakeoffRunsTest::dropsDetected()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);

    // Run 1 goes from the first fixture to the second one and passes 20 pt below the third one
    const PDFObjectReference run1 = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(200, 300), QPointF(250, 280), QPointF(350, 280) }));
    // Run 2 of the same circuit continues from the second fixture to the third one
    const PDFObjectReference run2 = addRun(builder, test.page, QPolygonF({ QPointF(203, 302), QPointF(298, 300) }));
    // Run 3 of another circuit goes to the third fixture too
    const PDFObjectReference run3 = addRun(builder, test.page, QPolygonF({ QPointF(300, 400), QPointF(300, 304) }));
    // Run 4 on the second page touches the fixture there, run 5 is not a run (plain length item)
    const PDFObjectReference run4 = addRun(builder, test.page2, QPolygonF({ QPointF(400, 100), QPointF(400, 300) }));
    const PDFObjectReference length = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(300, 300) }));
    test.document = builder.build();

    const PDFTakeoffItem item = PDFTakeoffRuns::createRunItem("Conduit", QString());
    assign(test.document, { run1, run2, run3, run4 }, item);
    PDFTakeoffItem plain = item;
    plain.id = "plain";
    plain.name = "Trench";
    plain.run = false;
    assign(test.document, { length }, plain);
    setInputs(test.document, { run1, run2 }, { { "Circuit", "1", QString() } });
    setInputs(test.document, { run3 }, { { "Circuit", "2", QString() } });

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    const PDFMarkupsListItem* item1 = findItem(items, run1);
    const PDFMarkupsListItem* item2 = findItem(items, run2);
    const PDFMarkupsListItem* item3 = findItem(items, run3);
    const PDFMarkupsListItem* item4 = findItem(items, run4);
    QVERIFY(item1 && item1->takeoffRun);
    QCOMPARE(item1->runPoints.size(), 4);
    QCOMPARE(item1->dropFixtures, std::vector<PDFObjectReference>({ test.fixtures[0], test.fixtures[1] }));
    QCOMPARE(item1->drops, 2);

    // The second fixture already drops from run 1 of the same circuit
    QCOMPARE(item2->dropFixtures, std::vector<PDFObjectReference>({ test.fixtures[2] }));
    // Another circuit drops to the third fixture too
    QCOMPARE(item3->drops, 1);
    QCOMPARE(item4->dropFixtures, std::vector<PDFObjectReference>({ test.fixtures[3] }));

    // A plain length item has no drops, the variable Drops is blank for it
    const PDFMarkupsListItem* lengthItem = findItem(items, length);
    QVERIFY(!lengthItem->takeoffRun);
    QCOMPARE(lengthItem->drops, 0);
    bool found = false;
    QVERIFY(PDFMarkupColumnSet::getBuiltInValue(*lengthItem, "Drops", found).isBlank());
    QVERIFY(found);
    QCOMPARE(PDFMarkupColumnSet::getBuiltInValue(*item1, "drops", found).number, 2.0);
    QVERIFY(PDFMarkupColumnSet::getBuiltInNames().contains("Drops"));

    // Summary row: drops of all runs of the item, also as the variable of the row
    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    auto row = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& summaryItem) { return summaryItem.label == "Conduit"; });
    QVERIFY(row != summary.cend());
    QCOMPARE(row->drops, 5);
    QCOMPARE(PDFTakeoffFormulaContext(*row).getVariable("Drops").number, 5.0);

    // A moved fixture is not a drop any more (the drops are detected again)
    PDFDocumentBuilder moveBuilder(&test.document);
    PDFObjectFactory factory;
    factory.beginArray();
    for (PDFReal coordinate : { 100.0, 500.0, 112.0, 512.0 })
    {
        factory << coordinate;
    }
    factory.endArray();
    setEntry(moveBuilder, test.fixtures[0], "Rect", factory.takeObject());
    const PDFDocument moved = moveBuilder.build();
    QCOMPARE(findItem(PDFMarkupsList::collect(&moved), run1)->drops, 1);

    // A rejected fixture is not priced, so no run drops to it, and a rejected run leaves
    // its fixture to the next run of the circuit
    PDFDocumentBuilder rejectBuilder(&test.document);
    PDFMarkupsList::setStatus(&rejectBuilder, test.fixtures[2], PDFMarkupStatus::Rejected, "Alice");
    PDFMarkupsList::setStatus(&rejectBuilder, run1, PDFMarkupStatus::Rejected, "Alice");
    const PDFDocument rejected = rejectBuilder.build();
    const PDFMarkupsListItems rejectedItems = PDFMarkupsList::collect(&rejected);
    QCOMPARE(findItem(rejectedItems, run1)->drops, 0);
    QCOMPARE(findItem(rejectedItems, run2)->dropFixtures, std::vector<PDFObjectReference>({ test.fixtures[1] }));
    QCOMPARE(findItem(rejectedItems, run3)->drops, 0);

    // Fixtures touched by a polyline of the page
    QCOMPARE(PDFTakeoffRuns::findTouchedFixtures(items, 0, QPolygonF({ QPointF(90, 300), QPointF(210, 300) })).size(), size_t(2));
    QVERIFY(PDFTakeoffRuns::findTouchedFixtures(items, 1, QPolygonF({ QPointF(90, 300), QPointF(210, 300) })).empty());
}

void TakeoffRunsTest::dropsOfMarkersAtOnePlace()
{
    // A pole and its head are counted by two markers at the pole (fixture 0 at 100, 300),
    // a handhole is counted on the run too
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    auto createCount = [&](QPointF center, PDFReal size, const QString& type)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(test.page, QRectF(center - QPointF(size, size) * 0.5, QSizeF(size, size)), 1.0, Qt::yellow, Qt::black, "Alice", type, type);
        PDFObjectFactory typeFactory;
        typeFactory << type;
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };
    const PDFObjectReference head = createCount(QPointF(103, 302), 8.0, "Head");
    const PDFObjectReference secondHead = createCount(QPointF(96, 298), 8.0, "Head");
    const PDFObjectReference handhole = createCount(QPointF(150, 300), 12.0, "Handhole");
    // A fixture next to the pole, 14 pt from it, is another place
    const PDFObjectReference bollard = createCount(QPointF(114, 300), 12.0, "Bollard");
    const PDFObjectReference run = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(200, 300) }));
    const PDFObjectReference run2 = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(100, 400) }));
    test.document = builder.build();

    PDFTakeoffItem handholeItem;
    handholeItem.id = "handhole";
    handholeItem.name = "Handhole";
    handholeItem.kind = PDFTakeoffItemKind::Count;
    handholeItem.properties = { { "Drop", "No", QString() } };
    assign(test.document, { handhole }, handholeItem);
    assign(test.document, { run, run2 }, PDFTakeoffRuns::createRunItem("Conduit", QString()));
    setInputs(test.document, { run, run2 }, { { "Circuit", "1", QString() } });

    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    QVERIFY(PDFTakeoffRuns::isDropFixture(*findItem(items, head)));
    QVERIFY(!PDFTakeoffRuns::isDropFixture(*findItem(items, handhole)));
    QVERIFY(!PDFTakeoffRuns::isDropFixture(*findItem(items, run)));

    // The pole with its two heads is one drop, the bollard and the second fixture the others;
    // the handhole is no drop
    const PDFMarkupsListItem* item = findItem(items, run);
    QCOMPARE(item->drops, 3);
    QCOMPARE(item->dropFixtures, std::vector<PDFObjectReference>({ test.fixtures[0], test.fixtures[1], bollard }));

    // The second run of the circuit starts at the pole: none of its markers drops again
    QCOMPARE(findItem(items, run2)->drops, 0);

    // The Wire Run tool offers the same count
    QCOMPARE(PDFTakeoffRuns::findTouchedFixtures(items, 0, QPolygonF({ QPointF(100, 300), QPointF(200, 300) })).size(), size_t(3));
    QCOMPARE(PDFTakeoffRuns::findTouchedFixtures(items, 0, QPolygonF({ QPointF(100, 300), QPointF(100, 400) })).size(), size_t(1));

    // Another circuit drops to the pole once
    setInputs(test.document, { run2 }, { { "Circuit", "2", QString() } });
    items = PDFMarkupsList::collect(&test.document);
    QCOMPARE(findItem(items, run2)->drops, 1);

    // Drop = Yes of the own value of the handhole marker makes it a drop
    setInputs(test.document, { handhole }, { { "Drop", "Yes", QString() } });
    items = PDFMarkupsList::collect(&test.document);
    QCOMPARE(findItem(items, run)->drops, 4);

    QVERIFY(PDFTakeoffRuns::isSamePlace(QRectF(0, 0, 12, 12), QRectF(2, 2, 8, 8)));
    QVERIFY(PDFTakeoffRuns::isSamePlace(QRectF(0, 0, 12, 12), QRectF(6, 0, 12, 12)));
    QVERIFY(!PDFTakeoffRuns::isSamePlace(QRectF(0, 0, 12, 12), QRectF(7, 0, 12, 12)));
    QVERIFY(!PDFTakeoffRuns::isSamePlace(QRectF(0, 0, 12, 12), QRectF()));
    Q_UNUSED(secondHead);
}

void TakeoffRunsTest::runFormulas()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    // 720 pt = 100 ft, touches the first and the third fixture
    const PDFObjectReference run = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(100, 200), QPointF(300, 200), QPointF(300, 300), QPointF(300, 600), QPointF(280, 600) }));
    const PDFObjectReference run2 = addRun(builder, test.page, QPolygonF({ QPointF(500, 100), QPointF(500, 172) }));        // 10 ft
    test.document = builder.build();
    assign(test.document, { run }, PDFTakeoffRuns::createRunItem("Conduit", QString()));

    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    const PDFMarkupsListItem* item = findItem(items, run);
    QVERIFY(qAbs(getNumber(*item, "LengthFt") - 100.0) < 1e-6);
    QCOMPARE(item->drops, 2);

    // Defaults: drop 10 ft, waste 10 %, 3 conductors, no homerun
    QVERIFY(qAbs(getNumber(*item, "Conduit Length") - 100.0) < 1e-6);
    QVERIFY(qAbs(getNumber(*item, "Drop Total") - 20.0) < 1e-6);
    QVERIFY(qAbs(getNumber(*item, "Wire Length") - 120.0 * 1.1 * 3.0) < 1e-6);

    PDFTakeoffRuns::RunValues values = PDFTakeoffRuns::getRunValues(*item);
    QCOMPARE(values.drops, 2);
    QCOMPARE(values.conductors, 3);
    QCOMPARE(values.conduitSize, QString("1"));
    QCOMPARE(values.conductorSize, QString("#10"));
    QVERIFY(!values.homerun);
    QVERIFY(qAbs(values.measuredLength - 100.0) < 1e-6);
    QVERIFY(qAbs(values.wireLength - 396.0) < 1e-6);
    QVERIFY(values.error.isEmpty());

    // Own values of the run: homerun of 80 ft, an extra drop, 4 conductors, panel and circuit
    setInputs(test.document, { run }, { { "Homerun", "1", QString() }, { "Homerun Length", "80", QString() }, { "Extra Drops", "1", QString() },
                                        { "Conductors", "4", QString() }, { "Panel", "LP1", QString() }, { "Circuit", "3", QString() } });
    items = PDFMarkupsList::collect(&test.document);
    values = PDFTakeoffRuns::getRunValues(*findItem(items, run));
    QVERIFY(values.homerun);
    QCOMPARE(values.drops, 3);
    QCOMPARE(values.panel, QString("LP1"));
    QCOMPARE(values.circuit, QString("3"));
    QVERIFY(qAbs(values.conduitLength - 180.0) < 1e-6);
    QVERIFY(qAbs(values.dropLength - 30.0) < 1e-6);
    QVERIFY(qAbs(values.wireLength - 210.0 * 1.1 * 4.0) < 1e-6);

    // Negative extra drops never give a negative drop length
    setInputs(test.document, { run }, { { "Extra Drops", "-5", QString() } });
    values = PDFTakeoffRuns::getRunValues(*findItem(PDFMarkupsList::collect(&test.document), run));
    QCOMPARE(values.drops, 0);
    QCOMPARE(values.dropLength, 0.0);

    // Item without the formulas: conduit = measured length, wire = conduit x conductors
    PDFTakeoffItem bare = PDFTakeoffRuns::createRunItem("Bare", QString());
    bare.properties = { { "Conductors", "2", QString() } };
    assign(test.document, { run2 }, bare);
    values = PDFTakeoffRuns::getRunValues(*findItem(PDFMarkupsList::collect(&test.document), run2));
    QVERIFY(qAbs(values.conduitLength - 10.0) < 1e-6);
    QVERIFY(qAbs(values.wireLength - 20.0) < 1e-6);

    // An error of a formula is reported
    PDFTakeoffItem broken = PDFTakeoffRuns::createRunItem("Broken", QString());
    broken.properties.push_back({ "Bad", "= 1", QString() });
    for (PDFTakeoffProperty& property : broken.properties)
    {
        if (property.name == "Wire Length")
        {
            property.value = "= [Nothing] * 2";
        }
    }
    assign(test.document, { run2 }, broken);
    values = PDFTakeoffRuns::getRunValues(*findItem(PDFMarkupsList::collect(&test.document), run2));
    QVERIFY(values.error.contains("Nothing"));
}

void TakeoffRunsTest::circuitTotals()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference run1 = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(200, 300) }));      // 13.9 ft, 2 drops
    const PDFObjectReference run2 = addRun(builder, test.page, QPolygonF({ QPointF(200, 300), QPointF(200, 444) }));      // 20 ft, no drop (circuit 10 has it)
    const PDFObjectReference run3 = addRun(builder, test.page, QPolygonF({ QPointF(300, 300), QPointF(300, 372) }));      // 10 ft, 1 drop, circuit 2
    const PDFObjectReference run4 = addRun(builder, test.page, QPolygonF({ QPointF(500, 100), QPointF(572, 100) }));      // 10 ft, no circuit
    test.document = builder.build();
    assign(test.document, { run1, run2, run3, run4 }, PDFTakeoffRuns::createRunItem("Conduit", QString()));
    setInputs(test.document, { run1, run2 }, { { "Circuit", "10", QString() }, { "Panel", "LP1", QString() } });
    setInputs(test.document, { run3 }, { { "Circuit", "2", QString() }, { "Panel", "LP1", QString() }, { "Conduit Size", "2", QString() }, { "Homerun", "1", QString() } });

    const PDFTakeoffCircuitTotals totals = PDFTakeoffRuns::createCircuitTotals(PDFMarkupsList::collect(&test.document));
    QCOMPARE(totals.size(), size_t(3));

    // Natural order of the circuits, runs without a circuit last
    QCOMPARE(totals[0].circuit, QString("2"));
    QCOMPARE(totals[0].homeruns, 1);
    QCOMPARE(totals[0].drops, 1);
    QCOMPARE(totals[0].conduitSize, QString("2 in"));
    QVERIFY(qAbs(totals[0].conduitLength - 60.0) < 1e-6);
    QCOMPARE(totals[1].circuit, QString("10"));
    QCOMPARE(totals[1].panel, QString("LP1"));
    QCOMPARE(totals[1].runs, 2);
    QCOMPARE(totals[1].drops, 2);
    QCOMPARE(totals[1].conductors, 3);
    QCOMPARE(totals[1].conductorSize, QString("#10"));
    QVERIFY(qAbs(totals[1].measuredLength - (100.0 / 7.2 + 20.0)) < 1e-6);
    QVERIFY(qAbs(totals[1].dropLength - 20.0) < 1e-6);
    QVERIFY(qAbs(totals[1].wireLength - (100.0 / 7.2 + 20.0 + 20.0) * 1.1 * 3.0) < 1e-6);
    QVERIFY(totals[2].circuit.isEmpty());

    const std::vector<QStringList> table = PDFTakeoffRuns::createCircuitTable(totals);
    QCOMPARE(table.size(), size_t(5));
    QCOMPARE(table.front().size(), 11);
    QCOMPARE(table[2][0], QString("LP1"));
    QCOMPARE(table[2][1], QString("10"));
    QCOMPARE(table[3][1], QString("(no circuit)"));
    QCOMPARE(table.back()[2], QString("4"));
    QCOMPARE(table.back()[3], QString("3"));
    QCOMPARE(table.back()[4], QString("1"));
}

void TakeoffRunsTest::voltageDrop()
{
    // Wire sizes
    QCOMPARE(PDFVoltageDrop::findWireSize("#10"), 2);
    QCOMPARE(PDFVoltageDrop::findWireSize("10 AWG"), 2);
    QCOMPARE(PDFVoltageDrop::findWireSize("1/0"), 9);
    QCOMPARE(PDFVoltageDrop::findWireSize("250 MCM"), PDFVoltageDrop::findWireSize("250 kcmil"));
    QCOMPARE(PDFVoltageDrop::findWireSize("THHN"), -1);
    QCOMPARE(PDFVoltageDrop::findWireSize(QString()), -1);

    // 240 V, one phase, copper: 20 A over 300 ft on #10 = 2 x 12.9 x 20 x 300 / 10380 V
    PDFWireSizingSettings settings;
    QVERIFY(settings.isDefault());
    QVERIFY(qAbs(PDFVoltageDrop::getDropVolts(settings, 2, 20.0, 300.0) - 2.0 * 12.9 * 20.0 * 300.0 / 10380.0) < 1e-9);
    QVERIFY(qAbs(PDFVoltageDrop::getDropPercent(settings, 2, 20.0, 300.0) - 6.2139) < 1e-3);
    QCOMPARE(PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::getSmallestSize(settings, 20.0, 300.0)].name, QString("#6"));
    QCOMPARE(PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::getSmallestSize(settings, 0.5, 10.0)].name, QString("#12"));    // not below the smallest wire
    QCOMPARE(PDFVoltageDrop::getSmallestSize(settings, 500.0, 50000.0), -1);

    // Ampacity: 125 % of the load on a short run, the small wires limited by their breakers
    QCOMPARE(PDFVoltageDrop::getAmpacity(settings, 1), 20.0);
    QCOMPARE(PDFVoltageDrop::getAmpacity(settings, 2), 30.0);
    QCOMPARE(PDFVoltageDrop::getAmpacity(settings, 4), 65.0);
    QVERIFY(std::isnan(PDFVoltageDrop::getAmpacity(settings, -1)));
    QVERIFY(PDFVoltageDrop::isAmpacitySufficient(settings, 1, 16.0));
    QVERIFY(!PDFVoltageDrop::isAmpacitySufficient(settings, 1, 16.1));
    QCOMPARE(PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::getSmallestSize(settings, 16.0, 10.0)].name, QString("#12"));
    QCOMPARE(PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::getSmallestSize(settings, 20.0, 10.0)].name, QString("#10"));
    QCOMPARE(PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::getSmallestSize(settings, 100.0, 10.0)].name, QString("#1"));
    for (size_t i = 1; i < PDFVoltageDrop::getWireSizes().size(); ++i)
    {
        const PDFVoltageDrop::WireSize& previousSize = PDFVoltageDrop::getWireSizes()[i - 1];
        const PDFVoltageDrop::WireSize& size = PDFVoltageDrop::getWireSizes()[i];
        QVERIFY(size.copperAmps > previousSize.copperAmps && size.aluminumAmps > previousSize.aluminumAmps && size.aluminumAmps < size.copperAmps);
    }
    QVERIFY(qAbs(PDFVoltageDrop::getAmps(settings, 2400.0) - 10.0) < 1e-9);

    // Three phases and aluminum
    PDFWireSizingSettings threePhase = settings;
    threePhase.phases = 3;
    threePhase.voltage = 480.0;
    threePhase.aluminum = true;
    QCOMPARE(PDFVoltageDrop::getAmpacity(threePhase, 2), 25.0);
    QVERIFY(qAbs(PDFVoltageDrop::getDropVolts(threePhase, 2, 20.0, 300.0) - std::sqrt(3.0) * 21.2 * 20.0 * 300.0 / 10380.0) < 1e-9);
    QVERIFY(qAbs(PDFVoltageDrop::getAmps(threePhase, 4800.0) - 4800.0 / (std::sqrt(3.0) * 480.0)) < 1e-9);
    QCOMPARE(PDFWireSizingSettings::fromJson(threePhase.toJson()), threePhase);
    QJsonObject invalid = threePhase.toJson();
    invalid["largestSize"] = "huge";
    QCOMPARE(PDFWireSizingSettings::fromJson(invalid).largestSize, QString("#2"));

    // A circuit needing more than the largest wire
    PDFCircuitSizing longCircuit;
    longCircuit.panel = "LP1";
    longCircuit.circuit = "7";
    longCircuit.amps = 20.0;
    longCircuit.length = 2000.0;
    longCircuit.drawnSize = "#10";
    PDFVoltageDrop::sizeCircuit(settings, longCircuit);
    QCOMPARE(longCircuit.recommendedSize, QString("3/0"));
    QVERIFY(longCircuit.beyondLargest);
    QVERIFY2(longCircuit.warning.startsWith("Circuit LP1 / 7: 20 A over 2000 ft needs 3/0 for a voltage drop of 3 %, larger than the largest wire #2"), qPrintable(longCircuit.warning));

    // Circuits of the runs: circuit 2 with its own load, circuit 10 with two fixtures of 150 W
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference run1 = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(200, 300) }));
    const PDFObjectReference run2 = addRun(builder, test.page, QPolygonF({ QPointF(200, 300), QPointF(200, 444) }));
    const PDFObjectReference run3 = addRun(builder, test.page, QPolygonF({ QPointF(300, 300), QPointF(300, 372) }));
    test.document = builder.build();
    assign(test.document, { run1, run2, run3 }, PDFTakeoffRuns::createRunItem("Conduit", QString()));
    setInputs(test.document, { run1, run2 }, { { "Circuit", "10", QString() }, { "Panel", "LP1", QString() } });
    setInputs(test.document, { run3 }, { { "Circuit", "2", QString() }, { "Panel", "LP1", QString() }, { "Homerun", "1", QString() }, { "Load", "30", "A" } });
    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&test.document);

    PDFCircuitSizings sizings = PDFVoltageDrop::sizeCircuits(markups, settings);
    QCOMPARE(sizings.size(), size_t(2));
    QCOMPARE(sizings[0].circuit, QString("2"));
    QVERIFY(sizings[0].ownLoad);
    QCOMPARE(sizings[0].amps, 30.0);
    QVERIFY(qAbs(sizings[0].length - 60.0) < 1e-6);
    QVERIFY(qAbs(sizings[0].drawnDropPercent - 2.0 * 12.9 * 30.0 * 60.0 / 10380.0 / 240.0 * 100.0) < 1e-6);
    // 30 A is little for the voltage drop of 60 ft, but #10 doesn't carry 1.25 x 30 A
    QCOMPARE(sizings[0].recommendedSize, QString("#8"));
    QVERIFY(sizings[0].ampacityGoverns);
    QVERIFY2(sizings[0].warning.contains("is more than #10 carries (30 A, continuous load x 1.25) - use #8."), qPrintable(sizings[0].warning));
    QCOMPARE(sizings[1].circuit, QString("10"));
    QCOMPARE(sizings[1].fixtures, 2);
    QVERIFY(qAbs(sizings[1].amps - 300.0 / 240.0) < 1e-9);
    QVERIFY(sizings[1].warning.isEmpty());
    QCOMPARE(PDFVoltageDrop::getWarnings(sizings).size(), 1);

    // Heavy fixtures: the drawn #10 is too small, then larger than the largest wire
    settings.wattsPerFixture = 6000.0;
    sizings = PDFVoltageDrop::sizeCircuits(markups, settings);
    QCOMPARE(sizings[1].recommendedSize, QString("#6"));
    QVERIFY(!sizings[1].beyondLargest);
    QVERIFY2(sizings[1].warning.contains("is more than #10 carries") && sizings[1].warning.endsWith("use #6."), qPrintable(sizings[1].warning));
    settings.largestSize = "#8";
    sizings = PDFVoltageDrop::sizeCircuits(markups, settings);
    QVERIFY(sizings[1].beyondLargest);
    QVERIFY2(sizings[1].warning.contains("needs #6 to carry the load, larger than the largest wire #8"), qPrintable(sizings[1].warning));
    QCOMPARE(PDFVoltageDrop::getWarnings(sizings).size(), 2);

    const std::vector<QStringList> table = PDFVoltageDrop::createTable(sizings);
    QCOMPARE(table.size(), size_t(3));
    QCOMPARE(table[0].size(), 9);
    QCOMPARE(table[1][1], QString("2"));
    QCOMPARE(table[1][4], QString("30.0"));
    QCOMPARE(table[2][5], QString("#10"));
    QCOMPARE(table[2][7], QString("#6"));

    // A voltage drop on a long run with a small load
    PDFCircuitSizing dropCircuit;
    dropCircuit.circuit = "9";
    dropCircuit.amps = 10.0;
    dropCircuit.length = 1000.0;
    dropCircuit.drawnSize = "#10";
    PDFVoltageDrop::sizeCircuit(PDFWireSizingSettings(), dropCircuit);
    QVERIFY(!dropCircuit.ampacityGoverns);
    QVERIFY2(dropCircuit.warning.contains("on #10 is a voltage drop of"), qPrintable(dropCircuit.warning));
}

void TakeoffRunsTest::voltageDropWithoutCircuits()
{
    // Runs, which have no circuit yet, are not one long circuit
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference run1 = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(200, 300) }));
    const PDFObjectReference run2 = addRun(builder, test.page, QPolygonF({ QPointF(300, 300), QPointF(300, 372) }));
    const PDFObjectReference run3 = addRun(builder, test.page2, QPolygonF({ QPointF(400, 300), QPointF(400, 372) }));
    test.document = builder.build();
    assign(test.document, { run1, run2, run3 }, PDFTakeoffRuns::createRunItem("Conduit", QString()));
    setInputs(test.document, { run2 }, { { "Load", "12", "A" } });
    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&test.document);

    const PDFCircuitSizings sizings = PDFVoltageDrop::sizeCircuits(markups, PDFWireSizingSettings());
    QCOMPARE(sizings.size(), size_t(3));
    QCOMPARE(sizings[0].getName(), QString("(no circuit) %1, run 1").arg(markups.front().sheet));
    QCOMPARE(sizings[0].fixtures, 2);
    QCOMPARE(sizings[1].getName(), QString("(no circuit) %1, run 2").arg(markups.front().sheet));
    QCOMPARE(sizings[1].fixtures, 1);
    QVERIFY(sizings[1].ownLoad);
    QCOMPARE(sizings[1].amps, 12.0);
    QVERIFY(sizings[2].getName().endsWith("run 1"));
    QVERIFY(!sizings[2].ownLoad);
    QCOMPARE(PDFVoltageDrop::createTable(sizings)[1][1], QString("(no circuit) %1, run 1").arg(markups.front().sheet));
}

void TakeoffRunsTest::estimate()
{
    // The example assembly of the runs: conduit and wire by the formulas of the item, an elbow per drop
    const PDFEstimateLibrary library = PDFEstimateLibrary::createExample();
    const PDFTakeoffItemLibrary items = PDFTakeoffItemLibrary::createExample(&library);
    const PDFTakeoffItem* runItem = PDFTakeoffRuns::findRunItem(items);
    QVERIFY(runItem);
    const PDFAssembly* assembly = library.findAssembly(runItem->assemblyId);
    QVERIFY(assembly);
    QCOMPARE(assembly->basis, PDFAssemblyBasis::Length);
    QVERIFY(library.getUnitPrice(*assembly) > 0.0);

    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    // 100 ft through all three fixtures of the first page, homerun of 50 ft
    const PDFObjectReference run = addRun(builder, test.page, QPolygonF({ QPointF(100, 300), QPointF(300, 300), QPointF(300, 520), QPointF(600, 520) }));
    test.document = builder.build();
    assign(test.document, { run }, *runItem);
    setInputs(test.document, { run }, { { "Homerun", "1", QString() } });

    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsList::collect(&test.document));
    auto findLine = [&](const QString& namePart)
    {
        auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [&](const PDFEstimateLine& line) { return line.takeoffLabel == runItem->name && line.itemName.contains(namePart); });
        return it != estimate.lines.cend() ? &*it : nullptr;
    };

    // Conduit of the run and of the homerun
    PDFReal conduit = 0.0;
    for (const PDFEstimateLine& line : estimate.lines)
    {
        if (line.takeoffLabel == runItem->name && line.itemName.contains("conduit"))
        {
            conduit += line.quantity;
        }
    }
    QVERIFY(qAbs(conduit - 150.0) < 1e-6);

    const PDFEstimateLine* wire = findLine("wire");
    const PDFEstimateLine* coupling = findLine("coupling");
    const PDFEstimateLine* elbow = findLine("elbow");
    QVERIFY(wire && coupling && elbow);
    QVERIFY(qAbs(wire->quantity - 180.0 * 1.1 * 3.0) < 1e-6);
    QCOMPARE(coupling->quantity, 15.0);
    QCOMPARE(elbow->quantity, 3.0);
    QCOMPARE(estimate.formulaErrorCount, 0);
}

void TakeoffRunsTest::itemDialog()
{
    PDFTakeoffItem item;
    item.id = "trench";
    item.name = "Trench";
    item.kind = PDFTakeoffItemKind::Length;
    item.properties = { { "Conductors", "5", QString() } };

    pdfviewer::PDFTakeoffItemDialog dialog(item, {}, PDFEstimateLibrary(), true, nullptr);
    QCheckBox* runCheckBox = dialog.getRunCheckBox();
    QVERIFY(runCheckBox);
    QVERIFY(runCheckBox->isEnabled());
    QVERIFY(!runCheckBox->isChecked());
    QVERIFY(!dialog.getItem().run);

    // Checked: the missing run properties are added, the own conductors stay
    runCheckBox->setChecked(true);
    const PDFTakeoffItem runItem = dialog.getItem();
    QVERIFY(runItem.isRun());
    QCOMPARE(runItem.properties.size(), PDFTakeoffRuns::createRunProperties().size());
    QCOMPARE(runItem.findProperty("Conductors")->value, QString("5"));
    QCOMPARE(dialog.getPropertiesTable()->rowCount(), int(runItem.properties.size()));

    // Unchecked and checked again: nothing is duplicated
    runCheckBox->setChecked(false);
    QVERIFY(!dialog.getItem().run);
    runCheckBox->setChecked(true);
    QCOMPARE(dialog.getPropertiesTable()->rowCount(), int(runItem.properties.size()));

    // Count items are never runs
    QComboBox* kindComboBox = dialog.findChild<QComboBox*>("kindComboBox");
    kindComboBox->setCurrentIndex(kindComboBox->findData(int(PDFTakeoffItemKind::Count)));
    QVERIFY(!runCheckBox->isEnabled());
    QVERIFY(!dialog.getItem().run);

    // An existing run item opens checked
    pdfviewer::PDFTakeoffItemDialog runDialog(runItem, {}, PDFEstimateLibrary(), false, nullptr);
    QVERIFY(runDialog.getRunCheckBox()->isChecked());
}

QTEST_MAIN(TakeoffRunsTest)

#include "tst_takeoffrunstest.moc"
