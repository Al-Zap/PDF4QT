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

#include "pdftypicalmultipliers.h"
#include "pdftypicalmultipliersdialog.h"
#include "pdftakeoffitems.h"
#include "pdfmarkupslist.h"
#include "pdfmarkuplegend.h"
#include "pdfestimate.h"
#include "pdfspaces.h"
#include "pdfxlsxwriter.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"

#include <QtTest>
#include <QBuffer>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>

using namespace pdf;

/// Tests of the typical multipliers (PDFTypicalMultipliers, PDFTypicalMultipliersDialog)
class TypicalMultipliersTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }

        // The editor window saves the libraries of the user, they go into the test directories
        QStandardPaths::setTestModeEnabled(true);
    }

private slots:
    void initTestCase();
    void storage();
    void writeAndReadBack();
    void summary();
    void tables();
    void estimate();
    void formulaQuantities();
    void workbook();
    void legend();
    void dialog();
    void editorWindow();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference space;       ///< Space "Building A" on the first page
        PDFObjectReference countInSpace;
        PDFObjectReference countOutside;
        PDFObjectReference countPage2;
        PDFObjectReference length;      ///< Measured polyline of 2 ft, takeoff item "Conduit"
        PDFObjectReference cloud;       ///< Revision cloud on the second sheet (not a takeoff)
        PDFTakeoffItem conduit;
    };

    static TestDocument createTestDocument();
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure(PDFReal factor);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static PDFDocument setMultipliers(const PDFDocument& document, const PDFTypicalMultipliers& multipliers);
    static PDFTypicalMultipliers createMultipliers(const TestDocument& test);
    static const PDFMarkupsSummaryItem* findRow(const PDFMarkupsSummaryItems& summary, const QString& label);

    QTemporaryDir m_temporaryDirectory;
};

void TypicalMultipliersTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("TypicalMultipliers");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
}

void TypicalMultipliersTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject TypicalMultipliersTest::createMeasure(PDFReal factor)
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

TypicalMultipliersTest::TestDocument TypicalMultipliersTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));

    auto createCount = [&](PDFObjectReference page, QRectF rect)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(page, rect, 1.0, Qt::yellow, Qt::black, "Alice", "Fixture A1", "A1");
        PDFObjectFactory typeFactory;
        typeFactory << QString("A1");
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };

    result.countInSpace = createCount(result.page1, QRectF(100, 100, 10, 10));
    result.countOutside = createCount(result.page1, QRectF(500, 500, 10, 10));
    result.countPage2 = createCount(result.page2, QRectF(100, 100, 10, 10));
    result.cloud = builder.createAnnotationSquare(result.page2, QRectF(200, 400, 100, 60), 1.0, QColor(), Qt::red, "Bob", "Revision", "Move the pole");

    // Polyline of four points, 72 + 36 + 36 = 144 pt = 2 ft, outside of the space
    const QPointF start(450, 300);
    const PDFReal length = 144.0;
    const QPolygonF polyline({ start, start + QPointF(length * 0.5, 0.0), start + QPointF(length * 0.5, length * 0.25), start + QPointF(length * 0.75, length * 0.25) });
    result.length = builder.createAnnotationPolygon(result.page1, polyline, 1.0, QColor(), Qt::blue, "Alice", "Conduit", QString());
    setEntry(builder, result.length, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.length, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.length, "Measure", createMeasure(1.0 / 72.0));

    result.space = PDFSpaces::createSpace(&builder, result.page1, QPolygonF({ QPointF(50, 50), QPointF(300, 50), QPointF(300, 300), QPointF(50, 300) }), "Building A", Qt::green, "Alice");

    PDFDocument document = builder.build();

    // Takeoff item of the length
    result.conduit.id = "conduit-item";
    result.conduit.name = "Conduit";
    result.conduit.folder = "Site Lighting";
    result.conduit.kind = PDFTakeoffItemKind::Length;
    PDFDocumentBuilder itemBuilder(&document);
    PDFTakeoffItems::assignItem(&itemBuilder, &document, { result.length }, result.conduit);
    result.document = itemBuilder.build();
    return result;
}

PDFDocument TypicalMultipliersTest::writeAndRead(const PDFDocument& document)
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

PDFDocument TypicalMultipliersTest::setMultipliers(const PDFDocument& document, const PDFTypicalMultipliers& multipliers)
{
    PDFDocumentBuilder builder(&document);
    PDFTypicalMultipliers::write(&builder, &document, multipliers);
    return builder.build();
}

