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

#include "pdftakeoffitems.h"
#include "pdftakeoffitemswidget.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfpricelist.h"
#include "pdftakeoffruns.h"
#include "pdfxlsxwriter.h"
#include "pdfmarkupslist.h"
#include "pdfestimate.h"
#include "pdfspaces.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfplacemarkuptool.h"
#include "pdfribbon.h"
#include "pdfwidgetannotation.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"

#include <QtTest>
#include <QBuffer>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QTableWidget>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QLabel>
#include <QtMath>
#include <QMenu>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTreeWidget>

using namespace pdf;

/// Tests of the takeoff items (PDFTakeoffItems, PDFTakeoffItemLibrary, PDFTakeoffItemsWidget)
class TakeoffItemsTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }

        // The editor window saves the library of the user, it goes into the test directories
        QStandardPaths::setTestModeEnabled(true);
    }

private slots:
    void initTestCase();
    void itemJson();
    void libraryJsonAndFolders();
    void folderOperations();
    void exampleLinkedToAssemblies();
    void countMarker();
    void assignItem();
    void assignedStampIsCount();
    void clearAndUpdateItem();
    void estimateUsesLinkedAssembly();
    void newMarkupsGetItem();
    void keptDataAndSafeLinks();
    void createItemsFromMarkups();
    void documentItems();
    void libraryDescription();
    void dialogs();
    void propertiesJson();
    void propertiesInMarkups();
    void formulaContext();
    void estimateFormulas();
    void propertiesDialogs();
    void pickLists();
    void slopeParsing();
    void slopeAndVolume();
    void slopeAndVolumeDialog();
    void tableImport();
    void tableImportKinds();
    void tableImportRoundTrip();
    void tableImportNotes();
    void tableImportExportFiles();
    void editorWindow();
    void screenshot();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference length;      ///< Measured polyline "Conduit", 2 ft
        PDFObjectReference area;        ///< Measured polygon "Parking", 1 sq ft
        PDFObjectReference count;       ///< Fixture count marker A1
        PDFObjectReference count2;      ///< Fixture count marker A1
        PDFObjectReference cloud;       ///< Revision cloud
        PDFObjectReference stamp;       ///< Stamp
    };

    static TestDocument createTestDocument(int rotation = 0);
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure(PDFReal factor);
    static PDFObjectReference addLength(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF start, PDFReal length, const QString& subject);
    static PDFDocument writeAndRead(const PDFDocument& document);
    static const PDFMarkupsListItem* findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation);
    static PDFTakeoffItem createItem(const QString& name, PDFTakeoffItemKind kind, const QString& folder = QString());
    static QString getSubject(const PDFDocument& document, PDFObjectReference annotation);
    static QColor getColor(const PDFDocument& document, PDFObjectReference annotation);

    QTemporaryDir m_temporaryDirectory;
};

void TakeoffItemsTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("TakeoffItems");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());

    // Libraries of the user, which the editor window uses, start empty
    QFile::remove(PDFTakeoffItemLibrary::getDefaultFileName());
    QFile::remove(PDFEstimateLibrary::getDefaultFileName());
}

void TakeoffItemsTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject TakeoffItemsTest::createMeasure(PDFReal factor)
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

PDFObjectReference TakeoffItemsTest::addLength(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF start, PDFReal length, const QString& subject)
{
    // Polyline of four points (three points would be an angle), one point is 1/72 ft
    const QPolygonF polyline({ start, start + QPointF(length * 0.5, 0.0), start + QPointF(length * 0.5, length * 0.25), start + QPointF(length * 0.75, length * 0.25) });
    const PDFObjectReference annotation = builder.createAnnotationPolygon(page, polyline, 1.0, QColor(), Qt::blue, "Alice", subject, QString());
    setEntry(builder, annotation, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, annotation, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, annotation, "Measure", createMeasure(1.0 / 72.0));
    return annotation;
}

TakeoffItemsTest::TestDocument TakeoffItemsTest::createTestDocument(int rotation)
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page = builder.appendPage(QRectF(0, 0, 792, 612));
    if (rotation != 0)
    {
        setEntry(builder, result.page, "Rotate", PDFObject::createInteger(rotation));
    }

    // 72 + 36 + 36 = 144 pt = 2 ft
    result.length = addLength(builder, result.page, QPointF(300, 300), 144.0, "Conduit");

    result.area = builder.createAnnotationPolygon(result.page, QPolygonF({ QPointF(100, 100), QPointF(172, 100), QPointF(172, 172), QPointF(100, 172) }), 1.0, QColor(), Qt::green, "Alice", "Parking", "A = 1 sq ft");
    setEntry(builder, result.area, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, result.area, "Measure", createMeasure(1.0 / 72.0));

    auto createCount = [&](QRectF rect, const QString& type)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(result.page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
        PDFObjectFactory typeFactory;
        typeFactory << type;
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };
    result.count = createCount(QRectF(500, 500, 10, 10), "A1");
    result.count2 = createCount(QRectF(520, 500, 10, 10), "A1");

    result.cloud = builder.createAnnotationSquare(result.page, QRectF(200, 400, 100, 60), 1.0, QColor(), Qt::red, "Bob", "Revision", "Move the pole");
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << WrapName("C");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("I");
    factory << 1.0;
    factory.endDictionaryItem();
    factory.endDictionary();
    setEntry(builder, result.cloud, "BE", factory.takeObject());

    result.stamp = builder.createAnnotationStamp(result.page, QRectF(600, 100, 60, 30), Stamp::Approved, "Bob", "Pole Tag", "P1");

    result.document = builder.build();
    return result;
}

PDFDocument TakeoffItemsTest::writeAndRead(const PDFDocument& document)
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

const PDFMarkupsListItem* TakeoffItemsTest::findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation)
{
    auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
    return it != items.cend() ? &*it : nullptr;
}

PDFTakeoffItem TakeoffItemsTest::createItem(const QString& name, PDFTakeoffItemKind kind, const QString& folder)
{
    PDFTakeoffItem item;
    item.id = PDFEstimateLibrary::createId();
    item.name = name;
    item.kind = kind;
    item.folder = folder;
    item.color = QColor(0, 128, 255);
    return item;
}

QString TakeoffItemsTest::getSubject(const PDFDocument& document, PDFObjectReference annotation)
{
    PDFAnnotationPtr parsed = PDFAnnotation::parse(&document.getStorage(), annotation);
    return parsed && parsed->asMarkupAnnotation() ? parsed->asMarkupAnnotation()->getSubject() : QString();
}

QColor TakeoffItemsTest::getColor(const PDFDocument& document, PDFObjectReference annotation)
{
    PDFAnnotationPtr parsed = PDFAnnotation::parse(&document.getStorage(), annotation);
    return parsed ? PDFAnnotation::getFillColorFromAnnotationColor(parsed->getColor(), 1.0) : QColor();
}

void TakeoffItemsTest::itemJson()
{
    PDFTakeoffItem item = createItem("SL1", PDFTakeoffItemKind::Count, "Site Lighting/Poles");
    item.description = "Pole light";
    item.shape = PDFTakeoffMarkerShape::Triangle;
    item.markerSize = 18.0;
    item.lineWidth = 2.0;
    item.assemblyId = "assembly-1";

    const PDFTakeoffItem readItem = PDFTakeoffItem::fromJson(item.toJson());
    QCOMPARE(readItem, item);
    QCOMPARE(item.getPath(), QString("Site Lighting/Poles/SL1"));

    // Unknown kind makes an invalid item, unknown shape is a circle, wrong sizes are ignored
    QJsonObject object = item.toJson();
    object["kind"] = "volume";
    QVERIFY(!PDFTakeoffItem::fromJson(object).isValid());
    object = item.toJson();
    object["shape"] = "Star";
    object["markerSize"] = -5;
    object["lineWidth"] = 1e9;
    object["folder"] = " /Site Lighting// Poles / ";
    const PDFTakeoffItem fixedItem = PDFTakeoffItem::fromJson(object);
    QVERIFY(fixedItem.isValid());
    QCOMPARE(fixedItem.shape, PDFTakeoffMarkerShape::Circle);
    QCOMPARE(fixedItem.markerSize, 12.0);
    QCOMPARE(fixedItem.lineWidth, 1.5);
    QCOMPARE(fixedItem.folder, QString("Site Lighting/Poles"));

    for (int i = 0; i < int(PDFTakeoffItemKind::LastKind); ++i)
    {
        QCOMPARE(PDFTakeoffItems::getKindFromKey(PDFTakeoffItems::getKindKey(PDFTakeoffItemKind(i))), PDFTakeoffItemKind(i));
        QVERIFY(!PDFTakeoffItems::getKindName(PDFTakeoffItemKind(i)).isEmpty());
    }
    for (int i = 0; i < int(PDFTakeoffMarkerShape::LastShape); ++i)
    {
        QCOMPARE(PDFTakeoffItems::getShapeFromKey(PDFTakeoffItems::getShapeKey(PDFTakeoffMarkerShape(i))), PDFTakeoffMarkerShape(i));
    }
}

void TakeoffItemsTest::libraryJsonAndFolders()
{
    PDFTakeoffItemLibrary library;
    library.folders << "Empty Folder";
    library.items.push_back(createItem("SL10", PDFTakeoffItemKind::Count, "Site Lighting/Poles"));
    library.items.push_back(createItem("SL2", PDFTakeoffItemKind::Count, "Site Lighting/Poles"));
    library.items.push_back(createItem("Trench 24 in", PDFTakeoffItemKind::Length, "Site Work"));
    library.items.push_back(createItem("Paving", PDFTakeoffItemKind::Area));

    bool ok = false;
    const PDFTakeoffItemLibrary readLibrary = PDFTakeoffItemLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(readLibrary, library);

    // Parent folders are listed, natural order
    QCOMPARE(library.getAllFolders(), QStringList({ "Empty Folder", "Site Lighting", "Site Lighting/Poles", "Site Work" }));
    const std::vector<const PDFTakeoffItem*> poles = library.getItemsOfFolder("Site Lighting/Poles");
    QCOMPARE(poles.size(), size_t(2));
    QCOMPARE(poles[0]->name, QString("SL2"));
    QCOMPARE(poles[1]->name, QString("SL10"));
    QCOMPARE(library.getItemsOfFolder(QString()).size(), size_t(1));

    QVERIFY(library.findItemByName(" trench  24 IN"));
    QVERIFY(!library.findItemByName("Trench"));
    QVERIFY(library.findItem(library.items[0].id));
    QVERIFY(!library.findItem(QString()));

    // Invalid items and duplicate ids are skipped
    QJsonArray items;
    items.append(library.items[0].toJson());
    items.append(library.items[0].toJson());
    QJsonObject invalid;
    invalid["name"] = "No id";
    items.append(invalid);
    QJsonObject object;
    object["items"] = items;
    const PDFTakeoffItemLibrary skipped = PDFTakeoffItemLibrary::fromJson(QJsonDocument(object).toJson());
    QCOMPARE(skipped.items.size(), size_t(1));

    PDFTakeoffItemLibrary::fromJson("not json", &ok);
    QVERIFY(!ok);

    // File round trip
    const QString fileName = m_temporaryDirectory.filePath("library/takeoff-items.json");
    QVERIFY(PDFTakeoffItemLibrary::save(library, fileName));
    QCOMPARE(PDFTakeoffItemLibrary::load(fileName), library);
    QVERIFY(PDFTakeoffItemLibrary::load(m_temporaryDirectory.filePath("missing.json")).isEmpty());
}

void TakeoffItemsTest::folderOperations()
{
    PDFTakeoffItemLibrary library;
    library.folders << "Site Lighting/Poles/Empty";
    library.items.push_back(createItem("SL1", PDFTakeoffItemKind::Count, "Site Lighting/Poles"));
    library.items.push_back(createItem("WP1", PDFTakeoffItemKind::Count, "Site Lighting"));
    library.items.push_back(createItem("Trench", PDFTakeoffItemKind::Length, "Site Lighting Extra"));

    library.renameFolder("Site Lighting", "Lighting/Site");
    QCOMPARE(library.findItemByName("SL1")->folder, QString("Lighting/Site/Poles"));
    QCOMPARE(library.findItemByName("WP1")->folder, QString("Lighting/Site"));
    QCOMPARE(library.findItemByName("Trench")->folder, QString("Site Lighting Extra"));
    QVERIFY(library.getAllFolders().contains("Lighting/Site/Poles/Empty"));

    library.removeFolder("Lighting/Site/Poles");
    QVERIFY(!library.findItemByName("SL1"));
    QVERIFY(library.findItemByName("WP1"));
    QVERIFY(!library.getAllFolders().contains("Lighting/Site/Poles/Empty"));

    // Merge adds only new ids, setItem replaces
    PDFTakeoffItem item = createItem("Pull Box", PDFTakeoffItemKind::Count);
    QCOMPARE(library.merge({ item, *library.findItemByName("WP1") }), 1);
    item.name = "  Pull Box 2 ";
    library.setItem(item);
    QCOMPARE(library.findItem(item.id)->name, QString("Pull Box 2"));
    library.removeItem(item.id);
    QVERIFY(!library.findItem(item.id));
}

void TakeoffItemsTest::exampleLinkedToAssemblies()
{
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    const PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::createExample(&estimateLibrary);
    QVERIFY(library.items.size() >= 5);

    const PDFTakeoffItem* pole = library.findItemByName("SL1");
    QVERIFY(pole);
    QCOMPARE(pole->kind, PDFTakeoffItemKind::Count);
    QVERIFY(estimateLibrary.findAssembly(pole->assemblyId));
    QCOMPARE(estimateLibrary.findAssembly(pole->assemblyId)->name, QString("SL1"));

    const PDFTakeoffItem* trench = library.findItemByName("Trench");
    QVERIFY(trench);
    QCOMPARE(trench->kind, PDFTakeoffItemKind::Length);
    QCOMPARE(estimateLibrary.findAssembly(trench->assemblyId)->basis, PDFAssemblyBasis::Length);

    bool hasArea = false;
    for (const PDFTakeoffItem& item : library.items)
    {
        QVERIFY(item.isValid());
        QVERIFY(!item.folder.isEmpty());
        hasArea = hasArea || item.kind == PDFTakeoffItemKind::Area;
    }
    QVERIFY(hasArea);

    // Without a price library, the items have no assemblies
    for (const PDFTakeoffItem& item : PDFTakeoffItemLibrary::createExample(nullptr).items)
    {
        QVERIFY(item.assemblyId.isEmpty());
    }
}

void TakeoffItemsTest::countMarker()
{
    for (int rotation : { 0, 90 })
    {
        TestDocument test = createTestDocument(rotation);
        PDFTakeoffItem item = createItem("SL1", PDFTakeoffItemKind::Count, "Site Lighting/Poles");
        item.shape = PDFTakeoffMarkerShape::Triangle;
        item.markerSize = 20.0;
        item.assemblyId = "assembly-1";
        item.description = "Pole light";

        PDFDocumentBuilder builder(&test.document);
        const PDFObjectReference marker = PDFTakeoffItems::createCountMarker(&builder, test.page, QPointF(400, 300), item, rotation, "Carol");
        QVERIFY(marker.isValid());
        const PDFDocument document = writeAndRead(builder.build());

        const PDFMarkupsListItems markups = PDFMarkupsList::collect(&document);
        const PDFMarkupsListItem* markup = findItem(markups, marker);
        QVERIFY(markup);
        QCOMPARE(markup->kind, PDFMarkupKind::Count);
        QCOMPARE(markup->subject, QString("SL1"));
        QCOMPARE(markup->getLabel(), QString("SL1"));
        QCOMPARE(markup->author, QString("Carol"));
        QCOMPARE(markup->takeoffItemId, item.id);
        QCOMPARE(markup->takeoffItemPath, QString("Site Lighting/Poles/SL1"));
        QCOMPARE(markup->takeoffAssemblyId, QString("assembly-1"));
        QVERIFY(markup->rectangle.contains(QPointF(400, 300)));

        // It is a marker of the fixture count too
        const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(marker));
        QVERIFY(dictionary);
        PDFDocumentDataLoaderDecorator loader(&document);
        QCOMPARE(loader.readTextStringFromDictionary(dictionary, "PDF4QT_FixtureType", QString()), QString("SL1"));
        QCOMPARE(loader.readNameFromDictionary(dictionary, "PDF4QT_FixtureShape"), QByteArray("Triangle"));
        QCOMPARE(loader.readNumberFromDictionary(dictionary, "PDF4QT_FixtureSize", 0.0), 20.0);
        QVERIFY(dictionary->hasKey("AP"));

        const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(&document, marker);
        QVERIFY(assignment.isValid());
        QCOMPARE(assignment.kind, PDFTakeoffItemKind::Count);
        QCOMPARE(assignment.folder, QString("Site Lighting/Poles"));

        // The summary row knows the item and its assembly
        const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(markups);
        auto it = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& row) { return row.label == "SL1"; });
        QVERIFY(it != summary.cend());
        QCOMPARE(it->count, 1);
        QCOMPARE(it->takeoffItemId, item.id);
        QCOMPARE(it->assemblyId, QString("assembly-1"));
    }
}

