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
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryDir>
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

    // The count marker is a fixture of the item now, the other marker stays A1
    PDFDocumentDataLoaderDecorator loader(&document);
    const PDFDictionary* countDictionary = document.getDictionaryFromObject(document.getObjectByReference(test.count));
    QCOMPARE(loader.readTextStringFromDictionary(countDictionary, "PDF4QT_FixtureType", QString()), QString("SL1"));
    QCOMPARE(findItem(markups, test.count)->getLabel(), QString("SL1"));
    QCOMPARE(findItem(markups, test.count2)->getLabel(), QString("A1"));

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
    QCOMPARE(loader.readTextStringFromDictionary(countDictionary, "PDF4QT_FixtureType", QString()), QString("SL1"));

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
    widget->setLibrary(library);
    QCOMPARE(PDFTakeoffItemLibrary::load(), library);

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

        // Area item switches the tool, the length item is no longer active
        QAction* areaAction = findPluginAction("dimensiontool_AreaAction");
        QVERIFY(areaAction);
        QVERIFY(widget->activateItem(paving.id));
        QVERIFY(areaAction->isChecked());
        QVERIFY(!polylineAction->isChecked());
        QCOMPARE(widget->getActiveItem()->id, paving.id);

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
    QAction* undoAction = window.findChild<QAction*>("actionUndo");
    QVERIFY(undoAction && undoAction->isEnabled());
    undoAction->trigger();
    QCOMPARE(getSubject(*controller->getDocument(), test.length), QString("Conduit"));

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

QTEST_MAIN(TakeoffItemsTest)

#include "tst_takeoffitemstest.moc"