PDFTypicalMultipliers TypicalMultipliersTest::createMultipliers(const TestDocument& test)
{
    // Second sheet x4, space Building A x2, conduit x3
    PDFTypicalMultipliers multipliers;
    multipliers.setSheet(1, 4);
    multipliers.setSpace("Building A", 2);
    multipliers.setItem(test.conduit.id, test.conduit.name, 3);
    return multipliers;
}

const PDFMarkupsSummaryItem* TypicalMultipliersTest::findRow(const PDFMarkupsSummaryItems& summary, const QString& label)
{
    auto it = std::find_if(summary.cbegin(), summary.cend(), [&label](const PDFMarkupsSummaryItem& item) { return item.label == label; });
    return it != summary.cend() ? &*it : nullptr;
}

void TypicalMultipliersTest::storage()
{
    TestDocument test = createTestDocument();

    // No multipliers at the start
    PDFTypicalMultipliers multipliers = PDFTypicalMultipliers::read(&test.document);
    QVERIFY(multipliers.isEmpty());
    QCOMPARE(multipliers.getSheetMultipliers().size(), size_t(2));
    QCOMPARE(multipliers.getMultiplier(0, "Building A", test.conduit.id), 1);

    const PDFTypicalMultipliers newMultipliers = createMultipliers(test);
    PDFDocumentBuilder builder(&test.document);
    QVERIFY(PDFTypicalMultipliers::write(&builder, &test.document, newMultipliers));
    PDFDocument document = builder.build();

    multipliers = PDFTypicalMultipliers::read(&document);
    QVERIFY(!multipliers.isEmpty());
    QCOMPARE(multipliers.getSheetMultiplier(0), 1);
    QCOMPARE(multipliers.getSheetMultiplier(1), 4);
    QCOMPARE(multipliers.getSheetMultiplier(5), 1);
    QCOMPARE(multipliers.getSpaceMultiplier("Building A"), 2);
    QCOMPARE(multipliers.getSpaceMultiplier("Building B"), 1);
    QCOMPARE(multipliers.getItemMultiplier(test.conduit.id), 3);
    QCOMPARE(multipliers.getItemMultipliers().front().name, QString("Conduit"));

    // Multipliers are multiplied together, the product is limited
    QCOMPARE(multipliers.getMultiplier(1, "Building A", test.conduit.id), 24);
    QCOMPARE(multipliers.getMultiplier(1, QString(), QString()), 4);
    PDFTypicalMultipliers large;
    large.setSheet(0, PDFTypicalMultipliers::MAX_MULTIPLIER);
    large.setSpace("Building A", PDFTypicalMultipliers::MAX_MULTIPLIER);
    QCOMPARE(large.getMultiplier(0, "Building A", QString()), PDFTypicalMultipliers::MAX_MULTIPLIER);

    // Stored where their targets are
    const PDFObjectStorage* storage = &document.getStorage();
    QCOMPARE(PDFTypicalMultipliers::readMultiplier(storage, storage->getDictionaryFromObject(storage->getObject(test.page2))), 4);
    QCOMPARE(PDFTypicalMultipliers::readMultiplier(storage, storage->getDictionaryFromObject(storage->getObject(test.space))), 2);
    QVERIFY(!storage->getDictionaryFromObject(storage->getObject(test.page1))->hasKey(PDFTypicalMultipliers::MULTIPLIER_KEY));

    // Nothing changed - nothing written, also with the items in another order and with other names
    PDFDocumentBuilder sameBuilder(&document);
    QVERIFY(!PDFTypicalMultipliers::write(&sameBuilder, &document, multipliers));
    {
        PDFDocumentBuilder twoItemsBuilder(&document);
        PDFTypicalMultipliers::setItemMultiplier(&twoItemsBuilder, "other-item", "Other", 2);
        const PDFDocument twoItems = twoItemsBuilder.build();
        PDFTypicalMultipliers reordered = PDFTypicalMultipliers::read(&twoItems);
        reordered.setItem(test.conduit.id, "Renamed Conduit", 1);
        reordered.setItem(test.conduit.id, "Renamed Conduit", 3);
        QCOMPARE(reordered.getItemMultipliers().back().id, test.conduit.id);
        PDFDocumentBuilder reorderedBuilder(&twoItems);
        QVERIFY(!PDFTypicalMultipliers::write(&reorderedBuilder, &twoItems, reordered));
    }

    // Limits
    QCOMPARE(PDFTypicalMultipliers::normalize(0), 1);
    QCOMPARE(PDFTypicalMultipliers::normalize(-5), 1);
    QCOMPARE(PDFTypicalMultipliers::normalize(100000), PDFTypicalMultipliers::MAX_MULTIPLIER);
    QCOMPARE(PDFTypicalMultipliers::formatMultiplier(4), QString("x4"));

    // Reset to 1 removes the entries
    document = setMultipliers(document, PDFTypicalMultipliers());
    storage = &document.getStorage();
    QVERIFY(PDFTypicalMultipliers::read(&document).isEmpty());
    QVERIFY(!storage->getDictionaryFromObject(storage->getObject(test.page2))->hasKey(PDFTypicalMultipliers::MULTIPLIER_KEY));
    QVERIFY(!storage->getDictionaryFromObject(storage->getObject(test.space))->hasKey(PDFTypicalMultipliers::MULTIPLIER_KEY));
    const PDFDictionary* trailer = storage->getDictionaryFromObject(storage->getTrailerDictionary());
    QVERIFY(!storage->getDictionaryFromObject(trailer->get("Root"))->hasKey(PDFTypicalMultipliers::ITEM_MULTIPLIERS_KEY));

    // A renamed space keeps its multiplier
    document = setMultipliers(document, newMultipliers);
    PDFDocumentBuilder renameBuilder(&document);
    QCOMPARE(PDFSpaces::renameSpaces(&renameBuilder, PDFSpaces::collect(&document), "Building A", "Building A-1"), 1);
    document = renameBuilder.build();
    QCOMPARE(PDFTypicalMultipliers::read(&document).getSpaceMultiplier("Building A-1"), 2);

    // A new space of the name without a multiplier: an unchanged write does not touch it,
    // a changed multiplier goes to all spaces of the name
    {
        PDFDocumentBuilder spaceBuilder(&document);
        const PDFObjectReference secondSpace = PDFSpaces::createSpace(&spaceBuilder, test.page2, QPolygonF({ QPointF(50, 50), QPointF(90, 50), QPointF(90, 90) }), "Building A-1", Qt::green, "Alice");
        PDFDocument twoSpaces = spaceBuilder.build();
        PDFTypicalMultipliers current = PDFTypicalMultipliers::read(&twoSpaces);
        QCOMPARE(current.getSpaceMultiplier("Building A-1"), 2);
        PDFDocumentBuilder unchangedBuilder(&twoSpaces);
        QVERIFY(!PDFTypicalMultipliers::write(&unchangedBuilder, &twoSpaces, current));
        current.setSpace("Building A-1", 5);
        PDFDocumentBuilder changedBuilder(&twoSpaces);
        QVERIFY(PDFTypicalMultipliers::write(&changedBuilder, &twoSpaces, current));
        twoSpaces = changedBuilder.build();
        const PDFObjectStorage* spaceStorage = &twoSpaces.getStorage();
        QCOMPARE(PDFTypicalMultipliers::readMultiplier(spaceStorage, spaceStorage->getDictionaryFromObject(spaceStorage->getObject(secondSpace))), 5);
        QCOMPARE(PDFTypicalMultipliers::readMultiplier(spaceStorage, spaceStorage->getDictionaryFromObject(spaceStorage->getObject(test.space))), 5);
    }

    // Invalid values in the document are limited
    PDFDocumentBuilder invalidBuilder(&document);
    setEntry(invalidBuilder, test.page1, PDFTypicalMultipliers::MULTIPLIER_KEY, PDFObject::createInteger(-3));
    setEntry(invalidBuilder, test.page2, PDFTypicalMultipliers::MULTIPLIER_KEY, PDFObject::createInteger(1000000));
    document = invalidBuilder.build();
    multipliers = PDFTypicalMultipliers::read(&document);
    QCOMPARE(multipliers.getSheetMultiplier(0), 1);
    QCOMPARE(multipliers.getSheetMultiplier(1), PDFTypicalMultipliers::MAX_MULTIPLIER);
}