void TakeoffItemsTest::assignItem()
{
    TestDocument test = createTestDocument();
    const PDFTakeoffItem trench = createItem("Trench 24 in", PDFTakeoffItemKind::Length, "Site Work");
    const PDFTakeoffItem paving = createItem("Paving", PDFTakeoffItemKind::Area);
    const PDFTakeoffItem pole = createItem("SL1", PDFTakeoffItemKind::Count);

    PDFDocumentBuilder builder(&test.document);
    const std::vector<PDFObjectReference> all = { test.length, test.area, test.count, test.cloud, test.stamp };

    // Only the compatible markups get the item
    QCOMPARE(PDFTakeoffItems::assignItem(&builder, &test.document, all, trench), std::vector<PDFObjectReference>({ test.length }));
    QCOMPARE(PDFTakeoffItems::assignItem(&builder, &test.document, all, paving), std::vector<PDFObjectReference>({ test.area, test.cloud }));
    QCOMPARE(PDFTakeoffItems::assignItem(&builder, &test.document, { test.count }, pole), std::vector<PDFObjectReference>({ test.count }));
    QVERIFY(PDFTakeoffItems::assignItem(&builder, &test.document, all, PDFTakeoffItem()).empty());
    const PDFDocument document = writeAndRead(builder.build());

    QCOMPARE(getSubject(document, test.length), QString("Trench 24 in"));
    QCOMPARE(getColor(document, test.length), trench.color);
    QCOMPARE(getSubject(document, test.area), QString("Paving"));
    QCOMPARE(getSubject(document, test.count), QString("SL1"));

    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&document);
    QCOMPARE(findItem(markups, test.length)->kind, PDFMarkupKind::Length);
    QCOMPARE(findItem(markups, test.length)->getLabel(), QString("Trench 24 in"));
    QCOMPARE(findItem(markups, test.length)->takeoffItemPath, QString("Site Work/Trench 24 in"));
    QVERIFY(qAbs(findItem(markups, test.length)->length - 2.0) < 1e-3); // The scale is written with 6 decimals
    QCOMPARE(findItem(markups, test.area)->kind, PDFMarkupKind::Area);
    QCOMPARE(findItem(markups, test.cloud)->kind, PDFMarkupKind::Cloud);
    QCOMPARE(findItem(markups, test.cloud)->takeoffItemId, paving.id);

    // The count marker is priced as the item, but it stays a fixture of its own type A1
    // (a generic item - Pole Light - assigned to the markers of more types keeps their counts)
    PDFDocumentDataLoaderDecorator loader(&document);
    const PDFDictionary* countDictionary = document.getDictionaryFromObject(document.getObjectByReference(test.count));
    QCOMPARE(loader.readTextStringFromDictionary(countDictionary, "PDF4QT_FixtureType", QString()), QString("A1"));
    QCOMPARE(findItem(markups, test.count)->getLabel(), QString("SL1"));
    QCOMPARE(findItem(markups, test.count2)->getLabel(), QString("A1"));

    // A marker placed by the item follows the item
    {
        PDFDocument placedDocument = document;
        PDFDocumentBuilder placeBuilder(&placedDocument);
        const PDFObjectReference placed = PDFTakeoffItems::createCountMarker(&placeBuilder, test.page, QPointF(450, 300), pole, 0, "Carol");
        placedDocument = placeBuilder.build();
        PDFDocumentBuilder changeBuilder(&placedDocument);
        const PDFTakeoffItem pole2 = createItem("SL2", PDFTakeoffItemKind::Count);
        QCOMPARE(PDFTakeoffItems::assignItem(&changeBuilder, &placedDocument, { placed, test.count }, pole2).size(), size_t(2));
        const PDFDocument changedDocument = changeBuilder.build();
        PDFDocumentDataLoaderDecorator changedLoader(&changedDocument);
        auto getType = [&](PDFObjectReference reference) { return changedLoader.readTextStringFromDictionary(changedDocument.getDictionaryFromObject(changedDocument.getObjectByReference(reference)), "PDF4QT_FixtureType", QString()); };
        QCOMPARE(getType(placed), QString("SL2"));
        QCOMPARE(getType(test.count), QString("A1"));
    }

    // Width of the lines of a length, the marker keeps its border
    const PDFDictionary* lengthDictionary = document.getDictionaryFromObject(document.getObjectByReference(test.length));
    QCOMPARE(loader.readNumberFromDictionary(document.getDictionaryFromObject(lengthDictionary->get("BS")), "W", 0.0), trench.lineWidth);

    // A subject changed by another application does not change the item of the markup
    PDFDocument changedDocument = document;
    {
        PDFDocumentBuilder changeBuilder(&changedDocument);
        PDFObjectFactory factory;
        factory << QString("Something else");
        setEntry(changeBuilder, test.length, "Subj", factory.takeObject());
        changedDocument = changeBuilder.build();
    }
    QCOMPARE(findItem(PDFMarkupsList::collect(&changedDocument), test.length)->getLabel(), QString("Trench 24 in"));

    // Restyle can be switched off
    PDFDocumentBuilder plainBuilder(&test.document);
    PDFTakeoffItems::assignItem(&plainBuilder, &test.document, { test.length }, trench, false);
    const PDFDocument plainDocument = plainBuilder.build();
    QCOMPARE(getColor(plainDocument, test.length), QColor(Qt::blue));
    QCOMPARE(getSubject(plainDocument, test.length), QString("Trench 24 in"));
}

void TakeoffItemsTest::assignedStampIsCount()
{
    TestDocument test = createTestDocument();
    QCOMPARE(PDFMarkupsList::getMarkupKind(&test.document.getStorage(), test.stamp), PDFMarkupKind::Stamp);

    const PDFTakeoffItem poleTag = createItem("Pole", PDFTakeoffItemKind::Count);
    PDFDocumentBuilder builder(&test.document);
    QCOMPARE(PDFTakeoffItems::assignItem(&builder, &test.document, { test.stamp }, poleTag).size(), size_t(1));
    const PDFDocument document = builder.build();

    // Stamp of a count item is counted, but it is not a fixture count marker
    QCOMPARE(PDFMarkupsList::getMarkupKind(&document.getStorage(), test.stamp), PDFMarkupKind::Count);
    QCOMPARE(PDFMarkupsList::getMarkupKind(&document.getStorage(), test.stamp, true), PDFMarkupKind::Stamp);
    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(test.stamp));
    QVERIFY(!dictionary->hasKey("PDF4QT_FixtureType"));

    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(PDFMarkupsList::collect(&document));
    auto it = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& row) { return row.label == "Pole"; });
    QVERIFY(it != summary.cend());
    QCOMPARE(it->kind, PDFMarkupKind::Count);

    // The stamp can get another count item
    const PDFTakeoffItem other = createItem("Pole 2", PDFTakeoffItemKind::Count);
    PDFDocumentBuilder otherBuilder(&document);
    QCOMPARE(PDFTakeoffItems::assignItem(&otherBuilder, &document, { test.stamp }, other).size(), size_t(1));

    // Popups and non-markups are not markups
    QCOMPARE(PDFMarkupsList::getMarkupKind(&document.getStorage(), PDFObjectReference()), PDFMarkupKind::Other);
    QCOMPARE(PDFMarkupsList::getMarkupKind(nullptr, test.stamp), PDFMarkupKind::Other);
}

void TakeoffItemsTest::clearAndUpdateItem()
{
    TestDocument test = createTestDocument();
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);

    PDFDocumentBuilder builder(&test.document);
    PDFTakeoffItems::assignItem(&builder, &test.document, { test.length }, trench);
    PDFDocument document = builder.build();
    QCOMPARE(PDFTakeoffItems::getItemAnnotations(&document, trench.id), std::vector<PDFObjectReference>({ test.length }));
    QVERIFY(PDFTakeoffItems::getItemAnnotations(&document, QString()).empty());

    // Changed item: its markups follow
    trench.name = "Trench 36 in";
    trench.color = QColor(255, 128, 0);
    trench.assemblyId = "trench-36";
    {
        PDFDocumentBuilder updateBuilder(&document);
        QCOMPARE(PDFTakeoffItems::updateItemMarkups(&updateBuilder, &document, trench), 1);
        document = updateBuilder.build();
    }
    QCOMPARE(getSubject(document, test.length), QString("Trench 36 in"));
    QCOMPARE(getColor(document, test.length), trench.color);
    QCOMPARE(PDFTakeoffItems::getAssignment(&document, test.length).assemblyId, QString("trench-36"));

    // Assembly removed from the item
    trench.assemblyId.clear();
    {
        PDFDocumentBuilder updateBuilder(&document);
        PDFTakeoffItems::updateItemMarkups(&updateBuilder, &document, trench);
        document = updateBuilder.build();
    }
    QVERIFY(PDFTakeoffItems::getAssignment(&document, test.length).assemblyId.isEmpty());

    // Clear keeps the subject and the style
    {
        PDFDocumentBuilder clearBuilder(&document);
        QCOMPARE(PDFTakeoffItems::clearItem(&clearBuilder, &document, { test.length, test.area }), 1);
        document = clearBuilder.build();
    }
    QVERIFY(!PDFTakeoffItems::getAssignment(&document, test.length).isValid());
    QCOMPARE(getSubject(document, test.length), QString("Trench 36 in"));
    QVERIFY(findItem(PDFMarkupsList::collect(&document), test.length)->takeoffItemId.isEmpty());
}

void TakeoffItemsTest::estimateUsesLinkedAssembly()
{
    PDFEstimateLibrary estimateLibrary;
    PDFCostItem trenching;
    trenching.id = "trenching";
    trenching.name = "Trenching";
    trenching.unit = "ft";
    trenching.unitCost = 10.0;
    estimateLibrary.items.push_back(trenching);

    PDFAssembly trenchAssembly;
    trenchAssembly.id = "trench-assembly";
    trenchAssembly.name = "Trench, 24 in deep";
    trenchAssembly.basis = PDFAssemblyBasis::Length;
    trenchAssembly.unit = "ft";
    trenchAssembly.components = { { "trenching", 1.0 } };
    estimateLibrary.assemblies.push_back(trenchAssembly);

    // Assembly of the name of the item would be used without the link
    PDFAssembly byName = trenchAssembly;
    byName.id = "by-name";
    byName.name = "Trench";
    byName.components = { { "trenching", 100.0 } };
    estimateLibrary.assemblies.push_back(byName);

    TestDocument test = createTestDocument();
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);
    trench.assemblyId = "trench-assembly";

    PDFDocumentBuilder builder(&test.document);
    PDFTakeoffItems::assignItem(&builder, &test.document, { test.length }, trench);
    PDFDocument document = builder.build();

    PDFEstimate estimate = PDFEstimator::calculate(estimateLibrary, PDFMarkupsList::collect(&document));
    auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
    QVERIFY(it != estimate.lines.cend());
    QVERIFY(it->priced);
    QCOMPARE(it->assemblyId, QString("trench-assembly"));
    QVERIFY(qAbs(it->total - 20.0) < 1e-6);
    QCOMPARE(std::count_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; }), 1);

    // Missing linked assembly: the assembly of the name is used
    trench.assemblyId = "missing";
    {
        PDFDocumentBuilder updateBuilder(&document);
        PDFTakeoffItems::updateItemMarkups(&updateBuilder, &document, trench);
        document = updateBuilder.build();
    }
    estimate = PDFEstimator::calculate(estimateLibrary, PDFMarkupsList::collect(&document));
    it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
    QVERIFY(it != estimate.lines.cend());
    QCOMPARE(it->assemblyId, QString("by-name"));
    QVERIFY(qAbs(it->total - 2000.0) < 1e-6);
}

void TakeoffItemsTest::newMarkupsGetItem()
{
    TestDocument test = createTestDocument();
    const PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference newLength = addLength(builder, test.page, QPointF(100, 500), 72.0, "Polyline");
    const PDFObjectReference newPolygon = builder.createAnnotationPolygon(test.page, QPolygonF({ QPointF(10, 10), QPointF(50, 10), QPointF(50, 50) }), 1.0, QColor(), Qt::red, "Alice", "Polygon", QString());
    const PDFObjectReference reply = builder.createAnnotationText(test.page, QRectF(10, 10, 10, 10), TextAnnotationIcon::Comment, "Alice", QString(), "Reply", false);
    setEntry(builder, reply, "IRT", PDFObject::createReference(newLength));
    const PDFDocument newDocument = builder.build();

    const std::vector<PDFObjectReference> newAnnotations = PDFTakeoffItems::findNewAnnotations(&test.document, &newDocument);
    QVERIFY(std::find(newAnnotations.cbegin(), newAnnotations.cend(), newLength) != newAnnotations.cend());
    QVERIFY(std::find(newAnnotations.cbegin(), newAnnotations.cend(), test.length) == newAnnotations.cend());

    // Only the new length gets the item (the existing one, the polygon and the reply don't)
    PDFDocumentBuilder filterBuilder(&newDocument);
    QCOMPARE(PDFTakeoffItems::assignToNewMarkups(&filterBuilder, &test.document, &newDocument, trench), std::vector<PDFObjectReference>({ newLength }));
    const PDFDocument filteredDocument = filterBuilder.build();
    QCOMPARE(getSubject(filteredDocument, newLength), QString("Trench"));
    QCOMPARE(getSubject(filteredDocument, test.length), QString("Conduit"));
    QVERIFY(!PDFTakeoffItems::getAssignment(&filteredDocument, newPolygon).isValid());
    QVERIFY(!PDFTakeoffItems::getAssignment(&filteredDocument, reply).isValid());

    // A markup, which has an item already, keeps it
    PDFDocumentBuilder secondBuilder(&filteredDocument);
    QVERIFY(PDFTakeoffItems::assignToNewMarkups(&secondBuilder, &test.document, &filteredDocument, createItem("Conduit", PDFTakeoffItemKind::Length)).empty());
    QVERIFY(PDFTakeoffItems::findNewAnnotations(nullptr, &newDocument).empty());
}

void TakeoffItemsTest::keptDataAndSafeLinks()
{
    TestDocument test = createTestDocument();

    // The fixture description of a marker stays, when the item has no description
    PDFDocument document;
    {
        PDFDocumentBuilder builder(&test.document);
        PDFObjectFactory factory;
        factory << QString("Pole light 20 ft");
        setEntry(builder, test.count, "PDF4QT_FixtureDescription", factory.takeObject());
        const PDFDocument describedDocument = builder.build();
        PDFDocumentBuilder assignBuilder(&describedDocument);
        PDFTakeoffItems::assignItem(&assignBuilder, &describedDocument, { test.count }, createItem("SL1", PDFTakeoffItemKind::Count));
        document = assignBuilder.build();
    }
    PDFDocumentDataLoaderDecorator loader(&document);
    const PDFDictionary* countDictionary = document.getDictionaryFromObject(document.getObjectByReference(test.count));
    QCOMPARE(loader.readTextStringFromDictionary(countDictionary, "PDF4QT_FixtureDescription", QString()), QString("Pole light 20 ft"));
    QCOMPARE(loader.readTextStringFromDictionary(countDictionary, "PDF4QT_FixtureType", QString()), QString("A1"));

    // A new item is linked only to the single assembly of its name and kind
    PDFEstimateLibrary estimateLibrary;
    PDFAssembly lengthAssembly;
    lengthAssembly.id = "trench-length";
    lengthAssembly.name = "Trench";
    lengthAssembly.basis = PDFAssemblyBasis::Length;
    estimateLibrary.assemblies.push_back(lengthAssembly);
    QCOMPARE(PDFTakeoffItems::findAssemblyForItem(&estimateLibrary, "trench", PDFTakeoffItemKind::Length), QString("trench-length"));
    QVERIFY(PDFTakeoffItems::findAssemblyForItem(&estimateLibrary, "Trench", PDFTakeoffItemKind::Count).isEmpty());
    QVERIFY(PDFTakeoffItems::findAssemblyForItem(nullptr, "Trench", PDFTakeoffItemKind::Length).isEmpty());
    PDFAssembly countAssembly = lengthAssembly;
    countAssembly.id = "trench-mobilization";
    countAssembly.basis = PDFAssemblyBasis::Count;
    estimateLibrary.assemblies.push_back(countAssembly);
    QVERIFY(PDFTakeoffItems::findAssemblyForItem(&estimateLibrary, "Trench", PDFTakeoffItemKind::Length).isEmpty());

    // A summary row of markups linked to different assemblies is priced by its label
    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    PDFMarkupsListItem linked = *findItem(items, test.length);
    linked.takeoffItemId = "item";
    linked.takeoffAssemblyId = "assembly";
    PDFMarkupsListItem unlinked = *findItem(items, test.length);
    QCOMPARE(PDFMarkupsList::summarize({ linked, linked }).front().assemblyId, QString("assembly"));
    const PDFMarkupsSummaryItems mixed = PDFMarkupsList::summarize({ linked, unlinked });
    QCOMPARE(mixed.size(), size_t(1));
    QVERIFY(mixed.front().assemblyId.isEmpty());
    QCOMPARE(mixed.front().takeoffItemId, QString("item"));

    // Spaces are not markups, they never get an item
    PDFDocumentBuilder spaceBuilder(&test.document);
    const PDFObjectReference space = PDFSpaces::createSpace(&spaceBuilder, test.page, QPolygonF({ QPointF(0, 0), QPointF(300, 0), QPointF(300, 300) }), "Lot 1", Qt::green, "Alice");
    const PDFObjectReference newArea = spaceBuilder.createAnnotationPolygon(test.page, QPolygonF({ QPointF(10, 10), QPointF(50, 10), QPointF(50, 50) }), 1.0, QColor(), Qt::red, "Alice", "Polygon", QString());
    setEntry(spaceBuilder, newArea, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(spaceBuilder, newArea, "Measure", createMeasure(1.0 / 72.0));
    const PDFDocument spaceDocument = spaceBuilder.build();
    QCOMPARE(PDFMarkupsList::getMarkupKind(&spaceDocument.getStorage(), space), PDFMarkupKind::Other);
    PDFDocumentBuilder filterBuilder(&spaceDocument);
    QCOMPARE(PDFTakeoffItems::assignToNewMarkups(&filterBuilder, &test.document, &spaceDocument, createItem("Paving", PDFTakeoffItemKind::Area)), std::vector<PDFObjectReference>({ newArea }));

    // A damaged library file is reported, a missing one is an empty library
    QTemporaryDir directory;
    const QString fileName = directory.filePath("takeoff-items.json");
    bool ok = false;
    QVERIFY(PDFTakeoffItemLibrary::load(fileName, &ok).items.empty());
    QVERIFY(ok);
    {
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("{ \"items\": [ ,");
    }
    QVERIFY(PDFTakeoffItemLibrary::load(fileName, &ok).items.empty());
    QVERIFY(!ok);

    // The panel keeps the damaged file as a backup, when it saves the library
    pdfviewer::PDFTakeoffItemsWidget widget(nullptr, nullptr, fileName, directory.filePath("estimate-library.json"));
    PDFTakeoffItemLibrary library;
    library.items.push_back(createItem("SL1", PDFTakeoffItemKind::Count));
    widget.setLibrary(library);
    QVERIFY(QFile::exists(fileName + ".bak"));
    QVERIFY(PDFTakeoffItemLibrary::load(fileName, &ok).findItemByName("SL1"));
    QVERIFY(ok);
}

void TakeoffItemsTest::createItemsFromMarkups()
{
    TestDocument test = createTestDocument();
    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&test.document);

    PDFTakeoffItemLibrary library;
    library.items.push_back(createItem("Parking", PDFTakeoffItemKind::Area));

    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    PDFTakeoffItemList items = PDFTakeoffItems::createItemsFromMarkups(markups, library, &estimateLibrary, " From Document/ ");

    // A1 (count), Conduit (length); Parking is in the library already; clouds and stamps are not a takeoff
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(items[0].name, QString("A1"));
    QCOMPARE(items[0].kind, PDFTakeoffItemKind::Count);
    QCOMPARE(items[0].folder, QString("From Document"));
    QCOMPARE(items[0].color, QColor(Qt::black));
    QCOMPARE(items[1].name, QString("Conduit"));
    QCOMPARE(items[1].kind, PDFTakeoffItemKind::Length);
    QCOMPARE(items[1].color, QColor(Qt::blue));
    QVERIFY(items[0].assemblyId.isEmpty());

    QCOMPARE(PDFTakeoffItems::findMarkupsOfLabel(markups, items[0]), std::vector<PDFObjectReference>({ test.count, test.count2 }));
    QCOMPARE(PDFTakeoffItems::findMarkupsOfLabel(markups, items[1]), std::vector<PDFObjectReference>({ test.length }));

    // The assembly of the same name is linked
    TestDocument poleDocument = createTestDocument();
    PDFDocumentBuilder builder(&poleDocument.document);
    const PDFObjectReference poleMarker = builder.createAnnotationCircle(poleDocument.page, QRectF(50, 50, 10, 10), 1.0, Qt::red, Qt::red, "Alice", "SL1", "SL1");
    PDFObjectFactory factory;
    factory << QString("SL1");
    setEntry(builder, poleMarker, "PDF4QT_FixtureType", factory.takeObject());
    const PDFDocument document = builder.build();
    items = PDFTakeoffItems::createItemsFromMarkups(PDFMarkupsList::collect(&document), library, &estimateLibrary, "Imported");
    auto it = std::find_if(items.cbegin(), items.cend(), [](const PDFTakeoffItem& item) { return item.name == "SL1"; });
    QVERIFY(it != items.cend());
    QCOMPARE(estimateLibrary.findAssembly(it->assemblyId)->name, QString("SL1"));

    // Markups with an item already are not imported again
    PDFDocumentBuilder assignBuilder(&test.document);
    for (const PDFTakeoffItem& item : PDFTakeoffItems::createItemsFromMarkups(markups, library, nullptr, "Imported"))
    {
        PDFTakeoffItems::assignItem(&assignBuilder, &test.document, PDFTakeoffItems::findMarkupsOfLabel(markups, item), item, false);
    }
    const PDFDocument assignedDocument = assignBuilder.build();
    QVERIFY(PDFTakeoffItems::createItemsFromMarkups(PDFMarkupsList::collect(&assignedDocument), library, nullptr, "Imported").empty());
    QCOMPARE(getColor(assignedDocument, test.length), QColor(Qt::blue));
}