void TypicalMultipliersTest::writeAndReadBack()
{
    TestDocument test = createTestDocument();
    const PDFDocument document = writeAndRead(setMultipliers(test.document, createMultipliers(test)));
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(2));

    const PDFTypicalMultipliers multipliers = PDFTypicalMultipliers::read(&document);
    QVERIFY(!multipliers.isEmpty());
    QCOMPARE(multipliers.getSheetMultiplier(1), 4);
    QCOMPARE(multipliers.getSpaceMultiplier("Building A"), 2);
    QCOMPARE(multipliers.getItemMultiplier(test.conduit.id), 3);
}

void TypicalMultipliersTest::summary()
{
    TestDocument test = createTestDocument();

    // Without multipliers each markup counts once
    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    QVERIFY(!PDFMarkupsList::hasMultipliers(items));
    PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    QCOMPARE(findRow(summary, "A1")->count, 3);
    QCOMPARE(findRow(summary, "A1")->markupCount, 3);
    QVERIFY(!findRow(summary, "A1")->hasMultiplier);

    const PDFDocument document = setMultipliers(test.document, createMultipliers(test));
    items = PDFMarkupsList::collect(&document);
    QVERIFY(PDFMarkupsList::hasMultipliers(items));

    auto getMultiplier = [&items](PDFObjectReference annotation)
    {
        auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
        return it != items.cend() ? it->multiplier : -1;
    };
    QCOMPARE(getMultiplier(test.countInSpace), 2);
    QCOMPARE(getMultiplier(test.countOutside), 1);
    QCOMPARE(getMultiplier(test.countPage2), 4);
    QCOMPARE(getMultiplier(test.length), 3);

    // A cloud on the x4 sheet is not a takeoff, it counts once
    QCOMPARE(getMultiplier(test.cloud), 1);

    // A1: 2 (in the space) + 1 + 4 (second sheet) = 7 of 3 markups, conduit 2 ft x 3
    summary = PDFMarkupsList::summarize(items);
    const PDFMarkupsSummaryItem* a1 = findRow(summary, "A1");
    QVERIFY(a1);
    QCOMPARE(a1->count, 7);
    QCOMPARE(a1->markupCount, 3);
    QVERIFY(a1->hasMultiplier);
    const PDFMarkupsSummaryItem* conduit = findRow(summary, "Conduit");
    QVERIFY(conduit);
    QCOMPARE(conduit->count, 3);
    QCOMPARE(conduit->markupCount, 1);
    QVERIFY(qAbs(conduit->length - 6.0) < 1e-6);
    QCOMPARE(conduit->lengthUnit, QString("ft"));

    // Grouped by the space
    summary = PDFMarkupsList::summarize(items, true);
    auto it = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.label == "A1" && item.space == "Building A"; });
    QVERIFY(it != summary.cend());
    QCOMPARE(it->count, 2);
    QCOMPARE(it->markupCount, 1);
}