void TakeoffItemsTest::documentItems()
{
    TestDocument test = createTestDocument();
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length, "Site Work");
    trench.color = QColor(255, 0, 0);
    trench.assemblyId = "assembly";
    PDFTakeoffItem pole = createItem("SL1", PDFTakeoffItemKind::Count);
    pole.shape = PDFTakeoffMarkerShape::Diamond;
    pole.markerSize = 16.0;

    PDFDocumentBuilder builder(&test.document);
    PDFTakeoffItems::assignItem(&builder, &test.document, { test.length }, trench);
    PDFTakeoffItems::createCountMarker(&builder, test.page, QPointF(50, 50), pole, 0, "Alice");
    PDFTakeoffItems::createCountMarker(&builder, test.page, QPointF(80, 50), pole, 0, "Alice");
    const PDFDocument document = writeAndRead(builder.build());

    // Each item once, as the markups store it (another computer has no library of the user)
    const PDFTakeoffItemList items = PDFTakeoffItems::getDocumentItems(&document);
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(items[0].id, trench.id);
    QCOMPARE(items[0].name, QString("Trench"));
    QCOMPARE(items[0].folder, QString("Site Work"));
    QCOMPARE(items[0].kind, PDFTakeoffItemKind::Length);
    QCOMPARE(items[0].assemblyId, QString("assembly"));
    QCOMPARE(items[0].color, QColor(255, 0, 0));
    QCOMPARE(items[1].id, pole.id);
    QCOMPARE(items[1].shape, PDFTakeoffMarkerShape::Diamond);
    QCOMPARE(items[1].markerSize, 16.0);
    QVERIFY(PDFTakeoffItems::getDocumentItems(nullptr).empty());
}

void TakeoffItemsTest::libraryDescription()
{
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::createExample(&estimateLibrary);
    library.items.push_back(createItem("Root Item", PDFTakeoffItemKind::Area));

    const QJsonObject description = PDFTakeoffItems::createLibraryDescription(library, &estimateLibrary);
    const QJsonArray items = description["items"].toArray();
    QCOMPARE(items.size(), qsizetype(library.items.size()));
    QCOMPARE(items.first().toObject()["name"].toString(), QString("Root Item"));

    bool hasPole = false;
    for (const QJsonValue& value : items)
    {
        const QJsonObject object = value.toObject();
        QVERIFY(!object["id"].toString().isEmpty());
        QVERIFY(!object["kind"].toString().isEmpty());
        if (object["name"].toString() == "SL1")
        {
            hasPole = true;
            QCOMPARE(object["path"].toString(), QString("Site Lighting/Poles/SL1"));
            QCOMPARE(object["assembly"].toString(), QString("SL1"));
            QVERIFY(object["unitPrice"].toDouble() > 0.0);
        }
    }
    QVERIFY(hasPole);
}

void TakeoffItemsTest::dialogs()
{
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    PDFTakeoffItem item = createItem("SL1", PDFTakeoffItemKind::Count, "Site Lighting");
    item.assemblyId = estimateLibrary.findAssembliesByName("SL1").front()->id;

    pdfviewer::PDFTakeoffItemDialog dialog(item, { "Site Lighting", "Site Work" }, estimateLibrary, true, nullptr);
    QCOMPARE(dialog.getItem(), item);

    dialog.findChild<QLineEdit*>("nameEdit")->setText("  SL2 ");
    dialog.findChild<QComboBox*>("folderComboBox")->setCurrentText("Site Lighting / Poles");
    QComboBox* kindComboBox = dialog.findChild<QComboBox*>("kindComboBox");
    kindComboBox->setCurrentIndex(kindComboBox->findData(int(PDFTakeoffItemKind::Length)));
    QComboBox* assemblyComboBox = dialog.findChild<QComboBox*>("assemblyComboBox");
    assemblyComboBox->setCurrentIndex(0);
    QVERIFY(!dialog.findChild<QComboBox*>("shapeComboBox")->isEnabled());

    const PDFTakeoffItem editedItem = dialog.getItem();
    QCOMPARE(editedItem.id, item.id);
    QCOMPARE(editedItem.name, QString("SL2"));
    QCOMPARE(editedItem.folder, QString("Site Lighting/Poles"));
    QCOMPARE(editedItem.kind, PDFTakeoffItemKind::Length);
    QVERIFY(editedItem.assemblyId.isEmpty());

    // Kind of an item used by the markups is fixed
    pdfviewer::PDFTakeoffItemDialog usedDialog(item, { }, estimateLibrary, false, nullptr);
    QVERIFY(!usedDialog.findChild<QComboBox*>("kindComboBox")->isEnabled());

    // Pick dialog: search, preselected item
    PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::createExample(&estimateLibrary);
    const QString trenchId = library.findItemByName("Trench")->id;
    pdfviewer::PDFTakeoffItemPickDialog pickDialog(library, trenchId, nullptr);
    QCOMPARE(pickDialog.getItemId(), trenchId);
    pickDialog.findChild<QLineEdit*>("searchEdit")->setText("WP");
    QCOMPARE(pickDialog.getItemId(), library.findItemByName("WP1")->id);
    pickDialog.setItemId(trenchId);
    QCOMPARE(pickDialog.getItemId(), trenchId);
}

void TakeoffItemsTest::propertiesJson()
{
    PDFTakeoffItem item = createItem("Trench", PDFTakeoffItemKind::Length, "Site Work");
    item.properties = { { "Depth", "24", "in" }, { "Width", "12", "in" }, { "Spoil", "= [LengthFt] * [Width] / 12 * [Depth] / 12 / 27", "CY" } };
    QCOMPARE(PDFTakeoffItem::fromJson(item.toJson()), item);
    QVERIFY(item.findProperty(" depth "));
    QVERIFY(item.findProperty("SPOIL")->isFormula());
    QCOMPARE(item.findProperty("Spoil")->getFormula(), QString("[LengthFt] * [Width] / 12 * [Depth] / 12 / 27"));
    QVERIFY(!item.findProperty("Depth")->isFormula());
    QVERIFY(!item.findProperty("Length"));

    // Numbers in the JSON are accepted, duplicate names are dropped
    QJsonObject object = item.toJson();
    QJsonArray properties = object["properties"].toArray();
    properties.append(QJsonObject{ { "name", "Conductors" }, { "value", 3 } });
    properties.append(QJsonObject{ { "name", " depth" }, { "value", "36" } });
    object["properties"] = properties;
    const PDFTakeoffItem readItem = PDFTakeoffItem::fromJson(object);
    QCOMPARE(readItem.properties.size(), size_t(4));
    QCOMPARE(readItem.findProperty("Conductors")->value, QString("3"));
    QCOMPARE(readItem.findProperty("Depth")->value, QString("24"));

    // Library round trip keeps the properties
    PDFTakeoffItemLibrary library;
    library.items.push_back(item);
    bool ok = false;
    QCOMPARE(PDFTakeoffItemLibrary::fromJson(library.toJson(), &ok), library);
    QVERIFY(ok);

    // Validation
    QVERIFY(PDFTakeoffItems::validateProperties(item.properties).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "", "1", "" } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Depth", "1", "" }, { "DEPTH ", "2", "" } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Spoil", "= [Length] *", "" } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Spoil", "=", "" } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Count", "3", "" } }).isEmpty()); // built-in name

    // The example library has formulas for the concrete, the spoil and the asphalt
    const PDFTakeoffItemLibrary example = PDFTakeoffItemLibrary::createExample(nullptr);
    QVERIFY(example.findItemByName("SL1")->findProperty("Concrete")->isFormula());
    QVERIFY(example.findItemByName("Trench")->findProperty("Spoil")->isFormula());
    QVERIFY(example.findItemByName("Asphalt Restoration")->findProperty("Asphalt")->isFormula());
    for (const PDFTakeoffItem& exampleItem : example.items)
    {
        QVERIFY2(PDFTakeoffItems::validateProperties(exampleItem.properties).isEmpty(), qPrintable(exampleItem.name));
    }

    // Library description for the assistants lists the properties
    const QJsonObject description = PDFTakeoffItems::createLibraryDescription(library, nullptr);
    QCOMPARE(description["items"].toArray().first().toObject()["properties"].toArray().size(), 3);

    // Assembly components with a formula and a waste
    PDFAssembly assembly;
    assembly.id = "a";
    assembly.name = "Trench";
    assembly.basis = PDFAssemblyBasis::Length;
    assembly.unit = "ft";
    PDFAssemblyComponent component{ "coupling", 1.0 };
    component.formula = "Ceil([LengthFt] / 10)";
    component.wastePercent = 5.0;
    assembly.components = { component, { "wire", 3.0 } };
    QCOMPARE(PDFAssembly::fromJson(assembly.toJson()), assembly);
    QVERIFY(!assembly.toJson()["components"].toArray().at(1).toObject().contains("formula"));
    QVERIFY(!assembly.toJson()["components"].toArray().at(1).toObject().contains("waste"));
}

void TakeoffItemsTest::propertiesInMarkups()
{
    TestDocument test = createTestDocument();
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);
    trench.properties = { { "Depth", "24", "in" }, { "Width", "12", "in" }, { "Spoil", "= [LengthFt] * [Width] / 12 * [Depth] / 12 / 27", "CY" } };

    // Second trench of 4 ft
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference length2 = addLength(builder, test.page, QPointF(100, 400), 288.0, "Conduit");
    PDFDocument document = builder.build();
    {
        PDFDocumentBuilder assignBuilder(&document);
        QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { test.length, length2 }, trench).size(), size_t(2));
        document = assignBuilder.build();
    }

    PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(&document, test.length);
    QCOMPARE(assignment.properties, trench.properties);
    QVERIFY(assignment.inputs.empty());

    // Own depth of the second trench
    {
        PDFDocumentBuilder inputBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputBuilder, &document, { length2, test.cloud }, { { "depth", "36", QString() } }), 1);
        document = inputBuilder.build();
    }
    QCOMPARE(PDFTakeoffItems::getAssignment(&document, length2).inputs.size(), size_t(1));
    QCOMPARE(PDFTakeoffItems::getAssignment(&document, length2).inputs.front().value, QString("36"));
    QVERIFY(PDFTakeoffItems::getAssignment(&document, test.length).inputs.empty());

    // The same value again changes nothing
    {
        PDFDocumentBuilder inputBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputBuilder, &document, { length2 }, { { "Depth", "36", QString() } }), 0);
    }

    // Saved and read back, markups list and summary with the totals of the properties
    document = writeAndRead(document);
    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* first = findItem(items, test.length);
    const PDFMarkupsListItem* second = findItem(items, length2);
    QVERIFY(first && second);
    QCOMPARE(first->takeoffProperties, trench.properties);
    QCOMPARE(second->takeoffInputs.size(), size_t(1));

    PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    auto row = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.label == "Trench"; });
    QVERIFY(row != summary.cend());
    QCOMPARE(row->markupIndices.size(), size_t(2));
    QCOMPARE(row->takeoffProperties, trench.properties);

    // 2 ft x 1 ft x 2 ft + 4 ft x 1 ft x 3 ft = 16 cu ft
    auto spoil = std::find_if(row->propertyTotals.cbegin(), row->propertyTotals.cend(), [](const auto& total) { return total.name == "Spoil"; });
    QVERIFY(spoil != row->propertyTotals.cend());
    QVERIFY(qAbs(spoil->total - 16.0 / 27.0) < 1e-3);
    QCOMPARE(spoil->unit, QString("CY"));
    QCOMPARE(spoil->errorCount, 0);
    // Plain inputs are not summed, only the quantities of the formulas
    QVERIFY(std::none_of(row->propertyTotals.cbegin(), row->propertyTotals.cend(), [](const auto& total) { return total.name == "Depth"; }));

    const std::vector<QStringList> table = PDFMarkupsList::createSummaryTable(summary);
    QCOMPARE(table.front().back(), QString("Properties"));
    const auto tableRow = std::find_if(table.cbegin(), table.cend(), [](const QStringList& tableRow) { return tableRow.contains("Trench"); });
    QVERIFY(tableRow->back().contains("Spoil: 0.59 CY"));

    // A summary without properties has no column of them
    QVERIFY(!PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(PDFMarkupsList::collect(&test.document))).front().contains("Properties"));

    // Removed own value: the value of the item is used again
    {
        PDFDocumentBuilder inputBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputBuilder, &document, { length2 }, { { "Depth", QString(), QString() } }), 1);
        document = inputBuilder.build();
    }
    QVERIFY(PDFTakeoffItems::getAssignment(&document, length2).inputs.empty());

    // A changed item writes its properties into the markups, the own values stay
    {
        PDFDocumentBuilder inputBuilder(&document);
        PDFTakeoffItems::setInputs(&inputBuilder, &document, { length2 }, { { "Width", "18", QString() } });
        document = inputBuilder.build();
    }
    trench.properties[0].value = "30";
    {
        PDFDocumentBuilder updateBuilder(&document);
        QCOMPARE(PDFTakeoffItems::updateItemMarkups(&updateBuilder, &document, trench), 2);
        document = updateBuilder.build();
    }
    assignment = PDFTakeoffItems::getAssignment(&document, length2);
    QCOMPARE(assignment.properties.front().value, QString("30"));
    QCOMPARE(assignment.inputs.size(), size_t(1));
    QCOMPARE(assignment.inputs.front().name, QString("Width"));

    // An indirect item entry (written by another tool) keeps the own values too
    {
        PDFDocumentBuilder indirectBuilder(&document);
        const PDFDictionary* annotationDictionary = document.getStorage().getDictionaryFromObject(document.getStorage().getObject(length2));
        PDFDictionaryBuilder annotationBuilder(*annotationDictionary);
        annotationBuilder.setEntry(PDFInplaceOrMemoryString(PDFTakeoffItems::TAKEOFF_ITEM_KEY), PDFObject::createReference(indirectBuilder.addObject(annotationDictionary->get(PDFTakeoffItems::TAKEOFF_ITEM_KEY))));
        indirectBuilder.setObject(length2, PDFObject::createDictionary(std::move(annotationBuilder)));
        document = indirectBuilder.build();
    }
    QVERIFY(document.getStorage().getDictionaryFromObject(document.getStorage().getObject(length2))->get(PDFTakeoffItems::TAKEOFF_ITEM_KEY).isReference());
    trench.properties[0].value = "32";
    {
        PDFDocumentBuilder updateBuilder(&document);
        QCOMPARE(PDFTakeoffItems::updateItemMarkups(&updateBuilder, &document, trench), 2);
        document = updateBuilder.build();
    }
    assignment = PDFTakeoffItems::getAssignment(&document, length2);
    QCOMPARE(assignment.properties.front().value, QString("32"));
    QCOMPARE(assignment.inputs.size(), size_t(1));
    QCOMPARE(assignment.inputs.front().value, QString("18"));

    // An item without the properties removes them from the markups
    trench.properties.clear();
    {
        PDFDocumentBuilder updateBuilder(&document);
        PDFTakeoffItems::updateItemMarkups(&updateBuilder, &document, trench);
        document = updateBuilder.build();
    }
    QVERIFY(PDFTakeoffItems::getAssignment(&document, test.length).properties.empty());
    QCOMPARE(PDFTakeoffItems::getDocumentItems(&document).front().properties.size(), size_t(0));
}

void TakeoffItemsTest::formulaContext()
{
    using Value = PDFExpression::Value;

    PDFMarkupsListItem markup;
    markup.kind = PDFMarkupKind::Length;
    markup.length = 25.0;
    markup.lengthUnit = "ft";
    markup.takeoffProperties = { { "Width", "12", "in" },
                                 { "Depth", "2", "ft" },
                                 { "Spoil", "= [LengthFt] * [Width] / 12 * [Depth] / 27", "CY" },
                                 { "Haul", "= Ceil([Spoil])", "loads" },
                                 { "Loop A", "= [Loop B] + 1", "" },
                                 { "Loop B", "= [Loop A] + 1", "" },
                                 { "Wire", "#10", "" },
                                 { "Broken", "= [Missing] * 2", "" },
                                 { "Blank", "", "" } };
    markup.takeoffInputs = { { "depth", "3", QString() }, { "Extra", "5", QString() } };

    PDFTakeoffFormulaContext context(markup);
    QCOMPARE(context.getProperties().size(), markup.takeoffProperties.size() + 1);

    bool found = false;
    Value value = context.getPropertyValue("Depth", found);
    QVERIFY(found);
    QCOMPARE(value.number, 3.0);
    value = context.getPropertyValue("Spoil", found);
    QVERIFY(value.isNumber());
    QVERIFY(qAbs(value.number - 25.0 * 3.0 / 27.0) < 1e-9);
    QCOMPARE(context.getPropertyValue("Haul", found).number, 3.0);
    QVERIFY(context.getPropertyValue("Loop A", found).isError());
    QVERIFY(context.getPropertyValue("Loop A", found).text.contains("Circular"));
    QCOMPARE(context.getPropertyValue("Wire", found).text, QString("#10"));
    QVERIFY(context.getPropertyValue("Broken", found).isError());
    QVERIFY(context.getPropertyValue("Broken", found).text.startsWith("Broken"));
    QVERIFY(context.getPropertyValue("Blank", found).isBlank());
    QCOMPARE(context.getPropertyValue("Extra", found).number, 5.0);
    context.getPropertyValue("Nothing", found);
    QVERIFY(!found);

    // Measured values, Qty, functions, unknown names
    QCOMPARE(context.evaluate("Length * 2").number, 50.0);
    QCOMPARE(context.evaluate("Count").number, 1.0);
    QVERIFY(context.evaluate("Area * 2").isBlank());
    QVERIFY(context.evaluate("Qty").isBlank());
    context.setQuantity(7.5);
    QCOMPARE(context.evaluate("Qty * 2").number, 15.0);
    QCOMPARE(context.evaluate("Quantity").number, 7.5);
    QCOMPARE(context.evaluate("If([Wire] = \"#10\", 3, 4)").number, 3.0);
    QCOMPARE(context.evaluate("Ceil([LengthFt] / 10)").number, 3.0);
    QVERIFY(context.evaluate("[Unknown Name]").isError());
    QVERIFY(context.evaluate("1 +").isError());
    QVERIFY(context.evaluate("   ").isBlank());

    // A property using Qty follows the quantity
    markup.takeoffProperties.push_back({ "Twice", "= Qty * 2", "" });
    PDFTakeoffFormulaContext quantityContext(markup);
    quantityContext.setQuantity(2.0);
    QCOMPARE(quantityContext.getPropertyValue("Twice", found).number, 4.0);
    quantityContext.setQuantity(3.0);
    QCOMPARE(quantityContext.getPropertyValue("Twice", found).number, 6.0);

    // Context of a summary row uses the totals of the row
    PDFMarkupsSummaryItem row;
    row.label = "Trench";
    row.kind = PDFMarkupKind::Length;
    row.count = 4;
    row.length = 100.0;
    row.lengthUnit = "ft";
    row.hasLength = true;
    row.takeoffProperties = markup.takeoffProperties;
    PDFTakeoffFormulaContext rowContext(row);
    QCOMPARE(rowContext.evaluate("Count").number, 4.0);
    QCOMPARE(rowContext.evaluate("Type").text, QString("Trench"));
    QVERIFY(rowContext.evaluate("Sheet").isBlank());
    QVERIFY(qAbs(rowContext.getPropertyValue("Spoil", found).number - 100.0 * 2.0 / 27.0) < 1e-9);
    QVERIFY(qAbs(rowContext.evaluate("LengthM").number - 30.48) < 1e-9);
}

void TakeoffItemsTest::estimateFormulas()
{
    PDFEstimateLibrary library;
    library.items = { { "coupling", "Coupling", PDFCostCategory::Material, "ea", 1.0 },
                      { "spoil", "Spoil haul-off", PDFCostCategory::Subcontract, "CY", 27.0 },
                      { "wire", "Wire", PDFCostCategory::Material, "ft", 1.0 },
                      { "bad", "Bad", PDFCostCategory::Other, "ea", 1.0 } };

    PDFAssembly assembly;
    assembly.id = "trench";
    assembly.name = "Trench";
    assembly.basis = PDFAssemblyBasis::Length;
    assembly.unit = "ft";
    PDFAssemblyComponent coupling{ "coupling", 1.0 };
    coupling.formula = "Ceil(Qty / 10)";
    PDFAssemblyComponent spoil{ "spoil", 1.0 };
    spoil.formula = "[Spoil]";
    PDFAssemblyComponent wire{ "wire", 3.0 };
    wire.wastePercent = 10.0;
    PDFAssemblyComponent bad{ "bad", 1.0 };
    bad.formula = "If([Depth] > 30, 1 / 0, 1)";
    assembly.components = { coupling, spoil, wire, bad };
    library.assemblies.push_back(assembly);
    QCOMPARE(library.getUnitPrice(assembly), 3.3);

    TestDocument test = createTestDocument();
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);
    trench.assemblyId = "trench";
    trench.properties = { { "Depth", "24", "in" }, { "Spoil", "= [LengthFt] * [Depth] / 12 / 27", "CY" } };

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference length2 = addLength(builder, test.page, QPointF(100, 400), 1584.0, "Conduit");     // 22 ft
    PDFDocument document = builder.build();
    {
        PDFDocumentBuilder assignBuilder(&document);
        PDFTakeoffItems::assignItem(&assignBuilder, &document, { test.length, length2 }, trench);
        document = assignBuilder.build();
    }
    {
        PDFDocumentBuilder inputBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputBuilder, &document, { length2 }, { { "Depth", "36", QString() } }), 1);
        document = inputBuilder.build();
    }

    const PDFMarkupsListItems markups = PDFMarkupsList::collect(&document);
    const PDFEstimate estimate = PDFEstimator::calculate(library, markups);
    auto findLine = [&estimate](const QString& itemId)
    {
        auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [&itemId](const PDFEstimateLine& line) { return line.itemId == itemId && line.takeoffLabel == "Trench"; });
        return it != estimate.lines.cend() ? &*it : nullptr;
    };

    // Couplings per run: Ceil(2 / 10) + Ceil(22 / 10) = 1 + 3 (not Ceil(24 / 10) = 3)
    const PDFEstimateLine* couplingLine = findLine("coupling");
    QVERIFY(couplingLine && couplingLine->priced);
    QCOMPARE(couplingLine->quantity, 4.0);
    QCOMPARE(couplingLine->formula, QString("Ceil(Qty / 10)"));

    // Spoil with the own depth of the second run: (2 x 2 + 22 x 3) / 27
    const PDFEstimateLine* spoilLine = findLine("spoil");
    QVERIFY(qAbs(spoilLine->quantity - 70.0 / 27.0) < 1e-3);
    QVERIFY(qAbs(spoilLine->total - 70.0) < 1e-2);

    // Waste: 24 ft x 3 x 1.1
    QVERIFY(qAbs(findLine("wire")->quantity - 79.2) < 1e-2);

    // Error in one of two markups: priced by the other one, the error is shown
    const PDFEstimateLine* badLine = findLine("bad");
    QVERIFY(badLine->priced);
    QCOMPARE(badLine->quantity, 1.0);
    QCOMPARE(badLine->formulaErrorCount, 1);
    QVERIFY(!badLine->note.isEmpty());
    QCOMPARE(estimate.formulaErrorCount, 1);
    const std::vector<QStringList> table = PDFEstimator::createTable(estimate);
    QVERIFY(std::any_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.size() > 3 && row[3].startsWith("Bad (") ; }));

    // Error in all markups: unpriced line with the error
    PDFEstimateLibrary allBad = library;
    allBad.assemblies.front().components = { bad };
    allBad.assemblies.front().components.front().formula = "[Nothing] + 1";
    const PDFEstimate badEstimate = PDFEstimator::calculate(allBad, markups);
    auto unpriced = std::find_if(badEstimate.lines.cbegin(), badEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
    QVERIFY(!unpriced->priced);
    QVERIFY(unpriced->note.contains("Nothing"));
    QCOMPARE(unpriced->itemId, QString("bad"));
    QCOMPARE(badEstimate.unpricedCount, estimate.unpricedCount); // the row has its assembly, the error is a formula error
    QCOMPARE(badEstimate.formulaErrorCount, 1);

    // A value, which is not filled in, is not priced as zero silently: the markup without
    // the slack is an error of the line, the markup with it is priced
    {
        PDFTakeoffItem trenchWithSlack = trench;
        trenchWithSlack.properties.push_back({ "Slack", QString(), "ft" });
        PDFDocument slackDocument = document;
        {
            PDFDocumentBuilder assignBuilder(&slackDocument);
            PDFTakeoffItems::assignItem(&assignBuilder, &slackDocument, { test.length, length2 }, trenchWithSlack);
            slackDocument = assignBuilder.build();
        }
        {
            PDFDocumentBuilder inputBuilder(&slackDocument);
            PDFTakeoffItems::setInputs(&inputBuilder, &slackDocument, { length2 }, { { "Slack", "10", QString() } });
            slackDocument = inputBuilder.build();
        }
        const PDFMarkupsListItems slackMarkups = PDFMarkupsList::collect(&slackDocument);

        PDFEstimateLibrary slackLibrary = library;
        PDFAssemblyComponent slackWire{ "wire", 1.0 };
        slackWire.formula = "([LengthFt] + [Slack]) * 3";
        slackLibrary.assemblies.front().components = { slackWire };
        PDFEstimate slackEstimate = PDFEstimator::calculate(slackLibrary, slackMarkups);
        auto slackLine = std::find_if(slackEstimate.lines.cbegin(), slackEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
        QVERIFY(slackLine != slackEstimate.lines.cend() && slackLine->priced);
        QVERIFY(qAbs(slackLine->quantity - 96.0) < 1e-6);
        QCOMPARE(slackLine->formulaErrorCount, 1);
        QVERIFY2(slackLine->note.contains("Slack"), qPrintable(slackLine->note));
        QCOMPARE(slackEstimate.formulaErrorCount, 1);

        // IfBlank says, that zero is meant
        slackLibrary.assemblies.front().components.front().formula = "([LengthFt] + IfBlank([Slack], 0)) * 3";
        slackEstimate = PDFEstimator::calculate(slackLibrary, slackMarkups);
        slackLine = std::find_if(slackEstimate.lines.cbegin(), slackEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
        QVERIFY(qAbs(slackLine->quantity - 102.0) < 1e-6);
        QCOMPARE(slackLine->formulaErrorCount, 0);
        QCOMPARE(slackEstimate.formulaErrorCount, 0);

        // The slack of no markup: an unpriced line naming the value
        slackLibrary.assemblies.front().components.front().formula = "[Slack] * 3";
        {
            PDFDocumentBuilder inputBuilder(&slackDocument);
            PDFTakeoffItems::setInputs(&inputBuilder, &slackDocument, { length2 }, { { "Slack", QString(), QString() } });
            slackDocument = inputBuilder.build();
        }
        slackEstimate = PDFEstimator::calculate(slackLibrary, PDFMarkupsList::collect(&slackDocument));
        slackLine = std::find_if(slackEstimate.lines.cbegin(), slackEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
        QVERIFY(!slackLine->priced);
        QVERIFY2(slackLine->note.contains("Slack"), qPrintable(slackLine->note));
        QCOMPARE(slackEstimate.formulaErrorCount, 1);

        // A percentage in a formula: 10 % of the length and 5 ft for each run
        slackLibrary.assemblies.front().components.front().formula = "[LengthFt] * 10% + 5";
        slackEstimate = PDFEstimator::calculate(slackLibrary, slackMarkups);
        slackLine = std::find_if(slackEstimate.lines.cbegin(), slackEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "Trench"; });
        QVERIFY(qAbs(slackLine->quantity - 12.4) < 1e-6);
    }

    // Without the markups the formula uses the totals of the row: Ceil(24 / 10)
    const PDFEstimate rowEstimate = PDFEstimator::calculate(library, PDFMarkupsList::summarize(markups));
    auto rowCoupling = std::find_if(rowEstimate.lines.cbegin(), rowEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.itemId == "coupling"; });
    QCOMPARE(rowCoupling->quantity, 3.0);

    // A count assembly gives Qty 1 to each marker, a formula over Length gives nothing for them
    PDFEstimateLibrary countLibrary;
    countLibrary.items = { { "base", "Concrete", PDFCostCategory::Material, "CY", 150.0 } };
    PDFAssembly countAssembly;
    countAssembly.id = "a1";
    countAssembly.name = "A1";
    PDFAssemblyComponent concrete{ "base", 1.0 };
    concrete.formula = "Qty * 0.5 + IfBlank([Length], 0)";
    countAssembly.components = { concrete };
    countLibrary.assemblies.push_back(countAssembly);
    const PDFEstimate countEstimate = PDFEstimator::calculate(countLibrary, markups);
    auto countLine = std::find_if(countEstimate.lines.cbegin(), countEstimate.lines.cend(), [](const PDFEstimateLine& line) { return line.takeoffLabel == "A1"; });
    QVERIFY(countLine->priced);
    QCOMPARE(countLine->quantity, 1.0);
    QCOMPARE(countLine->total, 150.0);

    // The example price library prices the couplings of the trench by a formula
    const PDFEstimateLibrary example = PDFEstimateLibrary::createExample();
    const PDFAssembly* exampleTrench = example.findAssembliesByName("Trench").front();
    QVERIFY(std::any_of(exampleTrench->components.cbegin(), exampleTrench->components.cend(), [](const PDFAssemblyComponent& component) { return component.hasFormula(); }));
}

void TakeoffItemsTest::slopeParsing()
{
    auto grade = [](const QString& text, bool expectedOk = true)
    {
        PDFReal value = -1.0;
        const bool ok = PDFTakeoffSlope::parseSlope(text, value);
        if (ok != expectedOk)
        {
            qWarning() << "Slope" << text << "parsed" << ok;
            return qQNaN();
        }
        return value;
    };

    QCOMPARE(grade(""), 0.0);
    QCOMPARE(grade("  "), 0.0);
    QVERIFY(qAbs(grade("8%") - 0.08) < 1e-12);
    QVERIFY(qAbs(grade("8 %") - 0.08) < 1e-12);
    QVERIFY(qAbs(grade("8") - 0.08) < 1e-12);
    QVERIFY(qAbs(grade("8,5%") - 0.085) < 1e-12);
    QVERIFY(qAbs(grade("15°") - std::tan(qDegreesToRadians(15.0))) < 1e-12);
    QVERIFY(qAbs(grade("15 deg") - std::tan(qDegreesToRadians(15.0))) < 1e-12);
    QVERIFY(qAbs(grade("45 Degrees") - 1.0) < 1e-12);
    QVERIFY(qAbs(grade("6/12") - 0.5) < 1e-12);
    QVERIFY(qAbs(grade("6 / 12") - 0.5) < 1e-12);
    QVERIFY(qAbs(grade("3:1") - 1.0 / 3.0) < 1e-12);    // 3 horizontal to 1 vertical
    QVERIFY(qAbs(grade("2:1") - 0.5) < 1e-12);
    QVERIFY(qAbs(grade("1.5:1") - 1.0 / 1.5) < 1e-12);

    // The larger number of a ratio is the run: ramps and walks are written 1:12, pitches 4:12
    QVERIFY(qAbs(grade("1:12") - 1.0 / 12.0) < 1e-12);
    QVERIFY(qAbs(grade("12:1") - 1.0 / 12.0) < 1e-12);
    QVERIFY(qAbs(grade("4:12") - 4.0 / 12.0) < 1e-12);
    QVERIFY(qAbs(grade("1:20") - 0.05) < 1e-12);
    QVERIFY(qAbs(grade("1 : 48") - 1.0 / 48.0) < 1e-12);
    QVERIFY(qAbs(grade("1:1") - 1.0) < 1e-12);
    QCOMPARE(grade("0"), 0.0);

    for (const char* invalid : { "abc", "6/0", "0:1", "90°", "-5%", "1/2/3", "6/x", "x°" })
    {
        QVERIFY2(PDFTakeoffSlope::parseSlope(invalid, *std::make_unique<PDFReal>()) == false, invalid);
    }

    QVERIFY(qAbs(PDFTakeoffSlope::getSlopeFactor(0.75) - 1.25) < 1e-12);
    QCOMPARE(PDFTakeoffSlope::getGradeText(0.5), QString("50 % (26.6°)"));

    QVERIFY(PDFTakeoffSlope::isVolumeUnit("CY"));
    QVERIFY(PDFTakeoffSlope::isVolumeUnit("cu. yd"));
    QVERIFY(PDFTakeoffSlope::isVolumeUnit("m³"));
    QVERIFY(!PDFTakeoffSlope::isVolumeUnit("ft"));
    QVERIFY(PDFTakeoffSlope::isMetricUnit("sq m"));
    QVERIFY(PDFTakeoffSlope::isMetricUnit("sq. m"));
    QVERIFY(PDFTakeoffSlope::isMetricUnit("m"));
    QVERIFY(!PDFTakeoffSlope::isMetricUnit("sq ft"));
    QVERIFY(!PDFTakeoffSlope::isMetricUnit("ft"));
}

void TakeoffItemsTest::slopeAndVolume()
{
    TestDocument test = createTestDocument();

    // Ramp along a slope of 6/12 (2 ft on the plan), footing of 4 ft (2 ft wide, 1 ft deep),
    // pitched roof of 45 degrees (1 sq ft on the plan) with a thickness of 6 in
    PDFTakeoffItem ramp = createItem("Ramp", PDFTakeoffItemKind::Length);
    ramp.properties = { { "Slope", "6/12", QString() } };
    PDFTakeoffItem footing = createItem("Footing", PDFTakeoffItemKind::Length);
    footing.properties = { { "Width", "24", "in" }, { "Depth", "1", "ft" } };
    PDFTakeoffItem roof = createItem("Roof", PDFTakeoffItemKind::Area);
    roof.properties = { { "Slope", "45°", QString() }, { "Depth", "6", "in" } };

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference footingLength = addLength(builder, test.page, QPointF(100, 400), 288.0, "Footing");
    PDFDocument document = builder.build();
    {
        PDFDocumentBuilder assignBuilder(&document);
        QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { test.length }, ramp).size(), size_t(1));
        QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { footingLength }, footing).size(), size_t(1));
        QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { test.area }, roof).size(), size_t(1));
        document = assignBuilder.build();
    }
    document = writeAndRead(document);

    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* rampItem = findItem(items, test.length);
    const PDFMarkupsListItem* footingItem = findItem(items, footingLength);
    const PDFMarkupsListItem* roofItem = findItem(items, test.area);
    QVERIFY(rampItem && footingItem && roofItem);

    // Length along the slope, the plan length is kept
    QVERIFY(qAbs(rampItem->planLength - 2.0) < 2e-3);
    QVERIFY(qAbs(rampItem->length - 2.0 * std::sqrt(1.25)) < 2e-3);
    QCOMPARE(rampItem->slopeGrade, 0.5);
    QVERIFY(PDFMarkupsList::getMeasurementText(*rampItem).contains("slope 50 %"));
    QVERIFY(PDFMarkupsList::getMeasurementText(*rampItem).contains("plan 2 ft"));

    // Footing without a slope is not changed
    QVERIFY(qAbs(footingItem->length - 4.0) < 2e-3);
    QCOMPARE(footingItem->slopeGrade, 0.0);
    QVERIFY(!PDFMarkupsList::getMeasurementText(*footingItem).contains("slope"));

    // Pitched area, the perimeter stays as drawn
    QVERIFY(qAbs(roofItem->planArea - 1.0) < 2e-3);
    QVERIFY(qAbs(roofItem->area - std::sqrt(2.0)) < 2e-3);
    QVERIFY(qAbs(roofItem->length - 4.0) < 2e-3);

    // Variables of the formulas
    PDFTakeoffFormulaContext rampContext(*rampItem);
    QVERIFY(qAbs(rampContext.getVariable("PlanLengthFt").number - 2.0) < 2e-3);
    QVERIFY(qAbs(rampContext.getVariable("LengthFt").number - 2.0 * std::sqrt(1.25)) < 2e-3);
    QVERIFY(qAbs(rampContext.getVariable("SlopePercent").number - 50.0) < 2e-3);
    QVERIFY(qAbs(PDFTakeoffFormulaContext(*roofItem).getVariable("PlanAreaSqFt").number - 1.0) < 2e-3);

    // Summary: sloped quantities and the derived volumes
    PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    auto findRow = [&summary](const QString& label) { return std::find_if(summary.cbegin(), summary.cend(), [&label](const PDFMarkupsSummaryItem& item) { return item.label == label; }); };
    auto findTotal = [](const PDFMarkupsSummaryItem& row, const QString& name) { return std::find_if(row.propertyTotals.cbegin(), row.propertyTotals.cend(), [&name](const auto& total) { return total.name == name; }); };

    auto rampRow = findRow("Ramp");
    QVERIFY(rampRow != summary.cend());
    QVERIFY(qAbs(rampRow->length - 2.0 * std::sqrt(1.25)) < 2e-3);
    QVERIFY(rampRow->propertyTotals.empty());

    auto footingRow = findRow("Footing");
    QVERIFY(footingRow != summary.cend());
    auto footingVolume = findTotal(*footingRow, "Volume");
    QVERIFY(footingVolume != footingRow->propertyTotals.cend());
    QCOMPARE(footingVolume->unit, QString("CY"));
    QCOMPARE(footingVolume->errorCount, 0);
    QVERIFY(qAbs(footingVolume->total - 8.0 / 27.0) < 2e-3);      // 4 ft x 2 ft x 1 ft

    auto roofRow = findRow("Roof");
    QVERIFY(roofRow != summary.cend());
    QVERIFY(qAbs(roofRow->area - std::sqrt(2.0)) < 2e-3);
    auto roofVolume = findTotal(*roofRow, "Volume");
    QVERIFY(roofVolume != roofRow->propertyTotals.cend());
    QVERIFY(qAbs(roofVolume->total - std::sqrt(2.0) * 0.5 / 27.0) < 2e-3);

    // Volume of the summary row (assembly formulas of the estimate use [Volume])
    PDFTakeoffFormulaContext rowContext(*footingRow);
    bool found = false;
    QVERIFY(qAbs(rowContext.getPropertyValue("Volume", found).number - 8.0 / 27.0) < 2e-3);
    QVERIFY(found);

    // Own slope of a markup wins (a steeper part of the ramp); applied again from the plan values
    {
        PDFDocumentBuilder inputBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputBuilder, &document, { test.length }, { { "Slope", "3:1", QString() } }), 1);
        document = inputBuilder.build();
    }
    items = PDFMarkupsList::collect(&document);
    rampItem = findItem(items, test.length);
    QVERIFY(qAbs(rampItem->slopeGrade - 1.0 / 3.0) < 1e-9);
    QVERIFY(qAbs(rampItem->length - 2.0 * std::sqrt(1.0 + 1.0 / 9.0)) < 2e-3);
    PDFTakeoffSlope::applySlopes(items);
    QVERIFY(qAbs(findItem(items, test.length)->length - 2.0 * std::sqrt(1.0 + 1.0 / 9.0)) < 2e-3);

    // A number is in the unit of the property, a downhill slope is as long as the uphill one
    items = PDFMarkupsList::collect(&document);
    for (PDFMarkupsListItem& item : items)
    {
        if (item.annotation == test.length)
        {
            item.takeoffInputs.clear();
            item.takeoffProperties = { { "Slope", "45", "deg" } };
        }
    }
    PDFTakeoffSlope::applySlopes(items);
    QVERIFY(qAbs(findItem(items, test.length)->length - 2.0 * std::sqrt(2.0)) < 2e-3);
    for (PDFMarkupsListItem& item : items)
    {
        if (item.annotation == test.length)
        {
            item.takeoffProperties = { { "Slope", "-100", "%" } };
        }
    }
    PDFTakeoffSlope::applySlopes(items);
    QVERIFY(qAbs(findItem(items, test.length)->length - 2.0 * std::sqrt(2.0)) < 2e-3);

    // Invalid slope is ignored (flat)
    {
        PDFDocumentBuilder inputBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputBuilder, &document, { test.length }, { { "Slope", "steep", QString() } }), 1);
        document = inputBuilder.build();
    }
    items = PDFMarkupsList::collect(&document);
    QVERIFY(qAbs(findItem(items, test.length)->length - 2.0) < 2e-3);

    // An own volume formula of the item wins over the derived volume
    PDFTakeoffPropertyList properties = { { "Width", "24", "in" }, { "Depth", "1", "ft" }, { "Spoil", "= 1", "CY" } };
    QVERIFY(PDFTakeoffSlope::getVolumeProperty(properties, true, false, false).name.isEmpty());
    properties.pop_back();
    QCOMPARE(PDFTakeoffSlope::getVolumeProperty(properties, true, false, false).value, QString("= [LengthFt] * [Width] * 0.083333333333333329 * [Depth] / 27"));
    QVERIFY(PDFTakeoffSlope::getVolumeProperty(properties, false, false, false).name.isEmpty());

    // Metric depth: cubic meters
    const PDFTakeoffProperty metricVolume = PDFTakeoffSlope::getVolumeProperty({ { "Depth", "20", "cm" } }, false, true, true);
    QCOMPARE(metricVolume.unit, QString("m³"));
    QCOMPARE(metricVolume.value, QString("= [AreaSqM] * [Depth] * 0.01"));

    // A length without a width has no volume, a depth in an unknown unit neither
    QVERIFY(PDFTakeoffSlope::getVolumeProperty({ { "Depth", "1", "ft" } }, true, false, false).name.isEmpty());
    QVERIFY(PDFTakeoffSlope::getVolumeProperty({ { "Depth", "1", "furlong" } }, false, true, false).name.isEmpty());

    // A dimension in a unit of the other system than the sheet is converted
    auto evaluateVolume = [](const PDFTakeoffPropertyList& volumeProperties, bool hasArea, bool metric)
    {
        const PDFTakeoffProperty volume = PDFTakeoffSlope::getVolumeProperty(volumeProperties, !hasArea, hasArea, metric);
        if (volume.name.isEmpty())
        {
            return qQNaN();
        }

        // Area of 100 sq ft / sq m or length of 100 ft / m, every dimension has the value 10
        QString formula = volume.getFormula();
        for (const char* name : { "[AreaSqFt]", "[AreaSqM]", "[LengthFt]", "[LengthM]" })
        {
            formula.replace(QLatin1String(name), QLatin1String("100"));
        }
        formula.replace(QLatin1String("[Depth]"), QLatin1String("10"));
        formula.replace(QLatin1String("[Width]"), QLatin1String("10"));
        const PDFExpression::Value value = PDFExpression::parse(formula).evaluate(nullptr);
        return value.isNumber() ? value.number : qQNaN();
    };
    QCOMPARE(PDFTakeoffSlope::getVolumeProperty({ { "Depth", "10", "cm" } }, false, true, false).unit, QString("CY"));
    QVERIFY(qAbs(evaluateVolume({ { "Depth", "10", "cm" } }, true, false) - 100.0 * (0.1 / 0.3048) / 27.0) < 1e-9);
    QVERIFY(qAbs(evaluateVolume({ { "Depth", "10", "mm" } }, true, false) - 100.0 * (0.01 / 0.3048) / 27.0) < 1e-9);
    QCOMPARE(PDFTakeoffSlope::getVolumeProperty({ { "Depth", "10", "in" } }, false, true, true).unit, QString("m³"));
    QVERIFY(qAbs(evaluateVolume({ { "Depth", "10", "in" } }, true, true) - 100.0 * 0.254) < 1e-9);
    QVERIFY(qAbs(evaluateVolume({ { "Depth", "10", "ft" }, { "Width", "10", "m" } }, false, true) - 100.0 * 10.0 * 3.048) < 1e-9);
    QVERIFY(qAbs(evaluateVolume({ { "Depth", "10", "cm" }, { "Width", "10", "in" } }, false, false) - 100.0 * (10.0 / 12.0) * (0.1 / 0.3048) / 27.0) < 1e-9);
}