void TypicalMultipliersTest::tables()
{
    TestDocument test = createTestDocument();

    // Without multipliers the tables stay as they were
    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    std::vector<QStringList> summaryTable = PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(items));
    QVERIFY(!summaryTable.front().contains("Markups"));
    QVERIFY(!PDFMarkupsList::createTable(items).front().contains("Multiplier"));

    const PDFDocument document = setMultipliers(test.document, createMultipliers(test));
    items = PDFMarkupsList::collect(&document);

    // Summary: count with the multipliers, then the count of the markups
    summaryTable = PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(items));
    const QStringList& header = summaryTable.front();
    const qsizetype countColumn = header.indexOf("Count");
    QCOMPARE(header.indexOf("Markups"), countColumn + 1);
    auto row = std::find_if(summaryTable.cbegin(), summaryTable.cend(), [](const QStringList& row) { return row.front() == "A1"; });
    QVERIFY(row != summaryTable.cend());
    QCOMPARE(row->at(countColumn), QString("7"));
    QCOMPARE(row->at(countColumn + 1), QString("3"));
    for (const QStringList& tableRow : summaryTable)
    {
        QCOMPARE(tableRow.size(), header.size());
    }

    // Markups: multiplier of each markup in the last column
    const std::vector<QStringList> table = PDFMarkupsList::createTable(items);
    QCOMPARE(table.front().back(), QString("Multiplier"));
    QStringList multipliers;
    for (size_t i = 1; i < table.size(); ++i)
    {
        QCOMPARE(table[i].size(), table.front().size());
        multipliers << table[i].back();
    }
    multipliers.sort();
    QCOMPARE(multipliers, QStringList({ "1", "1", "2", "3", "4" }));

    // PDF report with the extra column
    const QString fileName = m_temporaryDirectory.filePath("report.pdf");
    QString errorMessage;
    QVERIFY2(PDFMarkupsList::writePdfReport(fileName, "Typicals", items, &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFileInfo(fileName).size() > 0);
}