void TakeoffItemsTest::slopeAndVolumeDialog()
{
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    PDFTakeoffItem item = createItem("Paving", PDFTakeoffItemKind::Area);
    item.properties = { { "Depth", "4", "in" } };

    pdfviewer::PDFTakeoffItemDialog dialog(item, { }, estimateLibrary, true, nullptr);
    QTableWidget* table = dialog.getPropertiesTable();
    QCOMPARE(dialog.getDepthEdit()->text(), QString("4"));
    QCOMPARE(dialog.getDepthUnitComboBox()->currentText(), QString("in"));
    QVERIFY(dialog.getSlopeEdit()->text().isEmpty());
    QVERIFY(dialog.getSlopeEdit()->isEnabled());
    QVERIFY(!dialog.getWidthEdit()->isEnabled());
    QCOMPARE(dialog.getItem(), item);
    QLabel* label = dialog.findChild<QLabel*>("slopeVolumeLabel");
    QVERIFY(label->text().contains("CY"));

    // Typing a slope adds the property, clearing it removes it
    QTest::keyClicks(dialog.getSlopeEdit(), "6/12");
    QCOMPARE(table->rowCount(), 2);
    QCOMPARE(table->item(1, 0)->text(), QString("Slope"));
    QCOMPARE(table->item(1, 1)->text(), QString("6/12"));
    QVERIFY(label->text().contains("1.118"));
    QCOMPARE(dialog.getItem().findProperty("Slope")->value, QString("6/12"));
    dialog.getSlopeEdit()->selectAll();
    QTest::keyClick(dialog.getSlopeEdit(), Qt::Key_Backspace);
    QCOMPARE(table->rowCount(), 1);
    QVERIFY(!dialog.getItem().findProperty("Slope"));

    // Unit of the depth goes to the table, a value of the table goes to the field
    dialog.getDepthUnitComboBox()->setCurrentText("ft");
    QCOMPARE(table->item(0, 2)->text(), QString("ft"));
    table->item(0, 1)->setText("0.5");
    QCOMPARE(dialog.getDepthEdit()->text(), QString("0.5"));

    // A length item gets the width
    dialog.findChild<QComboBox*>("kindComboBox")->setCurrentIndex(dialog.findChild<QComboBox*>("kindComboBox")->findData(int(PDFTakeoffItemKind::Length)));
    QVERIFY(dialog.getWidthEdit()->isEnabled());
    QVERIFY(label->text().contains("width"));
    QTest::keyClicks(dialog.getWidthEdit(), "18");
    QCOMPARE(dialog.getItem().findProperty("Width")->value, QString("18"));
    QCOMPARE(dialog.getItem().findProperty("Width")->unit, QString("in"));
    QVERIFY(label->text().contains("[LengthFt]"));

    // Count items have no slope and no depth
    dialog.findChild<QComboBox*>("kindComboBox")->setCurrentIndex(dialog.findChild<QComboBox*>("kindComboBox")->findData(int(PDFTakeoffItemKind::Count)));
    QVERIFY(!dialog.getSlopeEdit()->isEnabled());
    QVERIFY(!dialog.getDepthEdit()->isEnabled());

    // Invalid slope keeps the dialog open
    dialog.findChild<QComboBox*>("kindComboBox")->setCurrentIndex(dialog.findChild<QComboBox*>("kindComboBox")->findData(int(PDFTakeoffItemKind::Area)));
    QTest::keyClicks(dialog.getSlopeEdit(), "steep");
    QVERIFY(label->text().contains("not valid"));
    QTimer::singleShot(0, []() { if (QWidget* box = QApplication::activeModalWidget()) { box->close(); } });
    dialog.accept();
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
}

void TakeoffItemsTest::propertiesDialogs()
{
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    PDFTakeoffItem item = createItem("Trench", PDFTakeoffItemKind::Length);
    item.properties = { { "Depth", "24", "in" } };

    pdfviewer::PDFTakeoffItemDialog dialog(item, { }, estimateLibrary, true, nullptr);
    QTableWidget* table = dialog.getPropertiesTable();
    QCOMPARE(table->rowCount(), 1);
    QCOMPARE(dialog.getItem(), item);

    dialog.findChild<QPushButton*>("addPropertyButton")->click();
    QCOMPARE(table->rowCount(), 2);
    table->item(1, 0)->setText("Spoil");
    table->item(1, 1)->setText("= [LengthFt] * [Depth] / 12 / 27");
    table->item(1, 2)->setText("CY");
    dialog.addProperty({ QString(), QString(), QString() });
    PDFTakeoffItem editedItem = dialog.getItem();
    QCOMPARE(editedItem.properties.size(), size_t(2));
    QCOMPARE(editedItem.properties[1].name, QString("Spoil"));
    QCOMPARE(editedItem.properties[1].unit, QString("CY"));

    // Invalid formula keeps the dialog open
    table->item(1, 1)->setText("= [Length] *");
    QTimer::singleShot(0, []() { if (QWidget* box = QApplication::activeModalWidget()) { box->close(); } });
    dialog.accept();
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
    QVERIFY(!dialog.isVisible() || dialog.result() != QDialog::Accepted);

    table->setCurrentCell(1, 0);
    dialog.findChild<QPushButton*>("removePropertyButton")->click();
    QCOMPARE(dialog.getItem().properties.size(), size_t(1));

    // Inputs dialog: own value, different values, removed own value
    const PDFTakeoffPropertyList properties = { { "Depth", "24", "in" }, { "Width", "12", "in" }, { "Conductors", "3", "" } };
    pdfviewer::PDFTakeoffInputsDialog inputsDialog("Trench", properties, { { "Depth", "36", QString() } }, { "Width" }, 2, nullptr);
    QTableWidget* inputsTable = inputsDialog.getTable();
    QCOMPARE(inputsTable->rowCount(), 3);
    QCOMPARE(inputsTable->item(0, 2)->text(), QString("36"));
    QCOMPARE(inputsTable->item(0, 1)->text(), QString("24"));
    QVERIFY(inputsDialog.getChangedInputs().empty());

    inputsTable->item(0, 2)->setText("");
    inputsTable->item(2, 2)->setText("4");
    const PDFTakeoffPropertyList changed = inputsDialog.getChangedInputs();
    QCOMPARE(changed.size(), size_t(2));
    QCOMPARE(changed[0].name, QString("Depth"));
    QVERIFY(changed[0].value.isEmpty());
    QCOMPARE(changed[1].name, QString("Conductors"));
    QCOMPARE(changed[1].value, QString("4"));

    // Formula and waste columns of the price library dialog
    pdfviewer::PDFEstimateLibraryDialog libraryDialog(PDFEstimateLibrary::createExample(), nullptr);
    libraryDialog.selectAssembly(libraryDialog.getLibrary().findAssembliesByName("Trench").front()->id);
    QTableWidget* components = libraryDialog.getComponentsTable();
    QCOMPARE(components->columnCount(), 8);
    int formulaRow = -1;
    for (int row = 0; row < components->rowCount(); ++row)
    {
        if (!qobject_cast<QLineEdit*>(components->cellWidget(row, 6))->text().isEmpty())
        {
            formulaRow = row;
        }
    }
    QVERIFY(formulaRow >= 0);
    QCOMPARE(components->item(formulaRow, 4)->text(), QString("by formula"));
    QVERIFY(!components->cellWidget(formulaRow, 1)->isEnabled());

    QLineEdit* formulaEdit = qobject_cast<QLineEdit*>(components->cellWidget(0, 6));
    formulaEdit->setText("Ceil(Qty)");
    Q_EMIT formulaEdit->textEdited(formulaEdit->text());
    QCOMPARE(libraryDialog.getLibrary().findAssembliesByName("Trench").front()->components.front().formula, QString("Ceil(Qty)"));
    qobject_cast<QDoubleSpinBox*>(components->cellWidget(1, 5))->setValue(15.0);
    QCOMPARE(libraryDialog.getLibrary().findAssembliesByName("Trench").front()->components[1].wastePercent, 15.0);
}

void TakeoffItemsTest::pickLists()
{
    // Parsing: semicolons and new lines, empty and repeated values removed
    QCOMPARE(PDFTakeoffProperty::parseChoices(" Asphalt; Concrete ;;\nGrass\r\nasphalt; "), QStringList({ "Asphalt", "Concrete", "Grass" }));
    QVERIFY(PDFTakeoffProperty::parseChoices(" ; ").isEmpty());

    PDFTakeoffProperty surface{ "Surface", "Asphalt", QString(), { "Asphalt", "Concrete", "Grass" } };
    QVERIFY(surface.hasChoices());
    QVERIFY(surface.isAllowedValue("concrete"));
    QVERIFY(surface.isAllowedValue(""));
    QVERIFY(!surface.isAllowedValue("Gravel"));
    QCOMPARE(surface.getChoice(" grass "), QString("Grass"));
    QCOMPARE(surface.getChoicesText(), QString("Asphalt; Concrete; Grass"));
    const PDFTakeoffProperty anyValue{ "Depth", "anything", QString(), { } };
    QVERIFY(anyValue.isAllowedValue("x"));

    // JSON round trip, a property without a pick list writes no choices
    QCOMPARE(PDFTakeoffProperty::fromJson(surface.toJson()), surface);
    const PDFTakeoffProperty depth{ "Depth", "24", "in", { } };
    QVERIFY(!depth.toJson().contains("choices"));
    QJsonObject object = surface.toJson();
    object["choices"] = QJsonArray({ "A", 2, "a", " " });
    QCOMPARE(PDFTakeoffProperty::fromJson(object).choices, QStringList({ "A", "2" }));

    // Validation: the value of the item must be in the list, no formulas
    QVERIFY(PDFTakeoffItems::validateProperties({ surface }).isEmpty());
    QVERIFY(PDFTakeoffItems::validateProperties({ { "Surface", "", QString(), { "Asphalt" } } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Surface", "Gravel", QString(), { "Asphalt", "Concrete" } } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Surface", "= 1 + 2", QString(), { "Asphalt" } } }).isEmpty());
    QVERIFY(!PDFTakeoffItems::validateProperties({ { "Surface", "", QString(), { "Asphalt", "= [Length]" } } }).isEmpty());

    // The pick list is written into the markups and read back
    TestDocument test = createTestDocument();
    PDFTakeoffItem restoration = createItem("Restoration", PDFTakeoffItemKind::Length);
    restoration.properties = { surface, { "Depth", "4", "in", { } } };
    PDFDocument document = test.document;
    {
        PDFDocumentBuilder builder(&document);
        QCOMPARE(PDFTakeoffItems::assignItem(&builder, &document, { test.length }, restoration).size(), size_t(1));
        document = builder.build();
    }
    {
        PDFDocumentBuilder builder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&builder, &document, { test.length }, { { "Surface", "Grass", QString(), { } } }), 1);
        document = builder.build();
    }
    document = writeAndRead(document);
    const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(&document, test.length);
    QCOMPARE(assignment.properties, restoration.properties);
    QCOMPARE(assignment.inputs.size(), size_t(1));
    QVERIFY(assignment.inputs.front().choices.isEmpty());
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* markup = findItem(items, test.length);
    QVERIFY(markup);
    QCOMPARE(markup->takeoffProperties.front().choices, surface.choices);
    bool found = false;
    QCOMPARE(PDFTakeoffFormulaContext(*markup).getPropertyValue("Surface", found).text, QString("Grass"));
    QVERIFY(found);

    // Item dialog: pick list column, the value gets the case of the pick list
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    pdfviewer::PDFTakeoffItemDialog dialog(restoration, { }, estimateLibrary, true, nullptr);
    QTableWidget* table = dialog.getPropertiesTable();
    QCOMPARE(table->columnCount(), 4);
    QCOMPARE(table->item(0, 3)->text(), QString("Asphalt; Concrete; Grass"));
    QVERIFY(table->item(1, 3)->text().isEmpty());
    QCOMPARE(dialog.getItem(), restoration);
    table->item(0, 1)->setText("concrete");
    table->item(1, 3)->setText("4; 6;8");
    table->item(1, 1)->setText("6");
    const PDFTakeoffItem edited = dialog.getItem();
    QCOMPARE(edited.properties[0].value, QString("Concrete"));
    QCOMPARE(edited.properties[1].choices, QStringList({ "4", "6", "8" }));

    // A value outside of the pick list keeps the dialog open
    table->item(1, 1)->setText("5");
    QTimer::singleShot(0, []() { if (QWidget* box = QApplication::activeModalWidget()) { box->close(); } });
    dialog.accept();
    QVERIFY(dialog.result() != QDialog::Accepted);

    // Inputs dialog: a combo box with the pick list edits the own value
    pdfviewer::PDFTakeoffInputsDialog inputsDialog("Restoration", restoration.properties, { }, { }, 1, nullptr);
    QTableWidget* inputsTable = inputsDialog.getTable();
    QCOMPARE(inputsTable->item(0, 2)->data(pdfviewer::PDFTakeoffPickListDelegate::ChoicesRole).toStringList(), surface.choices);
    QVERIFY(inputsTable->item(1, 2)->data(pdfviewer::PDFTakeoffPickListDelegate::ChoicesRole).toStringList().isEmpty());
    QAbstractItemDelegate* delegate = inputsTable->itemDelegateForColumn(2);
    QVERIFY(delegate);
    const QModelIndex surfaceIndex = inputsTable->model()->index(0, 2);
    std::unique_ptr<QWidget> editor(delegate->createEditor(inputsTable->viewport(), QStyleOptionViewItem(), surfaceIndex));
    QComboBox* comboBox = qobject_cast<QComboBox*>(editor.get());
    QVERIFY(comboBox);
    QCOMPARE(comboBox->count(), 4);
    QCOMPARE(comboBox->itemText(0), QString());
    delegate->setEditorData(comboBox, surfaceIndex);
    QCOMPARE(comboBox->currentIndex(), 0);
    comboBox->setCurrentText("Concrete");
    delegate->setModelData(comboBox, inputsTable->model(), surfaceIndex);
    QCOMPARE(inputsTable->item(0, 2)->text(), QString("Concrete"));
    std::unique_ptr<QWidget> textEditor(delegate->createEditor(inputsTable->viewport(), QStyleOptionViewItem(), inputsTable->model()->index(1, 2)));
    QVERIFY(!qobject_cast<QComboBox*>(textEditor.get()));

    PDFTakeoffPropertyList changed = inputsDialog.getChangedInputs();
    QCOMPARE(changed.size(), size_t(1));
    QCOMPARE(changed.front().value, QString("Concrete"));

    // A value typed in another case gets the case of the pick list, a value outside of it is refused
    inputsTable->item(0, 2)->setText("grass");
    QCOMPARE(inputsDialog.getChangedInputs().front().value, QString("Grass"));
    inputsTable->item(0, 2)->setText("Gravel");
    QTimer::singleShot(0, []() { if (QWidget* box = QApplication::activeModalWidget()) { box->close(); } });
    inputsDialog.accept();
    QVERIFY(inputsDialog.result() != QDialog::Accepted);

    // Different values of more markups stay unless a value is chosen
    pdfviewer::PDFTakeoffInputsDialog differentDialog("Restoration", restoration.properties, { }, { "Surface" }, 2, nullptr);
    QTableWidget* differentTable = differentDialog.getTable();
    const QModelIndex differentIndex = differentTable->model()->index(0, 2);
    std::unique_ptr<QWidget> differentEditor(differentTable->itemDelegateForColumn(2)->createEditor(differentTable->viewport(), QStyleOptionViewItem(), differentIndex));
    QComboBox* differentComboBox = qobject_cast<QComboBox*>(differentEditor.get());
    differentTable->itemDelegateForColumn(2)->setEditorData(differentComboBox, differentIndex);
    QCOMPARE(differentComboBox->currentText(), differentTable->item(0, 2)->text());
    differentTable->itemDelegateForColumn(2)->setModelData(differentComboBox, differentTable->model(), differentIndex);
    QVERIFY(differentDialog.getChangedInputs().empty());
}

void TakeoffItemsTest::editorWindow()
{
    TestDocument test = createTestDocument();
    const QString fileName = m_temporaryDirectory.filePath("takeoff.pdf");
    {
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(fileName, &test.document, false));
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // Ribbon Measure > Takeoff
    QAction* panelAction = window.findChild<QAction*>("actionTakeoffItems");
    QAction* assignAction = window.findChild<QAction*>("actionChangeTakeoffItem");
    QVERIFY(panelAction);
    QVERIFY(assignAction);
    QVERIFY(!panelAction->icon().isNull());
    if (window.getRibbon())
    {
        pdfviewer::PDFRibbonPage* measurePage = window.getRibbon()->getPage("measure");
        QVERIFY(measurePage);
        pdfviewer::PDFRibbonGroup* group = measurePage->findGroup("takeoff");
        QVERIFY(group);
        int buttons = 0;
        for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
        {
            buttons += (button->getAction() == panelAction || button->getAction() == assignAction) ? 1 : 0;
        }
        QCOMPARE(buttons, 2);
    }

    pdfviewer::PDFTakeoffItemsWidget* widget = window.findChild<pdfviewer::PDFTakeoffItemsWidget*>();
    QVERIFY(widget);
    panelAction->trigger();
    QTRY_VERIFY(widget->isVisible());

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);

    PDFTakeoffItemLibrary library;
    PDFTakeoffItem pole = createItem("SL1", PDFTakeoffItemKind::Count, "Site Lighting/Poles");
    pole.color = QColor(200, 0, 0);
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length, "Site Work");
    PDFTakeoffItem paving = createItem("Paving", PDFTakeoffItemKind::Area, "Site Work");
    library.items = { pole, trench, paving };
    // Empty library: the first steps are offered instead of an empty tree
    widget->setLibrary(PDFTakeoffItemLibrary());
    QVERIFY(widget->getEmptyLibraryWidget()->isVisibleTo(widget));
    QVERIFY(!widget->getTreeWidget()->isVisibleTo(widget));
    QVERIFY(widget->getEmptyLibraryWidget()->findChild<QPushButton*>("takeoffEmptyStarterButton"));

    widget->setLibrary(library);
    QCOMPARE(PDFTakeoffItemLibrary::load(), library);
    QVERIFY(!widget->getEmptyLibraryWidget()->isVisibleTo(widget));
    QVERIFY(widget->getTreeWidget()->isVisibleTo(widget));

    // Tree: folders and items
    widget->setCurrentItemId(pole.id);
    QCOMPARE(widget->getCurrentItemId(), pole.id);
    QVERIFY(widget->getTreeWidget()->currentItem()->parent());
    QCOMPARE(widget->getTreeWidget()->currentItem()->parent()->text(0), QString("Poles"));

    // Count item: each click places a marker of the item
    QVERIFY(widget->activateItem(pole.id));
    QCOMPARE(widget->getActiveItem()->id, pole.id);
    QCOMPARE(controller->getToolManager()->getActiveTool(), widget->getCountTool());
    QCOMPARE(widget->getCountTool()->placeMarkup(0, QPointF(300, 200)).size(), size_t(1));
    QCOMPARE(widget->getCountTool()->placeMarkup(0, QPointF(330, 200)).size(), size_t(1));
    QCOMPARE(PDFTakeoffItems::getItemAnnotations(controller->getDocument(), pole.id).size(), size_t(2));
    QCOMPARE(widget->getActiveItem()->id, pole.id);

    // Quantities of the items follow the markups: the column of the item and the totals of its folders
    auto getQuantityCell = [widget](const QString& idOrFolder) -> QString
    {
        for (QTreeWidgetItemIterator it(widget->getTreeWidget()); *it; ++it)
        {
            const QString itemId = (*it)->data(0, Qt::UserRole).toString();
            if (itemId == idOrFolder || (itemId.isEmpty() && (*it)->data(0, Qt::UserRole + 1).toString() == idOrFolder))
            {
                return (*it)->text(pdfviewer::PDFTakeoffItemsWidget::QuantityColumn);
            }
        }
        return QString("<missing>");
    };
    QCOMPARE(widget->getTreeWidget()->headerItem()->text(pdfviewer::PDFTakeoffItemsWidget::QuantityColumn), QString("Quantity"));
    QVERIFY(widget->getTreeWidget()->isColumnHidden(pdfviewer::PDFTakeoffItemsWidget::KindColumn));
    QCOMPARE(widget->getTreeWidget()->textElideMode(), Qt::ElideMiddle);
    QTRY_COMPARE(widget->getQuantityText(pole.id), QString("2"));
    QCOMPARE(getQuantityCell(pole.id), QString("2"));
    QCOMPARE(getQuantityCell("Site Lighting/Poles"), QString("2"));
    QCOMPARE(getQuantityCell("Site Lighting"), QString("2"));
    QCOMPARE(widget->getQuantityText(trench.id), QString());
    QCOMPARE(getQuantityCell(trench.id), QString());
    QCOMPARE(getQuantityCell("Site Work"), QString());
    QVERIFY(widget->getTreeWidget()->currentItem());
    QVERIFY(widget->getTreeWidget()->currentItem()->toolTip(pdfviewer::PDFTakeoffItemsWidget::QuantityColumn).contains("2 markups on 1 sheet"));

    // Another tool stops the item
    controller->getToolManager()->setActiveTool(nullptr);
    QVERIFY(!widget->getActiveItem());

    // Length item: the polyline measurement tool is started, a new measurement gets the item
    // Actions of the plugins belong to the plugins, they are found by the buttons of the ribbon
    auto findPluginAction = [&window](const char* name) -> QAction*
    {
        for (pdfviewer::PDFRibbonButton* button : window.findChildren<pdfviewer::PDFRibbonButton*>())
        {
            if (button->getAction() && button->getAction()->objectName() == QLatin1String(name))
            {
                return button->getAction();
            }

            // Variants of a tool (Rectangle Area) are in the menu of its button
            if (QMenu* menu = button->menu())
            {
                for (QAction* action : menu->actions())
                {
                    if (action->objectName() == QLatin1String(name))
                    {
                        return action;
                    }
                }
            }
        }
        return nullptr;
    };

    QAction* polylineAction = findPluginAction("dimensiontool_PolylineAction");
    QVERIFY(polylineAction);
    {
        QVERIFY(widget->activateItem(trench.id));
        QVERIFY(polylineAction->isChecked());
        QCOMPARE(widget->getActiveItem()->id, trench.id);

        PDFObjectReference newLength;
        {
            PDFDocumentBuilder builder(controller->getDocument());
            newLength = addLength(builder, test.page, QPointF(100, 500), 72.0, "Polyline");
            PDFDocumentPointer pointer(new PDFDocument(builder.build()));
            controller->onDocumentModified(PDFModifiedDocument(std::move(pointer), controller->getOptionalContentActivity(), PDFModifiedDocument::Annotation));
        }
        QCOMPARE(PDFTakeoffItems::getAssignment(controller->getDocument(), newLength).id, trench.id);
        QCOMPARE(getSubject(*controller->getDocument(), newLength), QString("Trench"));
        QTRY_COMPARE(widget->getQuantityText(trench.id), QString("1 ft"));
        QCOMPARE(getQuantityCell(trench.id), QString("1 ft"));
        QCOMPARE(getQuantityCell("Site Work"), QString("1 ft"));

        // Area item switches the tool, the length item is no longer active
        QAction* areaAction = findPluginAction("dimensiontool_AreaAction");
        QVERIFY(areaAction);
        QVERIFY(widget->activateItem(paving.id));
        QVERIFY(areaAction->isChecked());
        QVERIFY(!polylineAction->isChecked());
        QCOMPARE(widget->getActiveItem()->id, paving.id);

        // Other ways to draw an area (rectangle, dynamic fill) keep the item, their buttons are in the panel
        QAction* rectangleAction = findPluginAction("dimensiontool_RectangleAreaAction");
        QAction* dynamicFillAction = findPluginAction("dimensiontool_DynamicFillAction");
        QVERIFY(rectangleAction && dynamicFillAction);
        QVERIFY(widget->getDrawModesWidget()->isVisibleTo(widget));
        QToolButton* rectangleButton = widget->getDrawModesWidget()->findChild<QToolButton*>("takeoffDrawMode_dimensiontool_RectangleAreaAction");
        QVERIFY(rectangleButton);
        QVERIFY(!widget->getDrawModesWidget()->findChild<QToolButton*>("takeoffDrawMode_dimensiontool_PolylineAction"));
        rectangleButton->click();
        QVERIFY(rectangleAction->isChecked());
        QVERIFY(!areaAction->isChecked());
        QCOMPARE(widget->getActiveItem()->id, paving.id);
        {
            PDFDocumentBuilder builder(controller->getDocument());
            const PDFObjectReference newArea = builder.createAnnotationPolygon(test.page, QPolygonF({ QPointF(400, 100), QPointF(472, 100), QPointF(472, 172), QPointF(400, 172) }), 1.0, QColor(), Qt::green, "Alice", "Rectangle Area", QString());
            setEntry(builder, newArea, "IT", PDFObject::createName("PolygonDimension"));
            setEntry(builder, newArea, "Measure", createMeasure(1.0 / 72.0));
            PDFDocumentPointer pointer(new PDFDocument(builder.build()));
            controller->onDocumentModified(PDFModifiedDocument(std::move(pointer), controller->getOptionalContentActivity(), PDFModifiedDocument::Annotation));
            QCOMPARE(PDFTakeoffItems::getAssignment(controller->getDocument(), newArea).id, paving.id);
        }

        dynamicFillAction->trigger();
        QVERIFY(dynamicFillAction->isChecked());
        QCOMPARE(widget->getActiveItem()->id, paving.id);

        // Drawn again: the chosen way stays
        QVERIFY(widget->activateItem(paving.id));
        QVERIFY(dynamicFillAction->isChecked());
        QVERIFY(!areaAction->isChecked());

        // A tool of another kind stops the item
        polylineAction->trigger();
        QVERIFY(!widget->getActiveItem());
        QVERIFY(!widget->getDrawModesWidget()->isVisibleTo(widget));
        polylineAction->trigger();
        QVERIFY(!polylineAction->isChecked());

        QVERIFY(widget->activateItem(paving.id));
        QVERIFY(areaAction->isChecked());

        // The measuring tool stopped: no item, new markups stay without an item
        areaAction->trigger();
        QVERIFY(!areaAction->isChecked());
        QVERIFY(!widget->getActiveItem());
        {
            PDFDocumentBuilder builder(controller->getDocument());
            newLength = addLength(builder, test.page, QPointF(100, 550), 72.0, "Polyline");
            PDFDocumentPointer pointer(new PDFDocument(builder.build()));
            controller->onDocumentModified(PDFModifiedDocument(std::move(pointer), controller->getOptionalContentActivity(), PDFModifiedDocument::Annotation));
        }
        QVERIFY(!PDFTakeoffItems::getAssignment(controller->getDocument(), newLength).isValid());
    }

    // Change Takeoff Item of existing markups, one step of the undo
    QCOMPARE(widget->assignItem({ test.length, test.count }, trench.id), 1);
    QCOMPARE(getSubject(*controller->getDocument(), test.length), QString("Trench"));
    QTRY_COMPARE(widget->getQuantityText(trench.id), QString("3 ft"));
    QAction* undoAction = window.findChild<QAction*>("actionUndo");
    QVERIFY(undoAction && undoAction->isEnabled());
    undoAction->trigger();
    QCOMPARE(getSubject(*controller->getDocument(), test.length), QString("Conduit"));
    QTRY_COMPARE(widget->getQuantityText(trench.id), QString("1 ft"));

    // A hidden panel collects the quantities when it is shown again
    panelAction->trigger();
    QTRY_VERIFY(!widget->isVisible());
    QCOMPARE(widget->assignItem({ test.length }, trench.id), 1);
    QTest::qWait(300);
    QCOMPARE(widget->getQuantityText(trench.id), QString("1 ft"));
    panelAction->trigger();
    QTRY_VERIFY(widget->isVisible());
    QCOMPARE(widget->getQuantityText(trench.id), QString("3 ft"));
    undoAction->trigger();
    QTRY_COMPARE(widget->getQuantityText(trench.id), QString("1 ft"));

    // Context menu of a markup
    QMenu menu;
    widget->fillContextMenu(&menu, { test.length });
    QVERIFY(std::any_of(menu.actions().cbegin(), menu.actions().cend(), [](QAction* action) { return action->objectName() == "contextChangeTakeoffItemAction"; }));
    QVERIFY(std::none_of(menu.actions().cbegin(), menu.actions().cend(), [](QAction* action) { return action->objectName() == "contextClearTakeoffItemAction"; }));

    // Edited item: the markups of the document follow
    pole.name = "SL1A";
    pole.color = QColor(0, 160, 0);
    widget->updateItem(pole);
    const std::vector<PDFObjectReference> poleMarkers = PDFTakeoffItems::getItemAnnotations(controller->getDocument(), pole.id);
    QCOMPARE(poleMarkers.size(), size_t(2));
    for (const PDFObjectReference& marker : poleMarkers)
    {
        QCOMPARE(getSubject(*controller->getDocument(), marker), QString("SL1A"));
        QCOMPARE(getColor(*controller->getDocument(), marker), QColor(0, 160, 0));
    }

    QMenu itemMenu;
    widget->fillContextMenu(&itemMenu, { poleMarkers.front() });
    QVERIFY(std::any_of(itemMenu.actions().cbegin(), itemMenu.actions().cend(), [](QAction* action) { return action->objectName() == "contextClearTakeoffItemAction"; }));
    QCOMPARE(widget->selectItemMarkups(pole.id), 2);
    QCOMPARE(controller->getAnnotationManager()->getSelectedAnnotations().size(), size_t(2));

    // Removed from the library: the markups keep the item, it is listed in the document
    widget->removeItem(pole.id);
    QVERIFY(!widget->getLibrary().findItem(pole.id));
    bool isListed = false;
    for (QTreeWidgetItemIterator it(widget->getTreeWidget()); *it; ++it)
    {
        isListed = isListed || (*it)->data(0, Qt::UserRole).toString() == pole.id;
    }
    QVERIFY(isListed);

    // Items of the document: A1, Conduit, Parking (and the measurement without an item
    // drawn above) become items, the removed item of the markups returns to the library
    QCOMPARE(widget->importFromDocument(false), 5);
    QVERIFY(widget->getLibrary().findItemByName("A1"));
    QVERIFY(widget->getLibrary().findItemByName("Conduit"));
    QVERIFY(widget->getLibrary().findItem(pole.id));
    QCOMPARE(PDFTakeoffItems::getAssignment(controller->getDocument(), test.count).name, QString("A1"));
    QCOMPARE(PDFTakeoffItems::getAssignment(controller->getDocument(), test.length).name, QString("Conduit"));
    QCOMPARE(widget->importFromDocument(false), 0);

    // Items changed by an import of a table are written into their markups as by Edit Item,
    // the kind of an item with markups stays
    {
        PDFTakeoffItem conduit = *widget->getLibrary().findItemByName("Conduit");
        QCOMPARE(conduit.kind, PDFTakeoffItemKind::Length);
        conduit.properties = { { "Depth", "24", "in" }, { "Width", "12", "in" } };
        widget->updateItem(conduit);
        QCOMPARE(PDFTakeoffItems::getAssignment(controller->getDocument(), test.length).properties.size(), size_t(2));

        // The table as the panel exports it (with the names of the assemblies)
        const QString exportedFileName = m_temporaryDirectory.filePath("exported-items.csv");
        QString exportError;
        QVERIFY2(widget->exportLibraryFile(exportedFileName, &exportError), qPrintable(exportError));
        std::vector<PDFPriceListSheet> exportedSheets;
        QVERIFY2(PDFPriceListImport::readFile(exportedFileName, exportedSheets, &exportError), qPrintable(exportError));
        QCOMPARE(exportedSheets.size(), size_t(1));
        std::vector<QStringList> table = exportedSheets.front().rows;
        const qsizetype depthColumn = table.front().indexOf("Depth (in)");
        QVERIFY(depthColumn > 0);
        bool isChanged = false;
        for (size_t i = 1; i < table.size(); ++i)
        {
            if (table[i][1] == "Conduit")
            {
                table[i][depthColumn] = "36";
                table[i][2] = "count";
                table[i][3] = "EA";
                isChanged = true;
            }
        }
        QVERIFY(isChanged);

        const QString tableFileName = m_temporaryDirectory.filePath("edited-items.csv");
        {
            QFile file(tableFileName);
            QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
            file.write(PDFMarkupsList::createCsv(table).toUtf8());
        }

        const PDFDocument* documentBeforeImport = controller->getDocument();
        QString message;
        QVERIFY2(widget->importLibraryFile(tableFileName, &message), qPrintable(message));
        QVERIFY2(message.contains("1 takeoff items updated"), qPrintable(message));
        QCOMPARE(widget->getLibrary().findItem(conduit.id)->findProperty("Depth")->value, QString("36"));
        QCOMPARE(widget->getLibrary().findItem(conduit.id)->kind, PDFTakeoffItemKind::Length);
        QVERIFY2(message.contains("Conduit"), qPrintable(message));     // The kept kind is reported

        const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(controller->getDocument(), test.length);
        QCOMPARE(assignment.properties.size(), size_t(2));
        QCOMPARE(assignment.properties.front().value, QString("36"));
        const PDFMarkupsListItems markups = PDFMarkupsList::collect(controller->getDocument());
        QCOMPARE(findItem(markups, test.length)->takeoffProperties.front().value, QString("36"));

        // An import changing nothing does not change the document
        documentBeforeImport = controller->getDocument();
        QVERIFY2(widget->importLibraryFile(tableFileName, &message), qPrintable(message));
        QVERIFY(!message.contains("updated"));
        QCOMPARE(controller->getDocument(), documentBeforeImport);
    }
}