void TypicalMultipliersTest::estimate()
{
    PDFEstimateLibrary library;
    PDFCostItem fixture;
    fixture.id = "fixture";
    fixture.name = "Fixture A1";
    fixture.unit = "ea";
    fixture.unitCost = 100.0;
    library.items.push_back(fixture);

    PDFAssembly assembly;
    assembly.id = "a1";
    assembly.name = "A1";
    assembly.basis = PDFAssemblyBasis::Count;
    assembly.unit = "ea";
    assembly.components = { { "fixture", 1.0 } };
    library.assemblies.push_back(assembly);

    TestDocument test = createTestDocument();
    const PDFDocument document = setMultipliers(test.document, createMultipliers(test));
    const PDFEstimate estimate = PDFEstimator::calculate(library, PDFMarkupsList::collect(&document));
    auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "A1"; });
    QVERIFY(it != estimate.lines.cend());
    QVERIFY(it->priced);
    QVERIFY(qAbs(it->total - 700.0) < 1e-6);
}

void TypicalMultipliersTest::formulaQuantities()
{
    // Formula properties of the takeoff items and formula components of the assemblies
    // are evaluated for each markup and multiplied by its typical multiplier
    TestDocument test = createTestDocument();
    const PDFDocument document = setMultipliers(test.document, createMultipliers(test));
    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    auto conduitIt = std::find_if(items.begin(), items.end(), [&test](const PDFMarkupsListItem& item) { return item.annotation == test.length; });
    QVERIFY(conduitIt != items.end());
    QCOMPARE(conduitIt->multiplier, 3);
    conduitIt->takeoffProperties = { { "Wire", "= LengthFt * 2", "ft" } };

    // Wire: 2 ft x 2 = 4 ft of one markup, x3
    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    const PDFMarkupsSummaryItem* conduit = findRow(summary, "Conduit");
    QVERIFY(conduit);
    QCOMPARE(conduit->propertyTotals.size(), size_t(1));
    QVERIFY(qAbs(conduit->propertyTotals.front().total - 12.0) < 1e-6);

    PDFEstimateLibrary library;
    PDFCostItem wire;
    wire.id = "wire";
    wire.name = "Wire";
    wire.unit = "ft";
    wire.unitCost = 1.0;
    library.items.push_back(wire);

    PDFAssemblyComponent component;
    component.itemId = "wire";
    component.formula = "LengthFt * 2";

    PDFAssembly assembly;
    assembly.id = "conduit";
    assembly.name = "Conduit";
    assembly.basis = PDFAssemblyBasis::Length;
    assembly.unit = "ft";
    assembly.components = { component };
    library.assemblies.push_back(assembly);

    const PDFEstimate estimate = PDFEstimator::calculate(library, items);
    auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Conduit"; });
    QVERIFY(it != estimate.lines.cend());
    QVERIFY2(it->priced, qPrintable(it->note));
    QVERIFY2(qAbs(it->total - 12.0) < 1e-6, qPrintable(QString::number(it->total)));
}