void TakeoffItemsTest::screenshot()
{
    // PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_FILE = file, PDF4QT_TAKEOFF_ITEMS_SCREENSHOT = image,
    // PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_POINTS = "A=x,y;x,y|B=x,y" (count items placed at the
    // points of the first page, page coordinates; items missing in the example library are created)
    const QString fileName = qEnvironmentVariable("PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_FILE");
    const QString imageFileName = qEnvironmentVariable("PDF4QT_TAKEOFF_ITEMS_SCREENSHOT");
    if (fileName.isEmpty() || imageFileName.isEmpty())
    {
        QSKIP("PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_FILE and PDF4QT_TAKEOFF_ITEMS_SCREENSHOT are not set");
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1600, 1000);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 30000);

    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::createExample(&estimateLibrary);

    pdfviewer::PDFTakeoffItemsWidget* widget = window.findChild<pdfviewer::PDFTakeoffItemsWidget*>();
    QVERIFY(widget);
    window.findChild<QAction*>("actionTakeoffItems")->trigger();

    const QColor colors[] = { QColor(220, 30, 30), QColor(30, 90, 220), QColor(0, 150, 70) };
    const PDFTakeoffMarkerShape shapes[] = { PDFTakeoffMarkerShape::Circle, PDFTakeoffMarkerShape::Triangle, PDFTakeoffMarkerShape::Square };
    const QStringList groups = qEnvironmentVariable("PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_POINTS").split('|', Qt::SkipEmptyParts);
    std::vector<std::pair<QString, std::vector<QPointF>>> placements;
    for (const QString& group : groups)
    {
        const QStringList parts = group.split('=');
        if (parts.size() != 2)
        {
            continue;
        }

        const QString name = parts[0].trimmed();
        if (!library.findItemByName(name))
        {
            PDFTakeoffItem item = createItem(name, PDFTakeoffItemKind::Count, "Site Lighting/Poles");
            item.color = colors[placements.size() % std::size(colors)];
            item.shape = shapes[placements.size() % std::size(shapes)];
            item.markerSize = 14.0;
            item.description = QString("Pole type %1").arg(name);
            library.items.push_back(item);
        }

        std::vector<QPointF> points;
        for (const QString& pointText : parts[1].split(';', Qt::SkipEmptyParts))
        {
            const QStringList coordinates = pointText.split(',');
            if (coordinates.size() == 2)
            {
                points.emplace_back(coordinates[0].toDouble(), coordinates[1].toDouble());
            }
        }
        placements.emplace_back(name, std::move(points));
    }
    widget->setLibrary(library);

    for (const auto& placement : placements)
    {
        const QString itemId = widget->getLibrary().findItemByName(placement.first)->id;
        QVERIFY(widget->activateItem(itemId));
        for (const QPointF& point : placement.second)
        {
            widget->getCountTool()->placeMarkup(0, point);
        }
    }

    if (!placements.empty())
    {
        widget->setCurrentItemId(widget->getLibrary().findItemByName(placements.back().first)->id);
    }

    // PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_ZOOM = "left,bottom,right,top" of the first page
    controller->getAnnotationManager()->setSelectedAnnotations({ });
    const QStringList zoom = qEnvironmentVariable("PDF4QT_TAKEOFF_ITEMS_SCREENSHOT_ZOOM").split(',');
    if (zoom.size() == 4)
    {
        controller->getPdfWidget()->getDrawWidgetProxy()->zoomToPageRectangle(0, QRectF(QPointF(zoom[0].toDouble(), zoom[1].toDouble()), QPointF(zoom[2].toDouble(), zoom[3].toDouble())).normalized());
    }

    QTest::qWait(3000);
    QVERIFY(window.grab().save(imageFileName));
}

void TakeoffItemsTest::tableImport()
{
    const PDFEstimateLibrary estimateLibrary = PDFEstimateLibrary::createExample();
    QVERIFY(!estimateLibrary.assemblies.empty());
    const PDFAssembly& assembly = estimateLibrary.assemblies.front();

    // A title above the header, columns in another order, an own property with a unit
    std::vector<QStringList> rows = {
        { "Site Lighting Conditions" },
        { },
        { "Category", "Item", "UOM", "Colour", "Assembly", "Notes", "Depth (in)", "Crew" },
        { "Site / Poles", "Pole Base", "EA", "#ff0000", assembly.name, "Concrete base", "", "" },
        { "Site", "Trench", "LF", "green", "", "", "24", "B" },
        { "Site", "Paving", "SF", "", "", "", "=4 + 2", "" },
        { "Site", "Unknown Kind", "", "", "", "", "", "" },
        { "Site", "", "EA", "", "", "", "", "" },
        { "site", "TRENCH", "LF", "", "", "", "", "" },
        { "", "", "", "", "", "", "", "" },
        { "Site", "Formula", "LF", "", "", "", "'=1+1", "" } };

    QString errorMessage;
    int skippedRows = -1;
    const PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::fromTable(rows, &estimateLibrary, &errorMessage, &skippedRows);
    QCOMPARE(library.items.size(), size_t(5));
    QCOMPARE(skippedRows, 2);

    const PDFTakeoffItem* pole = library.findItemByName("Pole Base");
    QVERIFY(pole);
    QCOMPARE(pole->kind, PDFTakeoffItemKind::Count);
    QCOMPARE(pole->folder, QString("Site/Poles"));
    QCOMPARE(pole->color, QColor(Qt::red));
    QCOMPARE(pole->assemblyId, assembly.id);
    QCOMPARE(pole->description, QString("Concrete base"));
    QVERIFY(pole->properties.empty());
    QCOMPARE(pole->id, PDFTakeoffItemLibrary::getTableItemId("Site/Poles", "Pole Base"));

    const PDFTakeoffItem* trench = library.findItemByName("Trench");
    QVERIFY(trench);
    QCOMPARE(trench->kind, PDFTakeoffItemKind::Length);
    QCOMPARE(trench->color, QColor("green"));
    QVERIFY(trench->findProperty("Depth"));
    QCOMPARE(trench->findProperty("Depth")->value, QString("24"));
    QCOMPARE(trench->findProperty("Depth")->unit, QString("in"));
    QCOMPARE(trench->findProperty("Crew")->value, QString("B"));

    QCOMPARE(library.findItemByName("Paving")->kind, PDFTakeoffItemKind::Area);
    QCOMPARE(library.findItemByName("Paving")->findProperty("Depth")->value, QString("=4 + 2"));
    QCOMPARE(library.findItemByName("Unknown Kind")->kind, PDFTakeoffItemKind::Count);
    QCOMPARE(library.findItemByName("Formula")->findProperty("Depth")->value, QString("=1+1"));
    QVERIFY(library.folders.contains("Site/Poles"));

    // Export and import again gives the same items
    const std::vector<QStringList> table = library.toTable(&estimateLibrary);
    QCOMPARE(table.size(), size_t(6));
    QCOMPARE(table.front().mid(0, 4), QStringList({ "Folder", "Name", "Kind", "Unit" }));
    QVERIFY(table.front().contains("Depth (in)"));
    const PDFTakeoffItemLibrary reimported = PDFTakeoffItemLibrary::fromTable(table, &estimateLibrary, &errorMessage, &skippedRows);
    QCOMPARE(skippedRows, 0);
    QCOMPARE(reimported.items.size(), library.items.size());
    for (const PDFTakeoffItem& item : library.items)
    {
        const PDFTakeoffItem* other = reimported.findItem(item.id);
        QVERIFY(other);
        QCOMPARE(other->name, item.name);
        QCOMPARE(other->kind, item.kind);
        QCOMPARE(other->folder, item.folder);
        QCOMPARE(other->color, item.color);
        QCOMPARE(other->assemblyId, item.assemblyId);
        QCOMPARE(other->properties.size(), item.properties.size());
    }

    // The same property in other units has its own column (3 ft is not written as 3 in)
    PDFTakeoffItemLibrary unitLibrary;
    PDFTakeoffItem slab = createItem("Slab", PDFTakeoffItemKind::Area);
    slab.properties = { { "Depth", "4", "in" } };
    PDFTakeoffItem footing = createItem("Footing", PDFTakeoffItemKind::Length);
    footing.properties = { { "Depth", "3", "ft" }, { "Width", "2", "ft" } };
    unitLibrary.items = { slab, footing };
    const std::vector<QStringList> unitTable = unitLibrary.toTable(nullptr);
    QVERIFY(unitTable.front().contains("Depth (in)"));
    QVERIFY(unitTable.front().contains("Depth (ft)"));
    const PDFTakeoffItemLibrary unitReimported = PDFTakeoffItemLibrary::fromTable(unitTable, nullptr, &errorMessage, &skippedRows);
    for (const PDFTakeoffItem& item : unitLibrary.items)
    {
        const PDFTakeoffItem* other = unitReimported.findItemByName(item.name);
        QVERIFY(other);
        QCOMPARE(other->properties, item.properties);
    }

    // Units of volumes and of large areas
    const PDFTakeoffItemLibrary volumes = PDFTakeoffItemLibrary::fromTable({ { "Name", "Unit", "Width (in)", "Depth (in)" },
                                                                             { "Slab", "CY", "", "6" }, { "Footing", "C.Y.", "24", "12" }, { "Seeding", "Acre", "", "" } }, nullptr, &errorMessage);
    QCOMPARE(volumes.items.size(), size_t(3));
    QCOMPARE(volumes.items[0].kind, PDFTakeoffItemKind::Area);
    QCOMPARE(volumes.items[1].kind, PDFTakeoffItemKind::Length);
    QCOMPARE(volumes.items[2].kind, PDFTakeoffItemKind::Area);

    // Description as the name, when there is no name column
    const PDFTakeoffItemLibrary byDescription = PDFTakeoffItemLibrary::fromTable({ { "Description", "Unit" }, { "Curb", "LF" } }, nullptr, &errorMessage);
    QCOMPARE(byDescription.items.size(), size_t(1));
    QCOMPARE(byDescription.items.front().name, QString("Curb"));
    QCOMPARE(byDescription.items.front().kind, PDFTakeoffItemKind::Length);

    // No name column
    errorMessage.clear();
    QVERIFY(PDFTakeoffItemLibrary::fromTable({ { "Price", "Qty" }, { "1", "2" } }, nullptr, &errorMessage).items.empty());
    QVERIFY(!errorMessage.isEmpty());
}

void TakeoffItemsTest::tableImportKinds()
{
    // Units of the bid tabs and of the price lists decide the kind
    auto getKind = [](const char* unit)
    {
        const PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::fromTable({ { "Name", "Unit" }, { "Curb", unit } }, nullptr);
        return library.items.size() == 1 ? library.items.front().kind : PDFTakeoffItemKind::LastKind;
    };

    for (const char* unit : { "LF", "lf", "Lin Ft", "LIN. FT.", "Linear Feet", "linear foot", "Lineal Ft", "FT", "Feet", "YD", "Yards", "IN", "M", "LM", "meters", "Lin M" })
    {
        QVERIFY2(getKind(unit) == PDFTakeoffItemKind::Length, unit);
    }
    for (const char* unit : { "SF", "sf", "Sq Ft", "SQ. FT.", "Square Feet", "SY", "Sq Yd", "Square Yards", "M2", "Sq M", "Square Meters", "SM", "ft2" })
    {
        QVERIFY2(getKind(unit) == PDFTakeoffItemKind::Area, unit);
    }
    for (const char* unit : { "EA", "ea", "Each", "EACH", "pcs", "" , "bundle" })
    {
        QVERIFY2(getKind(unit) == PDFTakeoffItemKind::Count, unit);
    }
}

void TakeoffItemsTest::tableImportRoundTrip()
{
    // The same property in two units: each item keeps its unit
    PDFTakeoffItemLibrary library;
    PDFTakeoffItem borePit = createItem("Bore Pit", PDFTakeoffItemKind::Area);
    borePit.properties = { { "Depth", "4", "ft" }, { "Crew", "B", QString() } };
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);
    trench.properties = { { "Depth", "24", "in" }, { "Width", "=6 * 2", "in" } };
    PDFTakeoffItem walk = createItem("Walk", PDFTakeoffItemKind::Area);
    walk.properties = { { "Depth", "0.1", QString() } };
    library.items = { borePit, trench, walk };

    QString errorMessage;
    int skippedRows = -1;
    PDFTakeoffItemLibrary reimported = PDFTakeoffItemLibrary::fromTable(library.toTable(nullptr), nullptr, &errorMessage, &skippedRows);
    QCOMPARE(skippedRows, 0);
    QCOMPARE(reimported.items.size(), size_t(3));
    for (const PDFTakeoffItem& item : library.items)
    {
        const PDFTakeoffItem* other = reimported.findItemByName(item.name);
        QVERIFY(other);
        QCOMPARE(other->properties.size(), item.properties.size());
        for (const PDFTakeoffProperty& property : item.properties)
        {
            const PDFTakeoffProperty* otherProperty = other->findProperty(property.name);
            QVERIFY2(otherProperty, qPrintable(property.name));
            QCOMPARE(otherProperty->value, property.value);
            QCOMPARE(otherProperty->unit, property.unit);
        }
    }

    // Runs, pick lists, line widths and the style of the markers
    PDFTakeoffItem run = createItem("Conduit Run", PDFTakeoffItemKind::Length, "Power");
    run.run = true;
    run.lineWidth = 2.5;
    run.properties = PDFTakeoffRuns::createRunProperties();
    PDFTakeoffProperty size;
    size.name = "Wire";
    size.value = "#10";
    size.choices = QStringList({ "#12", "#10", "#8" });
    run.properties.push_back(size);
    PDFTakeoffProperty phase;
    phase.name = "Phase";
    phase.choices = QStringList({ "A", "B" });
    run.properties.push_back(phase);
    QVERIFY(run.isRun());
    PDFTakeoffItem pole = createItem("Pole", PDFTakeoffItemKind::Count, "Power");
    pole.shape = PDFTakeoffMarkerShape::Square;
    pole.markerSize = 20.0;
    library.items = { run, pole };
    library.folders = QStringList({ "Power" });

    reimported = PDFTakeoffItemLibrary::fromTable(library.toTable(nullptr), nullptr, &errorMessage, &skippedRows);
    QCOMPARE(reimported.items.size(), size_t(2));
    const PDFTakeoffItem* otherRun = reimported.findItemByName("Conduit Run");
    QVERIFY(otherRun);
    QVERIFY(otherRun->isRun());
    QCOMPARE(otherRun->lineWidth, 2.5);
    QCOMPARE(otherRun->properties.size(), run.properties.size());
    for (const PDFTakeoffProperty& property : run.properties)
    {
        const PDFTakeoffProperty* otherProperty = otherRun->findProperty(property.name);
        QVERIFY2(otherProperty, qPrintable(property.name));
        QCOMPARE(*otherProperty, property);
    }
    const PDFTakeoffItem* otherPole = reimported.findItemByName("Pole");
    QVERIFY(otherPole);
    QVERIFY(!otherPole->isRun());
    QCOMPARE(otherPole->shape, PDFTakeoffMarkerShape::Square);
    QCOMPARE(otherPole->markerSize, 20.0);
    QCOMPARE(otherPole->lineWidth, pole.lineWidth);
    QVERIFY(otherPole->properties.empty());

    // Names protected by the CSV export against formulas come back as they were
    PDFTakeoffItem spare = createItem("+20% Spare", PDFTakeoffItemKind::Count);
    PDFTakeoffItem feed = createItem("-48V Feed", PDFTakeoffItemKind::Length, "@Site");
    feed.description = "=not a formula";
    library = PDFTakeoffItemLibrary();
    library.items = { spare, feed };
    const PDFPriceListSheet sheet = PDFPriceListImport::readCsv(PDFMarkupsList::createCsv(library.toTable(nullptr)).toUtf8());
    reimported = PDFTakeoffItemLibrary::fromTable(sheet.rows, nullptr, &errorMessage, &skippedRows);
    QCOMPARE(reimported.items.size(), size_t(2));
    QVERIFY(reimported.findItemByName("+20% Spare"));
    QVERIFY(reimported.findItemByName("-48V Feed"));
    QCOMPARE(reimported.findItemByName("-48V Feed")->folder, QString("@Site"));
    QCOMPARE(reimported.findItemByName("-48V Feed")->description, QString("=not a formula"));
}