void TypicalMultipliersTest::workbook()
{
    TestDocument test = createTestDocument();
    const PDFDocument document = setMultipliers(test.document, createMultipliers(test));
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFXlsxWorkbook workbook = PDFMarkupsList::createTakeoffWorkbook(items, "Typicals");
    const std::vector<PDFXlsxWorkbook::Sheet>& sheets = workbook.getSheets();
    QVERIFY(sheets.size() >= 2);
    QVERIFY(!workbook.create().isEmpty());

    // Sheet of all markups: multiplier in the last column
    const PDFXlsxWorkbook::Sheet& markups = sheets[1];
    QCOMPARE(markups.name, QString("All Markups"));
    QCOMPARE(markups.rows.front().back().text, QString("Multiplier"));
    QCOMPARE(markups.rows.size(), items.size() + 1);

    // Summary: SUMPRODUCT of the conditions, the values and the multipliers, cached values multiplied
    const PDFXlsxWorkbook::Sheet& summary = sheets[0];
    auto findRow = [&summary](const QString& label) -> const PDFXlsxWorkbook::Row*
    {
        for (const PDFXlsxWorkbook::Row& row : summary.rows)
        {
            if (!row.empty() && row.front().text == label)
            {
                return &row;
            }
        }
        return nullptr;
    };

    const PDFXlsxWorkbook::Row* a1 = findRow("A1");
    QVERIFY(a1);
    QCOMPARE(a1->size(), size_t(8));    // Item, kind, quantity, unit, 2 sheets, total, named cell of the linked workbook
    QCOMPARE((*a1)[4].type, PDFXlsxWorkbook::Cell::Type::Formula);
    QVERIFY((*a1)[4].text.startsWith("SUMPRODUCT(('All Markups'!$B$2:$B$6=1)*"));
    QCOMPARE((*a1)[4].value, 3.0);
    QCOMPARE((*a1)[5].value, 4.0);
    QCOMPARE((*a1)[6].value, 7.0);

    const PDFXlsxWorkbook::Row* conduit = findRow("Conduit");
    QVERIFY(conduit);
    QVERIFY((*conduit)[4].text.contains("'All Markups'!$G$2:$G$6"));
    QVERIFY(qAbs((*conduit)[4].value - 6.0) < 1e-6);

    // Without multipliers the formulas stay COUNTIFS / SUMIFS
    const PDFMarkupsListItems plainItems = PDFMarkupsList::collect(&test.document);
    const PDFXlsxWorkbook plainWorkbook = PDFMarkupsList::createTakeoffWorkbook(plainItems, QString(), false);
    for (const PDFXlsxWorkbook::Row& row : plainWorkbook.getSheets().front().rows)
    {
        for (const PDFXlsxWorkbook::Cell& cell : row)
        {
            QVERIFY(!cell.text.contains("SUMPRODUCT"));
        }
    }
}

void TypicalMultipliersTest::legend()
{
    TestDocument test = createTestDocument();
    const PDFDocument document = setMultipliers(test.document, createMultipliers(test));
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);

    auto getCount = [&](PDFMarkupLegendScope scope)
    {
        PDFMarkupLegendSettings settings;
        settings.scope = scope;
        const PDFMarkupLegendTable table = PDFMarkupLegend::createTable(&document, items, settings, 1, "Page 2");
        if (table.rows.empty())
        {
            return QString();
        }
        const qsizetype countColumn = table.rows.front().cells.indexOf("Count");
        for (const PDFMarkupLegendRow& row : table.rows)
        {
            if (!row.cells.isEmpty() && row.cells.front() == "A1")
            {
                return row.cells.value(countColumn);
            }
        }
        return QString();
    };

    // The legend of a sheet counts the markups drawn on it, the legend of the document the takeoff
    QCOMPARE(getCount(PDFMarkupLegendScope::Sheet), QString("1"));
    QCOMPARE(getCount(PDFMarkupLegendScope::Document), QString("7"));
}