void TakeoffItemsTest::tableImportNotes()
{
    // Columns of a bid tab named as the quantities of the formulas are no properties,
    // values which are no valid formulas neither
    const std::vector<QStringList> rows = {
        { "Item", "Unit", "Qty", "Length (ft)", "Quantity", "Crew", "Depth (in)" },
        { "Pole", "EA", "4", "", "4", "=B2 *", "" },
        { "Trench", "LF", "1", "120", "1", "B", "24" } };
    const PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::fromTable(rows, nullptr);
    QCOMPARE(library.items.size(), size_t(2));
    for (const PDFTakeoffItem& item : library.items)
    {
        QVERIFY2(PDFTakeoffItems::validateProperties(item.properties).isEmpty(), qPrintable(PDFTakeoffItems::validateProperties(item.properties)));
    }
    QVERIFY(library.findItemByName("Pole")->properties.empty());
    QCOMPARE(library.findItemByName("Trench")->properties.size(), size_t(2));
    QCOMPARE(library.findItemByName("Trench")->findProperty("Crew")->value, QString("B"));
    QCOMPARE(library.findItemByName("Trench")->findProperty("Depth")->value, QString("24"));

    PDFTakeoffTableInfo info;
    PDFTakeoffItemLibrary::fromTable(rows, nullptr, nullptr, nullptr, &info);
    QCOMPARE(info.items.size(), size_t(2));
    QCOMPARE(info.notes.size(), qsizetype(4));
    QVERIFY2(info.notes[0].contains("'Qty'"), qPrintable(info.notes[0]));
    QVERIFY2(info.notes[1].contains("'Length (ft)'"), qPrintable(info.notes[1]));
    QVERIFY2(info.notes[2].contains("'Quantity'"), qPrintable(info.notes[2]));
    QVERIFY2(info.notes[3].startsWith("Row 2:") && info.notes[3].contains("Crew"), qPrintable(info.notes[3]));
    QVERIFY(info.items[0].kind);
    QVERIFY(!info.items[0].shape && !info.items[0].markerSize && !info.items[0].lineWidth && !info.items[0].run && !info.items[0].description && !info.items[0].assembly);
    QCOMPARE(info.items[0].emptyProperties, QStringList({ "Depth" }));
    QVERIFY(info.items[1].emptyProperties.isEmpty());

    // Slopes of the cells of Excel: a percent cell holds 0.08 for 8%, a pitch 6/12 and a ratio
    // 3:1 typed into Excel became a date and a time (their numbers are not slopes), and
    // a number which is no slope is refused
    const std::vector<QStringList> slopeRows = {
        { "Name", "Unit", "Slope", "Depth (in)", "Waste" },
        { "Ramp", "LF", "0.08", "24", "0.1" },
        { "Roof", "SF", "46185", "46185", "" },
        { "Bank", "SF", "0.12569", "", "" },
        { "Walk", "SF", "2", "", "" },
        { "Wall", "SF", "46185", "", "" },
        { "Path", "LF", "steep", "", "" },
        { "Dock", "LF", "= 4 + 4", "", "" },
        { "Lane", "LF", "1:12", "", "" } };
    info = PDFTakeoffTableInfo();
    info.percentCells = { { 1, 2 }, { 1, 4 } };
    info.dateCells = { { 2, 2 }, { 2, 3 }, { 3, 2 } };
    const PDFTakeoffItemLibrary slopes = PDFTakeoffItemLibrary::fromTable(slopeRows, nullptr, nullptr, nullptr, &info);
    QCOMPARE(slopes.items.size(), size_t(8));
    QCOMPARE(slopes.findItemByName("Ramp")->findProperty("Slope")->value, QString("8%"));
    QCOMPARE(slopes.findItemByName("Ramp")->findProperty("Waste")->value, QString("0.1"));     // Other properties keep the number of the cell
    QVERIFY(slopes.findItemByName("Roof")->properties.empty());
    QVERIFY(slopes.findItemByName("Bank")->properties.empty());
    QCOMPARE(slopes.findItemByName("Walk")->findProperty("Slope")->value, QString("2"));
    QVERIFY(slopes.findItemByName("Wall")->properties.empty());
    QVERIFY(slopes.findItemByName("Path")->properties.empty());
    QCOMPARE(slopes.findItemByName("Dock")->findProperty("Slope")->value, QString("= 4 + 4"));
    QCOMPARE(slopes.findItemByName("Lane")->findProperty("Slope")->value, QString("1:12"));
    QCOMPARE(info.notes.size(), qsizetype(5));
    QVERIFY2(info.notes[0].startsWith("Row 3:") && info.notes[0].contains("date"), qPrintable(info.notes[0]));
    QVERIFY2(info.notes[1].startsWith("Row 3:") && info.notes[1].contains("Depth"), qPrintable(info.notes[1]));
    QVERIFY2(info.notes[2].startsWith("Row 4:") && info.notes[2].contains("date"), qPrintable(info.notes[2]));
    QVERIFY2(info.notes[3].startsWith("Row 6:") && info.notes[3].contains("46185"), qPrintable(info.notes[3]));
    QVERIFY2(info.notes[4].startsWith("Row 7:") && info.notes[4].contains("steep"), qPrintable(info.notes[4]));
    // Refused values are not empty cells: they do not clear the value of an item
    QVERIFY(info.items[1].emptyProperties == QStringList({ "Waste" }));

    // Update of an item: only the values of the table, the kind of an item with markups stays,
    // an item is not updated into an invalid one
    PDFTakeoffItem item = createItem("Trench", PDFTakeoffItemKind::Length);
    item.assemblyId = "trench-24";
    item.description = "Feeder trench";
    PDFTakeoffProperty crew;
    crew.name = "Crew";
    crew.value = "A";
    crew.choices = QStringList({ "A", "B" });
    item.properties = { { "Depth", "24", "in" }, crew };
    const PDFTakeoffItem originalItem = item;

    info = PDFTakeoffTableInfo();
    PDFTakeoffItemLibrary tableLibrary = PDFTakeoffItemLibrary::fromTable({ { "Name", "Unit", "Depth", "Crew" }, { "Trench", "SF", "30", "b" } }, nullptr, nullptr, nullptr, &info);
    QStringList notes;
    QVERIFY(PDFTakeoffItemLibrary::updateItemFromTable(item, tableLibrary.items.front(), info.items.front(), true, &notes));
    QCOMPARE(item.kind, PDFTakeoffItemKind::Length);
    QCOMPARE(notes.size(), qsizetype(1));
    QCOMPARE(item.id, originalItem.id);
    QCOMPARE(item.assemblyId, originalItem.assemblyId);
    QCOMPARE(item.description, originalItem.description);
    QCOMPARE(item.color, originalItem.color);
    QCOMPARE(item.findProperty("Depth")->value, QString("30"));
    QCOMPARE(item.findProperty("Depth")->unit, QString("in"));
    QCOMPARE(item.findProperty("Crew")->value, QString("b"));
    QCOMPARE(item.findProperty("Crew")->choices, crew.choices);
    QVERIFY(!PDFTakeoffItemLibrary::updateItemFromTable(item, tableLibrary.items.front(), info.items.front(), true, &notes));

    item = originalItem;
    QVERIFY(PDFTakeoffItemLibrary::updateItemFromTable(item, tableLibrary.items.front(), info.items.front(), false, &notes));
    QCOMPARE(item.kind, PDFTakeoffItemKind::Area);

    item = originalItem;
    notes.clear();
    tableLibrary = PDFTakeoffItemLibrary::fromTable({ { "Name", "Crew" }, { "Trench", "C" } }, nullptr, nullptr, nullptr, &info);
    QVERIFY(!PDFTakeoffItemLibrary::updateItemFromTable(item, tableLibrary.items.front(), info.items.front(), false, &notes));
    QCOMPARE(item, originalItem);
    QCOMPARE(notes.size(), qsizetype(1));
    QVERIFY2(notes.front().contains("Trench") && notes.front().contains("pick list"), qPrintable(notes.front()));
}

void TakeoffItemsTest::tableImportExportFiles()
{
    QTemporaryDir directory;
    const QString estimateFileName = directory.filePath("estimate-library.json");
    QVERIFY(PDFEstimateLibrary::save(PDFEstimateLibrary::createExample(), estimateFileName));
    pdfviewer::PDFTakeoffItemsWidget widget(nullptr, nullptr, directory.filePath("takeoff-items.json"), estimateFileName);

    PDFTakeoffItemLibrary library;
    PDFTakeoffItem trench = createItem("Trench", PDFTakeoffItemKind::Length);
    trench.folder = "Site";
    trench.properties.push_back({ "Depth", "=12 * 2", "in" });
    trench.properties.push_back({ "Part", "007", "" });
    trench.properties.push_back({ "Code", "2E1", "" });
    trench.properties.push_back({ "Width", "12.5", "in" });
    library.items.push_back(trench);
    library.items.push_back(createItem("Pole, 20 ft", PDFTakeoffItemKind::Count));
    widget.setLibrary(library);

    for (const QString suffix : { QString("xlsx"), QString("csv") })
    {
        const QString fileName = directory.filePath("items." + suffix);
        QString message;
        QVERIFY(widget.exportLibraryFile(fileName, &message));

        // Imported into an empty library twice: the items are not duplicated
        widget.setLibrary(PDFTakeoffItemLibrary());
        QVERIFY2(widget.importLibraryFile(fileName, &message), qPrintable(message));
        QVERIFY2(widget.importLibraryFile(fileName, &message), qPrintable(message));
        QCOMPARE(widget.getLibrary().items.size(), size_t(2));
        const PDFTakeoffItem* item = widget.getLibrary().findItemByName("Trench");
        QVERIFY(item);
        QCOMPARE(item->kind, PDFTakeoffItemKind::Length);
        QCOMPARE(item->folder, QString("Site"));
        QCOMPARE(item->findProperty("Depth")->value, QString("=12 * 2"));
        QCOMPARE(item->findProperty("Part")->value, QString("007"));
        QCOMPARE(item->findProperty("Code")->value, QString("2E1"));
        QCOMPARE(item->findProperty("Width")->value, QString("12.5"));
        QVERIFY(widget.getLibrary().findItemByName("Pole, 20 ft"));
        widget.setLibrary(library);
    }

    // Imported into the library of the items: the items of the same folder and name are updated
    {
        std::vector<QStringList> table = library.toTable(nullptr);
        const qsizetype depthColumn = table.front().indexOf("Depth (in)");
        QVERIFY(depthColumn > 0);
        table[2][depthColumn] = "30";   // Trench in the folder Site is after the item without a folder
        QCOMPARE(table[2][1], QString("Trench"));
        const QString fileName = directory.filePath("edited.csv");
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(PDFMarkupsList::createCsv(table).toUtf8());
        file.close();

        QString message;
        QVERIFY2(widget.importLibraryFile(fileName, &message), qPrintable(message));
        QCOMPARE(widget.getLibrary().items.size(), size_t(2));
        QCOMPARE(widget.getLibrary().findItem(trench.id)->findProperty("Depth")->value, QString("30"));
        QVERIFY(message.contains("1 takeoff items updated"));
    }

    // A short list of names and depths changes only the depths: kind, color, marker and assembly of the items stay
    {
        PDFTakeoffItemLibrary styledLibrary;
        PDFTakeoffItem duct = createItem("Ductbank", PDFTakeoffItemKind::Length);
        duct.color = QColor(0, 128, 0);
        duct.assemblyId = "own-assembly";
        duct.run = true;
        duct.properties.push_back({ "Depth", "24", "in" });
        PDFTakeoffItem base = createItem("Base", PDFTakeoffItemKind::Count);
        base.shape = PDFTakeoffMarkerShape::Square;
        base.markerSize = 20.0;
        styledLibrary.items = { duct, base };
        widget.setLibrary(styledLibrary);

        const QString fileName = directory.filePath("depths.csv");
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("Name,Depth (in)\nDuctbank,36\nBase,60\n");
        file.close();

        QString message;
        QVERIFY2(widget.importLibraryFile(fileName, &message), qPrintable(message));
        styledLibrary.items[0].properties[0].value = "36";
        styledLibrary.items[1].properties.push_back({ "Depth", "60", "in" });
        const PDFTakeoffItemLibrary imported = widget.getLibrary();
        QCOMPARE(imported.items.size(), size_t(2));
        for (const PDFTakeoffItem& item : styledLibrary.items)
        {
            const PDFTakeoffItem* other = imported.findItem(item.id);
            QVERIFY(other);
            QCOMPARE(other->kind, item.kind);
            QCOMPARE(other->color, item.color);
            QCOMPARE(other->shape, item.shape);
            QCOMPARE(other->markerSize, item.markerSize);
            QCOMPARE(other->run, item.run);
            QCOMPARE(other->properties, item.properties);
        }
        QCOMPARE(imported.findItem(duct.id)->assemblyId, duct.assemblyId);
        widget.setLibrary(library);
    }

    auto writeFile = [&directory](const QString& name, const QByteArray& data)
    {
        const QString writtenFileName = directory.filePath(name);
        QFile file(writtenFileName);
        if (!file.open(QFile::WriteOnly | QFile::Truncate) || file.write(data) != data.size())
        {
            return QString();
        }
        return writtenFileName;
    };

    // A table without the columns of the kind and of the marker keeps them
    {
        PDFTakeoffItemLibrary styledLibrary = library;
        PDFTakeoffItem& pole = styledLibrary.items.back();
        pole.shape = PDFTakeoffMarkerShape::Square;
        pole.markerSize = 20.0;
        pole.description = "Steel pole";
        styledLibrary.items.front().description = "Trench of the feeders";
        styledLibrary.items.front().lineWidth = 3.0;
        widget.setLibrary(styledLibrary);

        QString message;
        QVERIFY2(widget.importLibraryFile(writeFile("depths.csv", "Folder,Name,Depth (in),Crew\nSite,Trench,30,\n,\"Pole, 20 ft\",,B\n"), &message), qPrintable(message));
        QVERIFY2(message.contains("2 takeoff items updated"), qPrintable(message));
        QCOMPARE(widget.getLibrary().items.size(), size_t(2));
        const PDFTakeoffItem* updatedTrench = widget.getLibrary().findItem(trench.id);
        QCOMPARE(updatedTrench->kind, PDFTakeoffItemKind::Length);
        QCOMPARE(updatedTrench->lineWidth, 3.0);
        QCOMPARE(updatedTrench->description, QString("Trench of the feeders"));
        QCOMPARE(updatedTrench->findProperty("Depth")->value, QString("30"));
        QCOMPARE(updatedTrench->findProperty("Depth")->unit, QString("in"));
        const PDFTakeoffItem* updatedPole = widget.getLibrary().findItemByName("Pole, 20 ft");
        QCOMPARE(updatedPole->kind, PDFTakeoffItemKind::Count);
        QCOMPARE(updatedPole->shape, PDFTakeoffMarkerShape::Square);
        QCOMPARE(updatedPole->markerSize, 20.0);
        QCOMPARE(updatedPole->description, QString("Steel pole"));
        QCOMPARE(updatedPole->findProperty("Crew")->value, QString("B"));

        // An unknown unit keeps the kind too, a column without a unit keeps the unit of the property
        QVERIFY2(widget.importLibraryFile(writeFile("units.csv", "Folder,Name,Unit,Depth\nSite,Trench,TON,36\n"), &message), qPrintable(message));
        updatedTrench = widget.getLibrary().findItem(trench.id);
        QCOMPARE(updatedTrench->kind, PDFTakeoffItemKind::Length);
        QCOMPARE(updatedTrench->findProperty("Depth")->value, QString("36"));
        QCOMPARE(updatedTrench->findProperty("Depth")->unit, QString("in"));

        // The kind of the table is taken
        QVERIFY2(widget.importLibraryFile(writeFile("kinds.csv", "Folder,Name,Unit\nSite,Trench,SF\n"), &message), qPrintable(message));
        QCOMPARE(widget.getLibrary().findItem(trench.id)->kind, PDFTakeoffItemKind::Area);
        widget.setLibrary(library);
    }

    // A cell cleared in the table clears the value of the item
    {
        PDFTakeoffItemLibrary slopedLibrary = library;
        PDFTakeoffItem& ramp = slopedLibrary.items.front();
        ramp.description = "Ramp of the dock";
        ramp.properties.push_back({ "Slope", "8%", QString() });
        widget.setLibrary(slopedLibrary);

        std::vector<QStringList> table = slopedLibrary.toTable(nullptr);
        const qsizetype slopeColumn = table.front().indexOf("Slope");
        const qsizetype descriptionColumn = table.front().indexOf("Description");
        QVERIFY(slopeColumn > 0);
        QCOMPARE(table[2][slopeColumn], QString("8%"));
        table[2][slopeColumn].clear();
        table[2][descriptionColumn].clear();

        QString message;
        QVERIFY2(widget.importLibraryFile(writeFile("cleared.csv", PDFMarkupsList::createCsv(table).toUtf8()), &message), qPrintable(message));
        QVERIFY2(message.contains("1 takeoff items updated"), qPrintable(message));
        const PDFTakeoffItem* updatedRamp = widget.getLibrary().findItem(trench.id);
        QVERIFY(updatedRamp->description.isEmpty());
        QVERIFY(!updatedRamp->findProperty("Slope") || updatedRamp->findProperty("Slope")->value.isEmpty());
        QCOMPARE(updatedRamp->findProperty("Depth")->value, QString("=12 * 2"));
        widget.setLibrary(library);
    }

    // A slope typed into Excel as a percent is a number with a percent format
    {
        using Cell = PDFXlsxWorkbook::Cell;
        PDFXlsxWorkbook workbook;
        workbook.addSheet("Items", { { Cell::createText("Folder"), Cell::createText("Name"), Cell::createText("Slope"), Cell::createText("Waste") },
                                     { Cell::createText("Site"), Cell::createText("Trench"), Cell::createNumber(0.08, PDFXlsxWorkbook::StylePercent), Cell::createNumber(0.1, PDFXlsxWorkbook::StylePercent) } }, { }, 1);
        const QString workbookFileName = directory.filePath("percent.xlsx");
        QString message;
        QVERIFY2(workbook.writeFile(workbookFileName, false, &message), qPrintable(message));
        QVERIFY2(widget.importLibraryFile(workbookFileName, &message), qPrintable(message));
        const PDFTakeoffItem* updatedTrench = widget.getLibrary().findItem(trench.id);
        QVERIFY(updatedTrench->findProperty("Slope"));
        QCOMPARE(updatedTrench->findProperty("Slope")->value, QString("8%"));
        // Other numbers stay as they are stored, formulas use them
        QCOMPARE(updatedTrench->findProperty("Waste")->value, QString("0.1"));
        widget.setLibrary(library);

        // A slope, which can't be one, is reported and not imported
        QVERIFY2(widget.importLibraryFile(writeFile("slopes.csv", "Folder,Name,Slope\nSite,Trench,46185\n"), &message), qPrintable(message));
        QVERIFY(!widget.getLibrary().findItem(trench.id)->findProperty("Slope"));
        QVERIFY2(message.contains("46185"), qPrintable(message));
        QVERIFY2(widget.importLibraryFile(writeFile("slopes.csv", "Folder,Name,Slope\nSite,Trench,steep\n"), &message), qPrintable(message));
        QVERIFY(!widget.getLibrary().findItem(trench.id)->findProperty("Slope"));
        QVERIFY2(message.contains("steep"), qPrintable(message));
        widget.setLibrary(library);
    }

    // A file without takeoff items
    const QString fileName = directory.filePath("prices.csv");
    {
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write("Price,Qty\n1,2\n");
    }
    QString message;
    QVERIFY(!widget.importLibraryFile(fileName, &message));
    QVERIFY(!message.isEmpty());
}

QTEST_MAIN(TakeoffItemsTest)

#include "tst_takeoffitemstest.moc"