void TypicalMultipliersTest::dialog()
{
    TestDocument test = createTestDocument();
    PDFDocument document = setMultipliers(test.document, createMultipliers(test));

    pdfviewer::PDFTypicalMultipliersDialog dialog(&document, nullptr);
    using Target = pdfviewer::PDFTypicalMultipliersDialog::Target;

    QSpinBox* sheet1 = dialog.getSpinBox(Target::Sheet, "0");
    QSpinBox* sheet2 = dialog.getSpinBox(Target::Sheet, "1");
    QSpinBox* space = dialog.getSpinBox(Target::Space, "Building A");
    QSpinBox* item = dialog.getSpinBox(Target::Item, test.conduit.id);
    QVERIFY(sheet1 && sheet2 && space && item);
    QVERIFY(!dialog.getSpinBox(Target::Space, "Building B"));
    QCOMPARE(sheet1->value(), 1);
    QCOMPARE(sheet2->value(), 4);
    QCOMPARE(space->value(), 2);
    QCOMPARE(item->value(), 3);
    QCOMPARE(dialog.getMultipliers(), PDFTypicalMultipliers::read(&document));

    QLabel* summaryLabel = dialog.findChild<QLabel*>("summaryLabel");
    QVERIFY(summaryLabel);
    QVERIFY(summaryLabel->text().contains("Building A x2"));

    // Changed in the dialog and applied to the document
    sheet1->setValue(5);
    item->setValue(1);
    QVERIFY(summaryLabel->text().contains("x5"));
    PDFDocumentPointer modified = pdfviewer::PDFTypicalMultipliersDialog::apply(&document, dialog.getMultipliers());
    QVERIFY(modified);
    PDFTypicalMultipliers multipliers = PDFTypicalMultipliers::read(modified.data());
    QCOMPARE(multipliers.getSheetMultiplier(0), 5);
    QCOMPARE(multipliers.getSheetMultiplier(1), 4);
    QCOMPARE(multipliers.getSpaceMultiplier("Building A"), 2);
    QCOMPARE(multipliers.getItemMultiplier(test.conduit.id), 1);

    // Nothing changed - no new document
    pdfviewer::PDFTypicalMultipliersDialog sameDialog(modified.data(), nullptr);
    QVERIFY(!pdfviewer::PDFTypicalMultipliersDialog::apply(modified.data(), sameDialog.getMultipliers()));

    // Reset All
    QPushButton* resetButton = sameDialog.findChild<QPushButton*>("resetAllButton");
    QVERIFY(resetButton);
    resetButton->click();
    QVERIFY(sameDialog.getMultipliers().isEmpty());
    modified = pdfviewer::PDFTypicalMultipliersDialog::apply(modified.data(), sameDialog.getMultipliers());
    QVERIFY(modified);
    QVERIFY(PDFTypicalMultipliers::read(modified.data()).isEmpty());

    // Item with a multiplier, whose markups were removed, is still listed (so it can be reset)
    PDFDocumentBuilder builder(&document);
    PDFTakeoffItems::clearItem(&builder, &document, { test.length });
    const PDFDocument withoutItem = builder.build();
    pdfviewer::PDFTypicalMultipliersDialog orphanDialog(&withoutItem, nullptr);
    QVERIFY(orphanDialog.getSpinBox(Target::Item, test.conduit.id));
    QCOMPARE(orphanDialog.getSpinBox(Target::Item, test.conduit.id)->value(), 3);

    // Empty document
    pdfviewer::PDFTypicalMultipliersDialog emptyDialog(nullptr, nullptr);
    QVERIFY(emptyDialog.getMultipliers().isEmpty());
}

void TypicalMultipliersTest::editorWindow()
{
    TestDocument test = createTestDocument();
    const QString fileName = m_temporaryDirectory.filePath("typicals.pdf");
    {
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(fileName, &test.document, false));
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Ribbon Measure > Takeoff > Multipliers, enabled with a document
    QAction* action = window.findChild<QAction*>("actionTypicalMultipliers");
    QVERIFY(action);
    QVERIFY(!action->isEnabled());
    QVERIFY(!action->icon().isNull());
    if (window.getRibbon())
    {
        pdfviewer::PDFRibbonPage* measurePage = window.getRibbon()->getPage("measure");
        QVERIFY(measurePage);
        pdfviewer::PDFRibbonGroup* group = measurePage->findGroup("takeoff");
        QVERIFY(group);
        const QList<pdfviewer::PDFRibbonButton*> buttons = group->findChildren<pdfviewer::PDFRibbonButton*>();
        QVERIFY(std::any_of(buttons.cbegin(), buttons.cend(), [action](pdfviewer::PDFRibbonButton* button) { return button->getAction() == action; }));
    }

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QVERIFY(action->isEnabled());

    // The dialog is modal: the space is set to x3 and the dialog accepted by a timer
    bool dialogSeen = false;
    QTimer::singleShot(0, this, [&dialogSeen]()
    {
        pdfviewer::PDFTypicalMultipliersDialog* dialog = qobject_cast<pdfviewer::PDFTypicalMultipliersDialog*>(QApplication::activeModalWidget());
        if (!dialog)
        {
            return;
        }
        dialogSeen = true;
        if (QSpinBox* spinBox = dialog->getSpinBox(pdfviewer::PDFTypicalMultipliersDialog::Target::Space, "Building A"))
        {
            spinBox->setValue(3);
        }
        dialog->accept();
    });
    action->trigger();
    QVERIFY(dialogSeen);
    QCOMPARE(PDFTypicalMultipliers::read(controller->getDocument()).getSpaceMultiplier("Building A"), 3);

    // Undo returns the document without the multiplier
    QAction* undoAction = window.findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    QTRY_VERIFY(undoAction->isEnabled());
    undoAction->trigger();
    QTRY_COMPARE(PDFTypicalMultipliers::read(controller->getDocument()).getSpaceMultiplier("Building A"), 1);
}

QTEST_MAIN(TypicalMultipliersTest)

#include "tst_typicalmultiplierstest.moc"
