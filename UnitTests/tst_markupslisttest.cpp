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

#include "pdfmarkupslist.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfcompiler.h"
#include "pdfcms.h"
#include "pdfprogress.h"
#include "pdfutils.h"
#include "pdfmarkupslistwidget.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfdocxexporter.h"
#include "pdfxlsxwriter.h"

#include <QtTest>
#include <QAction>
#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QLineEdit>
#include <QTableView>
#include <QLabel>
#include <QToolButton>
#include <QListWidget>
#include <QTemporaryDir>
#include <QItemSelectionModel>
#include <QXmlStreamReader>

using namespace pdf;

/// Tests of the markups list (PDFMarkupsList, PDFMarkupsListWidget)
class MarkupsListTest : public QObject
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
    void collectsMarkupsOfAllPages();
    void measurementsAndCounts();
    void circlesArcsAndCutouts();
    void repliesAndStatus();
    void statusIsWrittenAndRead();
    void statusRepliesAreNotListedAsComments();
    void summary();
    void chainedReviewStates();
    void takeoffWorkbookKeepsLabelsByCase();
    void csvExport();
    void pdfReport();
    void widgetFilters();
    void widgetSetsStatus();
    void widgetSelectionIsSynchronized();
    void widgetEstimate();
    void takeoffWorkbook();
    void takeoffWorkbookNamesOfUnscaledSheets();
    void takeoffWorkbookSimilarLabels();
    void takeoffWorkbookUpdatesExistingWorkbook();
    void takeoffWorkbookUpdateErrors();
    void takeoffWorkbookKeepsSheetsOfUser();
    void takeoffWorkbookFindsSheetsOfOlderVersion();
    void takeoffWorkbookNamespaces();
    void widgetExportsTakeoffWorkbook();
    void selectTableOnRotatedPages();

private:
    /// Cell of a read workbook
    struct XlsxCell
    {
        QString value;      ///< Text or the (cached) value
        QString formula;
        int style = 0;
    };

    using XlsxSheet = std::map<QString, XlsxCell>;

    /// Reads the sheets of a workbook (name of the sheet -> cells), the order of
    /// the sheets is returned in \p sheetNames
    static std::map<QString, XlsxSheet> readWorkbook(const QByteArray& data, QStringList* sheetNames = nullptr);

    /// Returns a file of the ZIP archive
    static QByteArray getZipFile(const QByteArray& archive, const QString& name);

    /// Returns the archive with the text of a file replaced
    static QByteArray replaceInZipFile(const QByteArray& archive, const QString& name, const QByteArray& before, const QByteArray& after);

    /// Takeoff of two sheets with a named cell, formulas of the summary refer to the sheets
    static PDFXlsxWorkbook createSmallTakeoff(double count);

    /// Finds the row of the sheet with the text in the column A, returns the row number (1 based) or 0
    static int findRow(const XlsxSheet& sheet, const QString& text, const QString& secondColumnText = QString());

    /// Test document: two pages with labels, various markups
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference note;
        PDFObjectReference cloud;
        PDFObjectReference length;
        PDFObjectReference area;
        PDFObjectReference countA1;
        PDFObjectReference countA1second;
        PDFObjectReference countB2;
        PDFObjectReference arrow;
        PDFObjectReference link;
    };

    static TestDocument createTestDocument();

    /// Merges a single entry into the dictionary of the object
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);

    /// Measure dictionary with a scale, one unit of the user space is \p factor feet
    static PDFObject createMeasure(PDFReal factor);

    /// Adds a reply to the annotation
    static PDFObjectReference addReply(PDFDocumentBuilder& builder, PDFObjectReference page, PDFObjectReference annotation, const QString& author, const QString& text);

    /// Finds the item of the annotation
    static const PDFMarkupsListItem* findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation);

    /// Writes the document and reads it back
    static PDFDocument writeAndRead(const PDFDocument& document);

    QTemporaryDir m_temporaryDirectory;
};

void MarkupsListTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("MarkupsList");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
}

void MarkupsListTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject MarkupsListTest::createMeasure(PDFReal factor)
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

PDFObjectReference MarkupsListTest::addReply(PDFDocumentBuilder& builder, PDFObjectReference page, PDFObjectReference annotation, const QString& author, const QString& text)
{
    const PDFObjectReference reply = builder.createAnnotationText(page, QRectF(10, 10, 10, 10), TextAnnotationIcon::Comment, author, QString(), text, false);
    setEntry(builder, reply, "IRT", PDFObject::createReference(annotation));
    return reply;
}

const PDFMarkupsListItem* MarkupsListTest::findItem(const PDFMarkupsListItems& items, PDFObjectReference annotation)
{
    auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
    return it != items.cend() ? &*it : nullptr;
}

PDFDocument MarkupsListTest::writeAndRead(const PDFDocument& document)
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

MarkupsListTest::TestDocument MarkupsListTest::createTestDocument()
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));

    // Page labels: sheet numbers
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();
    factory << PDFInteger(0);
    factory.beginDictionary();
    factory.beginDictionaryItem("P");
    factory << QString("LT-1");
    factory.endDictionaryItem();
    factory.endDictionary();
    factory << PDFInteger(1);
    factory.beginDictionary();
    factory.beginDictionaryItem("P");
    factory << QString("LT-2");
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObjectReference pageLabels = builder.addObject(factory.takeObject());
    setEntry(builder, builder.getCatalogReference(), "PageLabels", PDFObject::createReference(pageLabels));

    result.note = builder.createAnnotationText(result.page1, QRectF(100, 100, 20, 20), TextAnnotationIcon::Comment, "Alice", "Question", "Is this pole height correct?", false);

    result.cloud = builder.createAnnotationSquare(result.page1, QRectF(200, 200, 100, 60), 1.0, QColor(), Qt::red, "Bob", "Revision", "Move the pole 5 ft north");
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << WrapName("C");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("I");
    factory << 1.0;
    factory.endDictionaryItem();
    factory.endDictionary();
    setEntry(builder, result.cloud, "BE", factory.takeObject());

    // Length: polyline of 72 + 36 + 18 = 126 pt, one point is 1/72 ft (1.75 ft). Polyline
    // with three points would be an angle.
    result.length = builder.createAnnotationPolygon(result.page1, QPolygonF({ QPointF(300, 300), QPointF(372, 300), QPointF(372, 336), QPointF(390, 336) }), 1.0, QColor(), Qt::blue, "Alice", "Conduit", "1.75 ft");
    setEntry(builder, result.length, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.length, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.length, "Measure", createMeasure(1.0 / 72.0));

    // Area: square 72 x 72 pt = 1 sq ft
    result.area = builder.createAnnotationPolygon(result.page2, QPolygonF({ QPointF(100, 100), QPointF(172, 100), QPointF(172, 172), QPointF(100, 172) }), 1.0, QColor(), Qt::green, "Alice", "Parking", "A = 1 sq ft");
    setEntry(builder, result.area, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, result.area, "Measure", createMeasure(1.0 / 72.0));

    // Counted fixtures
    auto createCount = [&](PDFObjectReference page, QRectF rect, const QString& type)
    {
        const PDFObjectReference marker = builder.createAnnotationCircle(page, rect, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
        PDFObjectFactory typeFactory;
        typeFactory << type;
        setEntry(builder, marker, "PDF4QT_FixtureType", typeFactory.takeObject());
        return marker;
    };
    result.countA1 = createCount(result.page1, QRectF(400, 400, 10, 10), "A1");
    result.countA1second = createCount(result.page2, QRectF(400, 400, 10, 10), "A1");
    result.countB2 = createCount(result.page2, QRectF(450, 400, 10, 10), "B2");

    result.arrow = builder.createAnnotationLine(result.page2, QRectF(0, 0, 792, 612), QPointF(50, 50), QPointF(150, 150), 1.0, QColor(), Qt::red, "Bob", QString(), "=SUM(A1:A2)", AnnotationLineEnding::None, AnnotationLineEnding::OpenArrow);

    // Not a markup
    result.link = builder.createAnnotationLink(result.page2, QRectF(10, 10, 50, 20), QString("https://example.com"), LinkHighlightMode::Invert);

    result.document = builder.build();
    return result;
}

void MarkupsListTest::collectsMarkupsOfAllPages()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    // Link is not a markup
    QCOMPARE(items.size(), size_t(8));
    QVERIFY(!findItem(items, test.link));

    // Ordered by the pages
    QCOMPARE(items.front().annotation, test.note);
    QCOMPARE(items.front().pageIndex, PDFInteger(0));
    QCOMPARE(items.back().pageIndex, PDFInteger(1));

    const PDFMarkupsListItem* note = findItem(items, test.note);
    QVERIFY(note);
    QCOMPARE(note->kind, PDFMarkupKind::Note);
    QCOMPARE(note->sheet, QString("LT-1"));
    QCOMPARE(note->subject, QString("Question"));
    QCOMPARE(note->contents, QString("Is this pole height correct?"));
    QCOMPARE(note->author, QString("Alice"));
    QCOMPARE(note->status, PDFMarkupStatus::Open);
    QVERIFY(note->modified.isValid());

    const PDFMarkupsListItem* cloud = findItem(items, test.cloud);
    QVERIFY(cloud);
    QCOMPARE(cloud->kind, PDFMarkupKind::Cloud);
    QCOMPARE(cloud->color, QColor(Qt::red));

    const PDFMarkupsListItem* arrow = findItem(items, test.arrow);
    QVERIFY(arrow);
    QCOMPARE(arrow->kind, PDFMarkupKind::Arrow);
    QCOMPARE(arrow->sheet, QString("LT-2"));
    QCOMPARE(arrow->getLabel(), PDFMarkupsList::getKindName(PDFMarkupKind::Arrow));

    QVERIFY(PDFMarkupsList::collect(nullptr).empty());
    QCOMPARE(PDFMarkupsList::getSheetNames(&test.document), QStringList({ "LT-1", "LT-2" }));

    // Invisible text of the drawing written by AutoCAD (SHX fonts) is not a markup
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference page = test.document.getCatalog()->getPage(0)->getPageReference();
    const PDFObjectReference drawingText = builder.createAnnotationSquare(page, QRectF(300, 300, 40, 10), 0.0, QColor(), QColor(), "AutoCAD SHX Text", QString(), "BACK OF BOX");
    const PDFDocument document = builder.build();
    const PDFMarkupsListItems itemsOfDrawing = PDFMarkupsList::collect(&document);
    QCOMPARE(itemsOfDrawing.size(), size_t(8));
    QVERIFY(!findItem(itemsOfDrawing, drawingText));
}

void MarkupsListTest::measurementsAndCounts()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    const PDFMarkupsListItem* length = findItem(items, test.length);
    QVERIFY(length);
    QCOMPARE(length->kind, PDFMarkupKind::Length);
    QVERIFY(length->hasLength());
    QVERIFY(!length->hasArea());
    QVERIFY(qAbs(length->length - 1.75) < 1e-9);
    QCOMPARE(length->lengthUnit, QString("ft"));
    QCOMPARE(PDFMarkupsList::getMeasurementText(*length), QString("1.75 ft"));

    const PDFMarkupsListItem* area = findItem(items, test.area);
    QVERIFY(area);
    QCOMPARE(area->kind, PDFMarkupKind::Area);
    QVERIFY(qAbs(area->area - 1.0) < 1e-9);
    QVERIFY(qAbs(area->length - 4.0) < 1e-9);
    QCOMPARE(area->areaUnit, QString("sq ft"));
    QCOMPARE(PDFMarkupsList::getMeasurementText(*area), QString("A = 1 sq ft, P = 4 ft"));
    QCOMPARE(area->scale, QString("1 in = 1 ft"));
    QCOMPARE(length->scale, QString("1 in = 1 ft"));

    // Fixture type replaces the subject of a count marker
    const PDFMarkupsListItem* count = findItem(items, test.countB2);
    QVERIFY(count);
    QCOMPARE(count->kind, PDFMarkupKind::Count);
    QCOMPARE(count->subject, QString("B2"));
    QVERIFY(!count->hasLength());
    QVERIFY(PDFMarkupsList::getMeasurementText(*count).isEmpty());
    QVERIFY(count->scale.isEmpty());
}

void MarkupsListTest::circlesArcsAndCutouts()
{
    auto pathObject = [](const QPainterPath& path)
    {
        PDFObjectFactory factory;
        factory.beginArray();
        for (int i = 0; i < path.elementCount(); ++i)
        {
            const QPainterPath::Element element = path.elementAt(i);
            if (element.isCurveTo())
            {
                factory << std::vector<PDFReal>{ element.x, element.y, path.elementAt(i + 1).x, path.elementAt(i + 1).y, path.elementAt(i + 2).x, path.elementAt(i + 2).y };
                i += 2;
            }
            else
            {
                factory << std::vector<PDFReal>{ element.x, element.y };
            }
        }
        factory.endArray();
        return factory.takeObject();
    };

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    const QPolygonF square({ QPointF(100, 100), QPointF(244, 100), QPointF(244, 244), QPointF(100, 244) });

    // Circle of the radius 72 pt = 1 ft, made of curves (the vertices are only a fallback)
    QPainterPath circlePath = PDFGeometryUtils::createArcPath(QPointF(300, 300), 72.0, 0.0, 2.0 * M_PI);
    circlePath.closeSubpath();
    const PDFObjectReference circle = builder.createAnnotationPolygon(page, square, 1.0, QColor(), Qt::blue, "Alice", "Circle", "R = 1 ft");
    setEntry(builder, circle, "IT", PDFObject::createName("PolygonDimension"));
    setEntry(builder, circle, "Path", pathObject(circlePath));
    setEntry(builder, circle, "Measure", createMeasure(1.0 / 72.0));

    // Quarter arc of the radius 1 ft
    const PDFObjectReference arc = builder.createAnnotationPolyline(page, square, 1.0, QColor(), Qt::blue, "Alice", "Arc Length", "L = 1.57 ft",
                                                                    AnnotationLineEnding::None, AnnotationLineEnding::None);
    setEntry(builder, arc, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, arc, "Path", pathObject(PDFGeometryUtils::createArcPath(QPointF(300, 300), 72.0, 0.0, M_PI_2)));
    setEntry(builder, arc, "Measure", createMeasure(1.0 / 72.0));

    // Two areas 2 x 2 ft with a cutout 1 x 1 ft (3 sq ft each, perimeter 8 + 4 ft)
    std::vector<PDFObjectReference> parking;
    for (int i = 0; i < 2; ++i)
    {
        const PDFObjectReference area = builder.createAnnotationPolygon(page, square, 1.0, QColor(), Qt::green, "Alice", "Paving", "A = 3 sq ft");
        setEntry(builder, area, "IT", PDFObject::createName("PolygonDimension"));
        setEntry(builder, area, "Measure", createMeasure(1.0 / 72.0));
        PDFObjectFactory cutouts;
        cutouts.beginArray();
        cutouts << std::vector<PDFReal>{ 136, 136, 208, 136, 208, 208, 136, 208 };
        cutouts.endArray();
        setEntry(builder, area, PDFPolygonalGeometryAnnotation::CUTOUTS_KEY, cutouts.takeObject());
        parking.push_back(area);
    }
    const PDFDocument document = builder.build();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);

    const PDFMarkupsListItem* circleItem = findItem(items, circle);
    QVERIFY(circleItem);
    QCOMPARE(circleItem->kind, PDFMarkupKind::Area);
    QVERIFY(qAbs(circleItem->area - M_PI) < 1e-6);
    QVERIFY(qAbs(circleItem->length - 2.0 * M_PI) < 1e-6);

    const PDFMarkupsListItem* arcItem = findItem(items, arc);
    QVERIFY(arcItem);
    QCOMPARE(arcItem->kind, PDFMarkupKind::Length);
    QVERIFY(!arcItem->hasArea());
    QVERIFY(qAbs(arcItem->length - M_PI_2) < 1e-6);

    const PDFMarkupsListItem* pavingItem = findItem(items, parking.front());
    QVERIFY(pavingItem);
    QCOMPARE(pavingItem->kind, PDFMarkupKind::Area);
    QVERIFY(qAbs(pavingItem->area - 3.0) < 1e-9);
    QVERIFY(qAbs(pavingItem->length - 12.0) < 1e-9);

    // Takeoff summary sums the areas without the cutouts
    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    auto findSummary = [&summary](const QString& label) -> const PDFMarkupsSummaryItem*
    {
        auto it = std::find_if(summary.cbegin(), summary.cend(), [&label](const PDFMarkupsSummaryItem& item) { return item.label == label; });
        return it != summary.cend() ? &*it : nullptr;
    };

    const PDFMarkupsSummaryItem* pavingSummary = findSummary("Paving");
    QVERIFY(pavingSummary);
    QCOMPARE(pavingSummary->count, 2);
    QVERIFY(qAbs(pavingSummary->area - 6.0) < 1e-9);
    QCOMPARE(pavingSummary->areaUnit, QString("sq ft"));

    const PDFMarkupsSummaryItem* circleSummary = findSummary("Circle");
    QVERIFY(circleSummary);
    QVERIFY(qAbs(circleSummary->area - M_PI) < 1e-6);

    const PDFMarkupsSummaryItem* arcSummary = findSummary("Arc Length");
    QVERIFY(arcSummary);
    QCOMPARE(arcSummary->kind, PDFMarkupKind::Length);
    QVERIFY(qAbs(arcSummary->length - M_PI_2) < 1e-6);
}

void MarkupsListTest::repliesAndStatus()
{
    TestDocument test = createTestDocument();

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference reply = addReply(builder, test.page1, test.cloud, "Carol", "Agreed, moving it.");
    addReply(builder, test.page1, reply, "Bob", "Thanks");

    // Status set twice, the latest wins
    QVERIFY(PDFMarkupsList::setStatus(&builder, test.cloud, PDFMarkupStatus::Accepted, "Carol").isValid());
    PDFObjectReference done = PDFMarkupsList::setStatus(&builder, test.cloud, PDFMarkupStatus::Done, "Dave");
    QVERIFY(done.isValid());

    // Dates of the replies are equal (same second) - the order in the page decides
    const PDFDocument document = builder.build();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);

    // Replies and states are not listed
    QCOMPARE(items.size(), size_t(8));

    const PDFMarkupsListItem* cloud = findItem(items, test.cloud);
    QVERIFY(cloud);
    QCOMPARE(cloud->status, PDFMarkupStatus::Done);
    QCOMPARE(cloud->statusAuthor, QString("Dave"));
    QCOMPARE(cloud->replyCount, 2);
    QCOMPARE(cloud->replies, QStringList({ "Carol: Agreed, moving it.", "Bob: Thanks" }));

    // State reply is a hidden text annotation of the review model
    const PDFAnnotationPtr state = PDFAnnotation::parse(&document.getStorage(), done);
    const PDFTextAnnotation* textAnnotation = dynamic_cast<const PDFTextAnnotation*>(state.data());
    QVERIFY(textAnnotation);
    QCOMPARE(textAnnotation->getState(), QString("Completed"));
    QCOMPARE(textAnnotation->getStateModel(), QString("Review"));
    QCOMPARE(textAnnotation->getInReplyTo(), test.cloud);
    QVERIFY(textAnnotation->getFlags().testFlag(PDFAnnotation::Hidden));

    // Invalid annotation
    PDFDocumentBuilder invalidBuilder(&document);
    QVERIFY(!PDFMarkupsList::setStatus(&invalidBuilder, PDFObjectReference(9999, 0), PDFMarkupStatus::Done, "Dave").isValid());

    // Status names round trip
    for (int i = 0; i < int(PDFMarkupStatus::LastStatus); ++i)
    {
        const PDFMarkupStatus status = PDFMarkupStatus(i);
        QCOMPARE(PDFMarkupsList::getStatusFromState(QString::fromLatin1(PDFMarkupsList::getStateName(status))), status);
        QVERIFY(!PDFMarkupsList::getStatusName(status).isEmpty());
    }
    QCOMPARE(PDFMarkupsList::getStatusFromState("Marked"), PDFMarkupStatus::Open);
}

void MarkupsListTest::statusIsWrittenAndRead()
{
    TestDocument test = createTestDocument();

    PDFDocumentBuilder builder(&test.document);
    PDFMarkupsList::setStatus(&builder, test.length, PDFMarkupStatus::Rejected, "Erin");
    PDFMarkupsList::setStatus(&builder, test.countA1second, PDFMarkupStatus::Accepted, "Erin");

    const PDFDocument document = writeAndRead(builder.build());
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(items.size(), size_t(8));

    // References are kept by the writer
    const PDFMarkupsListItem* length = findItem(items, test.length);
    QVERIFY(length);
    QCOMPARE(length->status, PDFMarkupStatus::Rejected);
    QCOMPARE(length->statusAuthor, QString("Erin"));
    QVERIFY(length->statusDate.isValid());

    const PDFMarkupsListItem* count = findItem(items, test.countA1second);
    QVERIFY(count);
    QCOMPARE(count->status, PDFMarkupStatus::Accepted);
    QCOMPARE(count->pageIndex, PDFInteger(1));
}

void MarkupsListTest::statusRepliesAreNotListedAsComments()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference state = PDFMarkupsList::setStatus(&builder, test.note, PDFMarkupStatus::Accepted, "Frank");
    const PDFDocument document = builder.build();

    // The state is a reply in the thread of the note (deleted, copied and moved with it)
    const std::vector<PDFObjectReference> replies = PDFAnnotationManipulator::getReplies(&document.getStorage(), test.page1, test.note);
    QVERIFY(std::find(replies.cbegin(), replies.cend(), state) != replies.cend());

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    const PDFMarkupsListItem* note = findItem(items, test.note);
    QVERIFY(note);
    QCOMPARE(note->replyCount, 0);
    QCOMPARE(note->status, PDFMarkupStatus::Accepted);
}

void MarkupsListTest::chainedReviewStates()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);

    // Acrobat writes the next state of a reviewer as a reply to the earlier one
    const PDFObjectReference accepted = PDFMarkupsList::setStatus(&builder, test.cloud, PDFMarkupStatus::Accepted, "Carol");
    const PDFObjectReference done = PDFMarkupsList::setStatus(&builder, test.cloud, PDFMarkupStatus::Done, "Carol");
    setEntry(builder, done, "IRT", PDFObject::createReference(accepted));

    // A state of a comment is not a state of the markup
    const PDFObjectReference reply = addReply(builder, test.page1, test.note, "Bob", "See the note");
    const PDFObjectReference replyState = PDFMarkupsList::setStatus(&builder, test.note, PDFMarkupStatus::Rejected, "Bob");
    setEntry(builder, replyState, "IRT", PDFObject::createReference(reply));

    const PDFDocument document = builder.build();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QCOMPARE(findItem(items, test.cloud)->status, PDFMarkupStatus::Done);
    QCOMPARE(findItem(items, test.note)->status, PDFMarkupStatus::Open);
}

void MarkupsListTest::takeoffWorkbookKeepsLabelsByCase()
{
    // The formulas of Excel ignore the case, but "a1" and "A1" are two rows of the takeoff
    // summary, so the workbook has the same rows, each of them with its own count
    TestDocument test = createTestDocument();
    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    PDFMarkupsListItem lowerCase = *findItem(items, test.countA1);
    lowerCase.subject = lowerCase.subject.toLower();
    items.push_back(lowerCase);

    const std::map<QString, XlsxSheet> sheets = readWorkbook(PDFMarkupsList::createTakeoffWorkbook(items, "Plan").create());
    QStringList labels;
    for (const auto& [cell, content] : sheets.at("Takeoff Summary"))
    {
        if (cell.startsWith('A') && content.value.compare("A1", Qt::CaseInsensitive) == 0)
        {
            labels << content.value;
        }
    }
    labels.sort();
    QStringList summaryLabels;
    for (const PDFMarkupsSummaryItem& item : PDFMarkupsList::summarize(items))
    {
        if (item.label.compare("A1", Qt::CaseInsensitive) == 0)
        {
            summaryLabels << item.label;
        }
    }
    summaryLabels.sort();
    QCOMPARE(labels, QStringList({ "A1", "a1" }));
    QCOMPARE(labels, summaryLabels);
}

void MarkupsListTest::summary()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    PDFMarkupsList::setStatus(&builder, test.countA1, PDFMarkupStatus::Done, "Gina");
    const PDFDocument document = builder.build();

    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(PDFMarkupsList::collect(&document));

    // Counts first (A1, B2), then lengths, areas and the other markups
    QVERIFY(summary.size() >= 6);
    QCOMPARE(summary[0].label, QString("A1"));
    QCOMPARE(summary[0].kind, PDFMarkupKind::Count);
    QCOMPARE(summary[0].count, 2);
    QCOMPARE(summary[0].statusCounts[size_t(PDFMarkupStatus::Done)], 1);
    QCOMPARE(summary[0].statusCounts[size_t(PDFMarkupStatus::Open)], 1);
    QCOMPARE(summary[1].label, QString("B2"));
    QCOMPARE(summary[1].count, 1);

    QCOMPARE(summary[2].label, QString("Conduit"));
    QCOMPARE(summary[2].kind, PDFMarkupKind::Length);
    QVERIFY(summary[2].hasLength);
    QVERIFY(qAbs(summary[2].length - 1.75) < 1e-9);
    QCOMPARE(summary[2].lengthUnit, QString("ft"));

    QCOMPARE(summary[3].label, QString("Parking"));
    QCOMPARE(summary[3].kind, PDFMarkupKind::Area);
    QVERIFY(summary[3].hasArea);
    QVERIFY(qAbs(summary[3].area - 1.0) < 1e-9);

    // Two lengths with the same subject are summed
    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    PDFMarkupsListItem second = *findItem(items, test.length);
    second.length = 2.25;
    items.push_back(second);
    const PDFMarkupsSummaryItems summed = PDFMarkupsList::summarize(items);
    QCOMPARE(summed[2].count, 2);
    QVERIFY(qAbs(summed[2].length - 4.0) < 1e-9);

    // Different units are not summed
    second.lengthUnit = "m";
    items.push_back(second);
    QCOMPARE(PDFMarkupsList::summarize(items).size(), summed.size() + 1);

    const std::vector<QStringList> table = PDFMarkupsList::createSummaryTable(summary);
    QCOMPARE(table.size(), summary.size() + 1);
    QCOMPARE(table[1][0], QString("A1"));
    QCOMPARE(table[1][2], QString("2"));
    QCOMPARE(table[3][3], QString("1.75 ft"));
}

void MarkupsListTest::csvExport()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    const std::vector<QStringList> table = PDFMarkupsList::createTable(items);

    QCOMPARE(table.size(), items.size() + 1);
    QCOMPARE(table.front().size(), 20);
    const int scaleColumn = int(table.front().indexOf(QString("Scale")));
    QVERIFY(scaleColumn > 0);
    for (size_t i = 0; i < items.size(); ++i)
    {
        QCOMPARE(table[i + 1][scaleColumn], items[i].scale);
    }
    for (const QStringList& row : table)
    {
        QCOMPARE(row.size(), table.front().size());
    }

    const QString csv = PDFMarkupsList::createCsv(table);
    QVERIFY(csv.startsWith(PDFMarkupsList::getColumnTitle(PDFMarkupsList::ColumnSheet)));
    QVERIFY(csv.contains("LT-1"));
    QVERIFY(csv.contains("1.75,ft"));

    // Formula injection: the comment of the arrow is not a formula
    QVERIFY(csv.contains("'=SUM(A1:A2)"));
    QVERIFY(!csv.contains(",=SUM"));

    QCOMPARE(PDFMarkupsList::escapeCsvField("a,b"), QString("\"a,b\""));
    QCOMPARE(PDFMarkupsList::escapeCsvField("say \"hi\""), QString("\"say \"\"hi\"\"\""));
    QCOMPARE(PDFMarkupsList::escapeCsvField("+1"), QString("'+1"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("plain"), QString("plain"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-45"), QString("-45"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-1+cmd"), QString("'-1+cmd"));

    // Negative amounts of money and negative numbers of other locales stay numbers,
    // other texts starting with a sign are still not formulas
    QCOMPARE(PDFMarkupsList::escapeCsvField("-$120.00"), QString("-$120.00"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-$1,250.50"), QString("\"-$1,250.50\""));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-12,50"), QString("\"-12,50\""));
    QCOMPARE(PDFMarkupsList::escapeCsvField(QString::fromUtf8("-1.250,50 \u20AC")), QString::fromUtf8("\"-1.250,50 \u20AC\""));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-12.5%"), QString("-12.5%"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-A1"), QString("'-A1"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-$A$1"), QString("'-$A$1"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-$"), QString("'-$"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-"), QString("'-"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-1-1"), QString("'-1-1"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("-12.50*2"), QString("'-12.50*2"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("--5"), QString("'--5"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("=-5"), QString("'=-5"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("@SUM(A1)"), QString("'@SUM(A1)"));
    QCOMPARE(PDFMarkupsList::escapeCsvField("+$120.00"), QString("'+$120.00"));
    QCOMPARE(PDFMarkupsList::createCsv({ { "-12.50", "-3" } }, QChar(';')), QString("\"-12,50\";-3\r\n"));

    // Locales with the decimal comma: semicolon separator and decimal commas in the numbers
    const QString semicolonCsv = PDFMarkupsList::createCsv({ { "LT-1.2", "1.75", "12", "1.5 ft" } }, QChar(';'));
    QCOMPARE(semicolonCsv, QString("LT-1.2;\"1,75\";12;1.5 ft\r\n"));
    QVERIFY(PDFMarkupsList::createCsv({ { "1.75" } }).startsWith("1.75"));
    QCOMPARE(PDFMarkupsList::formatValue(2.0), QString("2"));
    QCOMPARE(PDFMarkupsList::formatValue(2.125), QString("2.13"));
    QCOMPARE(PDFMarkupsList::formatValue(2.5), QString("2.5"));

    // 0.01 acre is 435 sq ft, so large units of area have more decimals
    QCOMPARE(PDFMarkupsList::formatValue(0.01492, "acre"), QString("0.0149"));
    QCOMPARE(PDFMarkupsList::formatValue(2.0, "acre"), QString("2"));
    QCOMPARE(PDFMarkupsList::formatValue(0.01492, "sq ft"), QString("0.01"));
    QCOMPARE(PDFMarkupsList::getValueDecimals("ha"), 4);
    QCOMPARE(PDFMarkupsList::getValueDecimals("sq. km"), 6);
    QCOMPARE(PDFMarkupsList::getValueDecimals("sq. mi"), 6);
    QCOMPARE(PDFMarkupsList::getValueDecimals("ft"), 2);
    QCOMPARE(PDFMarkupsList::getValueDecimals(QString()), 2);

    PDFMarkupsListItem areaItem;
    areaItem.kind = PDFMarkupKind::Area;
    areaItem.area = 0.01492;
    areaItem.areaUnit = "acre";
    areaItem.length = 102.0;
    areaItem.lengthUnit = "ft";
    QCOMPARE(PDFMarkupsList::getMeasurementText(areaItem), QString("A = 0.0149 acre, P = 102 ft"));
    QVERIFY(PDFMarkupsList::createTable({ areaItem }).back().contains("0.0149"));
    QVERIFY(PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize({ areaItem })).back().contains("0.0149 acre"));
}

void MarkupsListTest::pdfReport()
{
    const TestDocument test = createTestDocument();
    PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);

    // Many markups - the table continues on the next pages
    const PDFMarkupsListItems original = items;
    for (int i = 0; i < 20; ++i)
    {
        items.insert(items.end(), original.cbegin(), original.cend());
    }

    const QString fileName = m_temporaryDirectory.filePath("report.pdf");
    QString errorMessage;
    QVERIFY2(PDFMarkupsList::writePdfReport(fileName, "Lighting Plan", items, &errorMessage), qPrintable(errorMessage));

    PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
    const PDFDocument report = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QVERIFY(report.getCatalog()->getPageCount() >= 2);

    // Landscape letter
    const QRectF mediaBox = report.getCatalog()->getPage(0)->getMediaBox();
    QVERIFY(qAbs(mediaBox.width() - 792) < 1.0);
    QVERIFY(qAbs(mediaBox.height() - 612) < 1.0);

    QVERIFY(!PDFMarkupsList::writePdfReport(m_temporaryDirectory.filePath("missing/directory/report.pdf"), "x", items, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

/// Draw widget and annotation manager with the markups list
struct MarkupsListFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFWidgetAnnotationManager annotations{ widget.getDrawWidgetProxy(), nullptr };
    std::unique_ptr<pdfviewer::PDFMarkupsListWidget> list;

    explicit MarkupsListFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        list.reset(new pdfviewer::PDFMarkupsListWidget(widget.getDrawWidgetProxy(), nullptr));
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(list.get(), &pdfviewer::PDFMarkupsListWidget::documentModified, list.get(), [this](PDFModifiedDocument modified)
        {
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
    }

    ~MarkupsListFixture()
    {
        list.reset();
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        list->setDocument(modified);
    }

    int rowCount() const { return list->getTableView()->model()->rowCount(); }
};

void MarkupsListTest::widgetFilters()
{
    TestDocument test = createTestDocument();
    MarkupsListFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();

    QCOMPARE(fixture.rowCount(), 8);
    QCOMPARE(list->getItems().size(), size_t(8));

    // Kind filter
    QComboBox* kind = list->getKindFilter();
    kind->setCurrentIndex(kind->findData(int(PDFMarkupKind::Count)));
    QCOMPARE(fixture.rowCount(), 3);
    QCOMPARE(list->getFilteredItems().size(), size_t(3));

    // Sheet filter together with the kind
    QComboBox* sheet = list->getSheetFilter();
    QCOMPARE(sheet->count(), 3);
    QCOMPARE(sheet->itemText(2), QString("LT-2"));
    sheet->setCurrentIndex(2);
    QCOMPARE(fixture.rowCount(), 2);
    kind->setCurrentIndex(0);
    QCOMPARE(fixture.rowCount(), 4);
    sheet->setCurrentIndex(0);

    // Search in all columns
    list->getSearchEdit()->setText("pole");
    QCOMPARE(fixture.rowCount(), 2);
    list->getSearchEdit()->setText("CONDUIT");
    QCOMPARE(fixture.rowCount(), 1);
    list->getSearchEdit()->clear();
    QCOMPARE(fixture.rowCount(), 8);

    // Status filter
    QComboBox* status = list->getStatusFilter();
    status->setCurrentIndex(status->findData(int(PDFMarkupStatus::Done)));
    QCOMPARE(fixture.rowCount(), 0);
    status->setCurrentIndex(status->findData(int(PDFMarkupStatus::Open)));
    QCOMPARE(fixture.rowCount(), 8);
    status->setCurrentIndex(0);

    // Summary follows the filter
    list->setSummaryVisible(true);
    QVERIFY(list->isSummaryVisible());
    kind->setCurrentIndex(kind->findData(int(PDFMarkupKind::Count)));
    QCOMPARE(list->getSummaryView()->model()->rowCount(), 2);
    list->setSummaryVisible(false);
    QVERIFY(!list->isSummaryVisible());

    // Exports of the filtered markups
    const QString csvFile = m_temporaryDirectory.filePath("counts.csv");
    QString errorMessage;
    QVERIFY(list->exportCsv(csvFile, false, &errorMessage));
    QFile file(csvFile);
    QVERIFY(file.open(QFile::ReadOnly));
    const QString csv = QString::fromUtf8(file.readAll());
    file.close();
    QCOMPARE(csv.count(QStringLiteral("\r\n")), 4);
    QVERIFY(list->exportCsv(m_temporaryDirectory.filePath("summary.csv"), true, &errorMessage));
    QVERIFY(list->exportPdf(m_temporaryDirectory.filePath("summary.pdf"), &errorMessage));
    QVERIFY(!list->exportCsv(m_temporaryDirectory.filePath("missing/x.csv"), false, &errorMessage));
}

void MarkupsListTest::widgetSetsStatus()
{
    TestDocument test = createTestDocument();
    const PDFObjectReference cloud = test.cloud;
    const PDFObjectReference note = test.note;
    MarkupsListFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();

    QSignalSpy spy(list, &pdfviewer::PDFMarkupsListWidget::documentModified);
    list->setStatus({ cloud, note }, PDFMarkupStatus::Accepted);
    QCOMPARE(spy.count(), 1);

    // The list is rebuilt from the modified document
    const PDFMarkupsListItems& items = list->getItems();
    QCOMPARE(findItem(items, cloud)->status, PDFMarkupStatus::Accepted);
    QCOMPARE(findItem(items, note)->status, PDFMarkupStatus::Accepted);
    QCOMPARE(findItem(items, cloud)->statusAuthor, PDFAuthorSettings::getAuthorName());

    // The same status again does not modify the document
    list->setStatus({ cloud }, PDFMarkupStatus::Accepted);
    QCOMPARE(spy.count(), 1);

    // Status of the selected rows
    QTableView* table = list->getTableView();
    table->selectRow(1);
    QCOMPARE(list->getSelectedItems().size(), size_t(1));
    const PDFObjectReference selected = list->getSelectedItems().front().annotation;
    list->setSelectedStatus(PDFMarkupStatus::Done);
    QCOMPARE(spy.count(), 2);
    QCOMPARE(findItem(list->getItems(), selected)->status, PDFMarkupStatus::Done);

    // Selection is kept over the rebuild
    QCOMPARE(list->getSelectedItems().size(), size_t(1));
    QCOMPARE(list->getSelectedItems().front().annotation, selected);

    // Status column shows the status
    const QModelIndex statusIndex = table->model()->index(1, PDFMarkupsList::ColumnStatus);
    QCOMPARE(statusIndex.data().toString(), PDFMarkupsList::getStatusName(PDFMarkupStatus::Done));

    // Keys 1 - 5 in the list set the status of the selected rows
    QAction* rejectAction = table->findChild<QAction*>("actionMarkupStatusKey3");
    QVERIFY(rejectAction);
    QCOMPARE(rejectAction->shortcut(), QKeySequence(Qt::Key_3));
    QCOMPARE(rejectAction->shortcutContext(), Qt::WidgetShortcut);
    QVERIFY(table->actions().contains(rejectAction));
    rejectAction->trigger();
    QCOMPARE(spy.count(), 3);
    QCOMPARE(findItem(list->getItems(), selected)->status, PDFMarkupStatus::Rejected);
    QVERIFY(table->findChild<QAction*>("actionMarkupStatusKey1"));
    QVERIFY(table->findChild<QAction*>("actionMarkupStatusKey5"));
    QVERIFY(!table->findChild<QAction*>("actionMarkupStatusKey6"));
}

void MarkupsListTest::widgetSelectionIsSynchronized()
{
    TestDocument test = createTestDocument();
    const PDFObjectReference cloud = test.cloud;
    const PDFObjectReference note = test.note;
    const PDFObjectReference arrow = test.arrow;
    MarkupsListFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();

    // Selection on the pages selects the rows
    fixture.annotations.setSelectedAnnotations({ cloud });
    QCOMPARE(list->getSelectedItems().size(), size_t(1));
    QCOMPARE(list->getSelectedItems().front().annotation, cloud);

    // Selection of the rows selects the annotations
    QTableView* table = list->getTableView();
    for (int row = 0; row < fixture.rowCount(); ++row)
    {
        const int itemIndex = table->model()->index(row, 0).data(Qt::UserRole).toInt();
        if (list->getItems()[itemIndex].annotation == arrow)
        {
            table->selectRow(row);
        }
    }
    const std::vector<PDFObjectReference> selected = fixture.annotations.getSelectedAnnotations();
    QCOMPARE(selected.size(), size_t(1));
    QCOMPARE(selected.front(), arrow);

    // Sorting by a column keeps the mapping of the rows
    table->sortByColumn(PDFMarkupsList::ColumnAuthor, Qt::DescendingOrder);
    fixture.annotations.setSelectedAnnotations({ note });
    QCOMPARE(list->getSelectedItems().size(), size_t(1));
    QCOMPARE(list->getSelectedItems().front().annotation, note);
}

void MarkupsListTest::widgetEstimate()
{
    QTemporaryDir directory;
    const QString libraryFileName = QDir(directory.path()).filePath("estimate-library.json");

    PDFEstimateLibrary library;
    library.materialTaxPercent = 10.0;
    library.markupPercent = 20.0;
    library.items = { PDFCostItem{ "fixture", "Fixture A1", PDFCostCategory::Material, "ea", 100.0 },
                      PDFCostItem{ "labor", "Electrician", PDFCostCategory::Labor, "hr", 50.0 },
                      PDFCostItem{ "conduit", "Conduit", PDFCostCategory::Material, "ft", 2.0 },
                      PDFCostItem{ "paving", "Paving", PDFCostCategory::Material, "sq ft", 10.0 } };
    library.assemblies = { PDFAssembly{ "a1", "a1", PDFAssemblyBasis::Count, QString(), { { "fixture", 1.0 }, { "labor", 2.0 } } },
                           PDFAssembly{ "conduit", "Conduit", PDFAssemblyBasis::Length, "ft", { { "conduit", 1.0 } } },
                           PDFAssembly{ "parking", "Parking", PDFAssemblyBasis::Area, "sq ft", { { "paving", 1.0 } } } };
    QVERIFY(PDFEstimateLibrary::save(library, libraryFileName));

    TestDocument test = createTestDocument();
    MarkupsListFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();
    list->setEstimateLibraryFileName(libraryFileName);

    // A1: 2 x (100 + 2 x 50) = 400, conduit 1.75 ft x 2 = 3.5, parking 1 sq ft x 10 = 10,
    // B2 has no assembly, the cloud, the note and the arrow are not a takeoff
    const PDFEstimate& estimate = list->getEstimate();
    QCOMPARE(estimate.lines.size(), size_t(5));
    QCOMPARE(estimate.unpricedCount, 1);
    QCOMPARE(estimate.subtotal, 413.5);
    QCOMPARE(estimate.tax, 21.35);
    QVERIFY(qAbs(estimate.total - 434.85 * 1.2) < 1e-9);
    QCOMPARE(list->getEstimateView()->model()->rowCount(), 5 + 7); // 7 = labor hours, categories, tax, markup, total
    // Labor hours are hours, not an amount
    QAbstractItemModel* estimateModel = list->getEstimateView()->model();
    bool hasLaborHours = false;
    for (int row = 0; row < estimateModel->rowCount(); ++row)
    {
        if (estimateModel->index(row, 7).data().toString() == "Labor Hours")
        {
            hasLaborHours = true;
            QCOMPARE(estimateModel->index(row, 8).data().toString(), QString("4"));
        }
    }
    QVERIFY(hasLaborHours);
    QVERIFY(list->getEstimateTotalLabel()->text().contains("521.82"));
    QVERIFY(list->getEstimateTotalLabel()->text().contains("1 takeoff item"));

    // Pages of the list
    list->setEstimateVisible(true);
    QVERIFY(list->isEstimateVisible());
    QVERIFY(list->getEstimateButton()->isChecked());
    list->setSummaryVisible(true);
    QVERIFY(list->isSummaryVisible());
    QVERIFY(!list->getEstimateButton()->isChecked());
    list->getEstimateButton()->click();
    QVERIFY(list->isEstimateVisible());
    list->setEstimateVisible(false);
    QVERIFY(!list->isEstimateVisible() && !list->isSummaryVisible());

    // The estimate follows the filters (sheet LT-1: one A1 marker and the conduit)
    QComboBox* sheet = list->getSheetFilter();
    sheet->setCurrentIndex(1);
    QCOMPARE(list->getEstimate().subtotal, 203.5);
    QCOMPARE(list->getEstimate().unpricedCount, 0);
    sheet->setCurrentIndex(0);

    // Exports
    const QString xlsxFileName = QDir(directory.path()).filePath("estimate.xlsx");
    const QString csvFileName = QDir(directory.path()).filePath("estimate.csv");
    QString errorMessage;
    QVERIFY(list->exportEstimate(xlsxFileName, &errorMessage));
    QVERIFY(list->exportEstimate(csvFileName, &errorMessage));
    QFile xlsxFile(xlsxFileName);
    QVERIFY(xlsxFile.open(QFile::ReadOnly));
    QVERIFY(xlsxFile.read(2) == "PK");
    QFile csvFile(csvFileName);
    QVERIFY(csvFile.open(QFile::ReadOnly));
    const QString csv = QString::fromUtf8(csvFile.readAll());
    QVERIFY(csv.contains("B2,1,ea,No assembly"));
    QVERIFY(csv.contains("Fixture A1"));
    QVERIFY(csv.contains("Material List"));
    QVERIFY(!list->exportEstimate(QDir(directory.path()).filePath("missing/estimate.csv"), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    // The line without a price creates a new assembly of its takeoff item
    auto it = std::find_if(estimate.lines.cbegin(), estimate.lines.cend(), [](const PDFEstimateLine& line) { return !line.priced; });
    QVERIFY(it != estimate.lines.cend());
    const PDFEstimateLine unpricedLine = *it;
    std::unique_ptr<pdfviewer::PDFEstimateLibraryDialog> dialog(list->createPriceLibraryDialog(&unpricedLine));
    QVERIFY(dialog->getSelectedAssembly());
    QCOMPARE(dialog->getSelectedAssembly()->name, QString("B2"));
    QCOMPARE(dialog->getSelectedAssembly()->basis, PDFAssemblyBasis::Count);
    dialog->addComponent("fixture", 1.0);
    QVERIFY(list->applyPriceLibrary(dialog->getLibrary()));
    QCOMPARE(list->getEstimate().unpricedCount, 0);
    QCOMPARE(list->getEstimate().subtotal, 513.5);

    // A priced line selects its assembly
    const PDFEstimateLine pricedLine = list->getEstimate().lines.front();
    dialog.reset(list->createPriceLibraryDialog(&pricedLine));
    QVERIFY(dialog->getSelectedAssembly());
    QCOMPARE(dialog->getSelectedAssembly()->id, QString("a1"));

    // A length without an assembly gets an assembly per length in the unit of the takeoff
    PDFEstimateLine lengthLine;
    lengthLine.takeoffLabel = "Trench";
    lengthLine.kind = PDFMarkupKind::Length;
    lengthLine.takeoffUnit = "m";
    dialog.reset(list->createPriceLibraryDialog(&lengthLine));
    QCOMPARE(dialog->getSelectedAssembly()->basis, PDFAssemblyBasis::Length);
    QCOMPARE(dialog->getSelectedAssembly()->unit, QString("m"));
}

QByteArray MarkupsListTest::getZipFile(const QByteArray& archive, const QString& name)
{
    std::vector<std::pair<QString, QByteArray>> files;
    if (!PDFDocxExporter::readZipArchive(archive, files))
    {
        return QByteArray();
    }

    for (const auto& file : files)
    {
        if (file.first == name)
        {
            return file.second;
        }
    }
    return QByteArray();
}

std::map<QString, MarkupsListTest::XlsxSheet> MarkupsListTest::readWorkbook(const QByteArray& data, QStringList* sheetNames)
{
    std::map<QString, XlsxSheet> result;

    // Relationships of the workbook: id -> target
    std::map<QString, QString> targets;
    QXmlStreamReader relationshipsReader(getZipFile(data, "xl/_rels/workbook.xml.rels"));
    while (!relationshipsReader.atEnd())
    {
        if (relationshipsReader.readNext() == QXmlStreamReader::StartElement && relationshipsReader.name() == QLatin1String("Relationship"))
        {
            targets[relationshipsReader.attributes().value("Id").toString()] = relationshipsReader.attributes().value("Target").toString();
        }
    }

    QXmlStreamReader workbookReader(getZipFile(data, "xl/workbook.xml"));
    while (!workbookReader.atEnd())
    {
        if (workbookReader.readNext() == QXmlStreamReader::StartElement && workbookReader.name() == QLatin1String("sheet"))
        {
            const QString name = workbookReader.attributes().value("name").toString();
            const QString id = workbookReader.attributes().value("http://schemas.openxmlformats.org/officeDocument/2006/relationships", "id").toString();
            if (sheetNames)
            {
                *sheetNames << name;
            }

            XlsxSheet& sheet = result[name];
            const QString target = targets[id];
            QXmlStreamReader reader(getZipFile(data, target.startsWith('/') ? target.mid(1) : "xl/" + target));
            QString reference;
            while (!reader.atEnd())
            {
                reader.readNext();
                if (!reader.isStartElement())
                {
                    continue;
                }

                if (reader.name() == QLatin1String("c"))
                {
                    reference = reader.attributes().value("r").toString();
                    sheet[reference].style = reader.attributes().value("s").toInt();
                }
                else if (reader.name() == QLatin1String("f"))
                {
                    sheet[reference].formula = reader.readElementText();
                }
                else if (reader.name() == QLatin1String("v") || reader.name() == QLatin1String("t"))
                {
                    sheet[reference].value = reader.readElementText();
                }
            }
        }
    }

    return result;
}

int MarkupsListTest::findRow(const XlsxSheet& sheet, const QString& text, const QString& secondColumnText)
{
    for (const auto& [reference, cell] : sheet)
    {
        if (reference.startsWith('A') && reference.at(1).isDigit() && cell.value == text)
        {
            const int row = reference.mid(1).toInt();
            if (secondColumnText.isEmpty())
            {
                return row;
            }

            auto it = sheet.find(QString("C%1").arg(row));
            if (it != sheet.cend() && it->second.value == secondColumnText)
            {
                return row;
            }
        }
    }
    return 0;
}

void MarkupsListTest::takeoffWorkbook()
{
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    const PDFXlsxWorkbook workbook = PDFMarkupsList::createTakeoffWorkbook(items, "Site Lighting");

    QStringList sheetNames;
    const std::map<QString, XlsxSheet> sheets = readWorkbook(workbook.create(), &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "All Markups", "LT-1", "LT-2" }));

    // Summary: items in the rows, sheets in the columns, total of the row as a formula
    const XlsxSheet& summary = sheets.at("Takeoff Summary");
    QCOMPARE(summary.at("A1").value, QString("Takeoff Summary - Site Lighting"));
    QCOMPARE(summary.at("A3").value, QString("Item"));
    QCOMPARE(summary.at("E3").value, QString("LT-1"));
    QCOMPARE(summary.at("F3").value, QString("LT-2"));
    QCOMPARE(summary.at("G3").value, QString("Total"));

    // Fixture A1 is on both sheets, B2 only on the second one
    QCOMPARE(summary.at("A4").value, QString("A1"));
    QCOMPARE(summary.at("C4").value, QString("Count"));
    QCOMPARE(summary.at("D4").value, QString("ea"));
    QCOMPARE(summary.at("E4").value, QString("1"));
    QCOMPARE(summary.at("E4").formula, QString("COUNTIFS('All Markups'!$B:$B,1,'All Markups'!$C:$C,\"=Count\",'All Markups'!$D:$D,\"=A1\")"));
    QCOMPARE(summary.at("F4").value, QString("1"));
    QCOMPARE(summary.at("G4").formula, QString("SUM(E4:F4)"));
    QCOMPARE(summary.at("G4").value, QString("2"));
    QCOMPARE(summary.at("A5").value, QString("B2"));
    QVERIFY(!summary.count("E5"));
    QCOMPARE(summary.at("G5").value, QString("1"));

    // Measured length is summed by its unit
    const int conduitRow = findRow(summary, "Conduit", "Length");
    QVERIFY(conduitRow > 0);
    QCOMPARE(summary.at(QString("D%1").arg(conduitRow)).value, QString("ft"));
    QCOMPARE(summary.at(QString("E%1").arg(conduitRow)).value.toDouble(), 1.75);
    QVERIFY(summary.at(QString("E%1").arg(conduitRow)).formula.startsWith("SUMIFS('All Markups'!$G:$G,"));
    QVERIFY(summary.at(QString("E%1").arg(conduitRow)).formula.endsWith(",'All Markups'!$H:$H,\"=ft\")"));
    QCOMPARE(summary.at(QString("G%1").arg(conduitRow)).value.toDouble(), 1.75);

    const int parkingRow = findRow(summary, "Parking", "Area");
    QVERIFY(parkingRow > 0);
    QCOMPARE(summary.at(QString("F%1").arg(parkingRow)).value.toDouble(), 1.0);
    QCOMPARE(summary.at(QString("D%1").arg(parkingRow)).value, QString("sq ft"));

    // All markups: numeric page and measured values, a text starting with '=' is not a formula
    const XlsxSheet& markups = sheets.at("All Markups");
    QCOMPARE(markups.at("B1").value, QString("Page"));
    QCOMPARE(markups.at("D1").value, QString("Item"));
    QCOMPARE(markups.at("G1").value, QString("Length"));
    int formulaTexts = 0;
    for (const auto& [reference, cell] : markups)
    {
        QVERIFY(cell.formula.isEmpty());
        if (cell.value == "=SUM(A1:A2)")
        {
            ++formulaTexts;
        }
    }
    QCOMPARE(formulaTexts, 1);
    QCOMPARE(markups.size() > items.size() * 5, true);

    // Sheet of the plan set: its summary and its markups
    const XlsxSheet& sheet2 = sheets.at("LT-2");
    QCOMPARE(sheet2.at("A1").value, QString("LT-2"));
    QCOMPARE(findRow(sheet2, "A1", "Count"), 4);
    QCOMPARE(sheet2.at("E4").value, QString("1"));
    QVERIFY(sheet2.at("E4").formula.startsWith("COUNTIFS('All Markups'!$B:$B,2,"));
    QVERIFY(findRow(sheet2, "Conduit") == 0);
    QVERIFY(findRow(sheet2, "Sheet") > 4);

    // Without the sheet tabs, wildcards in the labels are escaped
    PDFMarkupsListItems wildcardItems = items;
    for (PDFMarkupsListItem& item : wildcardItems)
    {
        if (item.subject == "B2")
        {
            item.subject = "B*?~";
        }
    }
    QStringList wildcardSheetNames;
    const std::map<QString, XlsxSheet> wildcardSheets = readWorkbook(PDFMarkupsList::createTakeoffWorkbook(wildcardItems, QString(), false).create(), &wildcardSheetNames);
    QCOMPARE(wildcardSheetNames, QStringList({ "Takeoff Summary", "All Markups" }));
    const XlsxSheet& wildcardSummary = wildcardSheets.at("Takeoff Summary");
    QCOMPARE(wildcardSummary.at("A1").value, QString("Takeoff Summary"));
    const int wildcardRow = findRow(wildcardSummary, "B*?~");
    QVERIFY(wildcardRow > 0);
    QVERIFY(wildcardSummary.at(QString("F%1").arg(wildcardRow)).formula.endsWith("\"=B~*~?~~\")"));

    // Empty takeoff is still a valid workbook
    const std::map<QString, XlsxSheet> empty = readWorkbook(PDFMarkupsList::createTakeoffWorkbook({ }, QString()).create());
    QCOMPARE(empty.size(), size_t(2));
}

void MarkupsListTest::takeoffWorkbookSimilarLabels()
{
    // COUNTIFS and SUMIFS ignore the case of the letters and take "1" and "01" as equal,
    // the totals of such rows would be doubled, when Excel computes them
    auto createItem = [](const QString& subject, PDFMarkupKind kind, PDFReal length, const QString& unit)
    {
        PDFMarkupsListItem item;
        item.pageIndex = 0;
        item.sheet = "E-1";
        item.subject = subject;
        item.kind = kind;
        if (length > 0.0)
        {
            item.length = length;
            item.lengthUnit = unit;
        }
        return item;
    };

    PDFMarkupsListItems items;
    items.push_back(createItem("Conduit", PDFMarkupKind::Length, 100.0, "ft"));
    items.push_back(createItem("CONDUIT", PDFMarkupKind::Length, 30.0, "ft"));
    items.push_back(createItem("Curb", PDFMarkupKind::Length, 7.0, "ft"));
    items.push_back(createItem("Curb", PDFMarkupKind::Length, 5.0, "FT"));
    items.push_back(createItem("Wire", PDFMarkupKind::Length, 40.0, "ft"));
    items.push_back(createItem("Trench", PDFMarkupKind::Length, 60.0, "ft"));
    items.push_back(createItem("Trench", PDFMarkupKind::Length, 0.0, QString()));
    items.push_back(createItem("1", PDFMarkupKind::Count, 0.0, QString()));
    items.push_back(createItem("01", PDFMarkupKind::Count, 0.0, QString()));
    items.push_back(createItem("01", PDFMarkupKind::Count, 0.0, QString()));
    items.push_back(createItem("LT-1", PDFMarkupKind::Count, 0.0, QString()));

    // Files of a plan set with the names of the sheets different only in the case
    PDFMarkupsListItem otherSheet = createItem("LT-1", PDFMarkupKind::Count, 0.0, QString());
    otherSheet.sheet = "e-1";
    PDFMarkupsListItems setItems = items;
    setItems.push_back(otherSheet);

    auto getCell = [](const PDFXlsxWorkbook& workbook, const QString& label, const QString& quantity, const QString& unit, size_t column)
    {
        for (const PDFXlsxWorkbook::Row& row : workbook.getSheets().front().rows)
        {
            if (row.size() > column && row[0].text == label && row[2].text == quantity && row[3].text == unit)
            {
                return row[column];
            }
        }
        return PDFXlsxWorkbook::Cell();
    };

    const PDFXlsxWorkbook workbook = PDFMarkupsList::createTakeoffWorkbook(items, QString());
    const PDFXlsxWorkbook::Cell conduit = getCell(workbook, "Conduit", "Length", "ft", 4);
    QCOMPARE(conduit.value, 100.0);
    QCOMPARE(conduit.text, QString("SUMPRODUCT(('All Markups'!$B$2:$B$12=1)*('All Markups'!$C$2:$C$12=\"Length\")*EXACT('All Markups'!$D$2:$D$12,\"Conduit\")"
                                   "*EXACT('All Markups'!$H$2:$H$12,\"ft\"),'All Markups'!$G$2:$G$12)"));
    QCOMPARE(getCell(workbook, "CONDUIT", "Length", "ft", 4).value, 30.0);
    QVERIFY(getCell(workbook, "CONDUIT", "Length", "ft", 4).text.contains("EXACT('All Markups'!$D$2:$D$12,\"CONDUIT\")"));
    QCOMPARE(getCell(workbook, "Curb", "Length", "FT", 4).value, 5.0);
    QVERIFY(getCell(workbook, "Curb", "Length", "FT", 4).text.contains("EXACT('All Markups'!$H$2:$H$12,\"FT\")"));
    QCOMPARE(getCell(workbook, "01", "Count", "ea", 4).value, 2.0);
    QVERIFY(getCell(workbook, "01", "Count", "ea", 4).text.contains("EXACT('All Markups'!$D$2:$D$12,\"01\")"));
    QVERIFY(getCell(workbook, "1", "Count", "ea", 4).text.startsWith("SUMPRODUCT("));

    // A markup without a length does not count the measured ones of its label
    QCOMPARE(getCell(workbook, "Trench", "Count", "ea", 4).value, 1.0);
    QVERIFY(getCell(workbook, "Trench", "Count", "ea", 4).text.contains("*('All Markups'!$H$2:$H$12=\"\")*('All Markups'!$J$2:$J$12=\"\")"));

    // Other rows keep the simple formulas
    QVERIFY(getCell(workbook, "Trench", "Length", "ft", 4).text.startsWith("SUMIFS("));
    QVERIFY(getCell(workbook, "Wire", "Length", "ft", 4).text.startsWith("SUMIFS("));
    QVERIFY(getCell(workbook, "LT-1", "Count", "ea", 4).text.startsWith("COUNTIFS("));

    const PDFXlsxWorkbook setWorkbook = PDFMarkupsList::createTakeoffWorkbook(setItems, QString());
    QVERIFY(getCell(setWorkbook, "LT-1", "Count", "ea", 4).text.contains("EXACT('All Markups'!$A$2:$A$13,\"E-1\")"));
    QVERIFY(getCell(setWorkbook, "LT-1", "Count", "ea", 5).text.contains("EXACT('All Markups'!$A$2:$A$13,\"e-1\")"));
}

void MarkupsListTest::takeoffWorkbookNamesOfUnscaledSheets()
{
    // A measurement of a sheet without a scale (points) on an earlier page does not take
    // the named cell of the measured length, which the sheets of the user refer to
    const TestDocument test = createTestDocument();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&test.document);
    auto conduit = std::find_if(items.cbegin(), items.cend(), [](const PDFMarkupsListItem& item) { return item.subject == "Conduit" && item.hasLength(); });
    QVERIFY(conduit != items.cend());
    QCOMPARE(conduit->lengthUnit, QString("ft"));

    auto getNames = [](const PDFXlsxWorkbook& workbook)
    {
        std::map<QString, QString> units;
        const PDFXlsxWorkbook::Sheet& summary = workbook.getSheets().front();
        for (const PDFXlsxWorkbook::DefinedName& name : workbook.getDefinedNames())
        {
            units[name.name] = summary.rows[size_t(name.row)][3].text;
        }
        return units;
    };

    std::map<QString, QString> names = getNames(PDFMarkupsList::createTakeoffWorkbook(items, QString()));
    QCOMPARE(names.at("Conduit_Length"), QString("ft"));

    PDFMarkupsListItem unscaled = *conduit;
    unscaled.lengthUnit = "pt";
    unscaled.length = 500.0;
    PDFMarkupsListItems moreItems = items;
    moreItems.insert(moreItems.begin(), unscaled);
    names = getNames(PDFMarkupsList::createTakeoffWorkbook(moreItems, QString()));
    QCOMPARE(names.at("Conduit_Length"), QString("ft"));
    QCOMPARE(names.at("Conduit_Length_pt"), QString("pt"));

    // Alone, the unscaled length has the plain name
    PDFMarkupsListItems unscaledItems = { unscaled };
    names = getNames(PDFMarkupsList::createTakeoffWorkbook(unscaledItems, QString()));
    QCOMPARE(names.at("Conduit_Length"), QString("pt"));
}

void MarkupsListTest::takeoffWorkbookUpdatesExistingWorkbook()
{
    // A workbook saved by a spreadsheet: shared strings, calculation chain, own
    // styles, an old takeoff sheet with a comment and the user's own sheet
    // referring to the takeoff
    const QByteArray contentTypes =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet2.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
        "<Override PartName=\"/xl/sharedStrings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml\"/>"
        "<Override PartName=\"/xl/calcChain.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.calcChain+xml\"/>"
        "<Override PartName=\"/xl/comments1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.comments+xml\"/>"
        "</Types>";
    const QByteArray packageRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
        "</Relationships>";
    const QByteArray workbook =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<bookViews><workbookView activeTab=\"1\"/></bookViews>"
        "<sheets><sheet name=\"Bid\" sheetId=\"3\" r:id=\"rId2\"/><sheet name=\"takeoff summary\" sheetId=\"7\" r:id=\"rId1\"/></sheets>"
        "<definedNames><definedName name=\"Fixtures\">'Takeoff Summary'!$G$4</definedName></definedNames>"
        "<calcPr calcId=\"191029\"/>"
        "</workbook>";
    const QByteArray workbookRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"/xl/worksheets/sheet2.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId4\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/sharedStrings\" Target=\"sharedStrings.xml\"/>"
        "<Relationship Id=\"rId5\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/calcChain\" Target=\"calcChain.xml\"/>"
        "</Relationships>";
    const QByteArray styles =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<numFmts count=\"1\"><numFmt numFmtId=\"170\" formatCode=\"0.0\"/></numFmts>"
        "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Aptos\"/></font><font><i/><sz val=\"11\"/><name val=\"Aptos\"/></font></fonts>"
        "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/><xf numFmtId=\"170\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/></cellXfs>"
        "</styleSheet>";
    const QByteArray sharedStrings =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<sst xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" count=\"2\" uniqueCount=\"2\"><si><t>Fixtures A1</t></si><si><t xml:space=\"preserve\"> Unit price </t></si></sst>";
    const QByteArray oldTakeoff =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData><row r=\"1\"><c r=\"A1\" t=\"inlineStr\"><is><t>Takeoff Summary - Old Job</t></is></c></row><row r=\"3\"><c r=\"A3\" t=\"inlineStr\"><is><t>Item</t></is></c></row></sheetData></worksheet>";
    const QByteArray oldTakeoffRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments\" Target=\"../comments1.xml\"/>"
        "</Relationships>";
    const QByteArray bid =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData>"
        "<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c><c r=\"B1\" s=\"1\"><f>'Takeoff Summary'!G4</f><v>5</v></c></row>"
        "<row r=\"2\"><c r=\"A2\" t=\"s\"><v>1</v></c><c r=\"B2\"><v>120</v></c></row>"
        "</sheetData></worksheet>";
    const QByteArray calculationChain =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<calcChain xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><c r=\"B1\" i=\"3\"/></calcChain>";
    const QByteArray comments =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<comments xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"/>";

    std::vector<std::pair<QString, QByteArray>> files = {
        { "[Content_Types].xml", contentTypes },
        { "_rels/.rels", packageRelationships },
        { "xl/workbook.xml", workbook },
        { "xl/_rels/workbook.xml.rels", workbookRelationships },
        { "xl/styles.xml", styles },
        { "xl/sharedStrings.xml", sharedStrings },
        { "xl/worksheets/sheet1.xml", oldTakeoff },
        { "xl/worksheets/_rels/sheet1.xml.rels", oldTakeoffRelationships },
        { "xl/worksheets/sheet2.xml", bid },
        { "xl/calcChain.xml", calculationChain },
        { "xl/comments1.xml", comments },
    };
    const QByteArray existing = PDFDocxExporter::createZipArchive(files, true);

    const TestDocument test = createTestDocument();
    const PDFXlsxWorkbook takeoff = PDFMarkupsList::createTakeoffWorkbook(PDFMarkupsList::collect(&test.document), "Site Lighting");

    QByteArray updated;
    QString errorMessage;
    QVERIFY2(takeoff.update(existing, updated, &errorMessage), qPrintable(errorMessage));

    std::vector<std::pair<QString, QByteArray>> updatedFiles;
    QVERIFY(PDFDocxExporter::readZipArchive(updated, updatedFiles));
    QCOMPARE(updatedFiles.front().first, QString("[Content_Types].xml"));
    std::map<QString, QByteArray> updatedMap(updatedFiles.cbegin(), updatedFiles.cend());

    // The user's sheet and the shared strings are untouched
    QCOMPARE(updatedMap.at("xl/worksheets/sheet2.xml"), bid);
    QCOMPARE(updatedMap.at("xl/sharedStrings.xml"), sharedStrings);

    // Calculation chain is removed, the old takeoff sheet doesn't keep its comments relationship
    QVERIFY(!updatedMap.count("xl/calcChain.xml"));
    QVERIFY(!updatedMap.count("xl/worksheets/_rels/sheet1.xml.rels"));
    QVERIFY(!updatedMap.at("[Content_Types].xml").contains("calcChain"));
    QVERIFY(!updatedMap.at("xl/_rels/workbook.xml.rels").contains("calcChain"));
    QVERIFY(updatedMap.at("xl/workbook.xml").contains("fullCalcOnLoad=\"1\""));
    QVERIFY(updatedMap.at("xl/workbook.xml").contains("calcId=\"191029\""));
    QVERIFY(updatedMap.at("xl/workbook.xml").contains("<definedName name=\"Fixtures\">'Takeoff Summary'!$G$4</definedName>"));

    // Sheets: the old takeoff is replaced in place (its name and position are
    // kept), the other sheets are appended
    QStringList sheetNames;
    const std::map<QString, XlsxSheet> sheets = readWorkbook(updated, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Bid", "takeoff summary", "All Markups", "LT-1", "LT-2" }));
    QCOMPARE(sheets.at("takeoff summary").at("A1").value, QString("Takeoff Summary - Site Lighting"));
    QCOMPARE(sheets.at("takeoff summary").at("G4").value, QString("2"));
    QCOMPARE(sheets.at("Bid").at("B1").formula, QString("'Takeoff Summary'!G4"));
    QVERIFY(updatedMap.at("[Content_Types].xml").contains("/xl/worksheets/sheet5.xml"));
    QVERIFY(updatedMap.at("xl/workbook.xml").contains("sheetId=\"10\""));

    // Styles of the takeoff are appended to the styles of the workbook
    const QByteArray updatedStyles = updatedMap.at("xl/styles.xml");
    QVERIFY(updatedStyles.contains("<cellXfs count=\"13\">"));
    QVERIFY(updatedStyles.contains("<fonts count=\"5\">"));
    QVERIFY(updatedStyles.contains("<numFmts count=\"7\">"));
    QVERIFY(updatedStyles.contains("numFmtId=\"171\""));
    QVERIFY(updatedStyles.contains("<font><i/><sz val=\"11\"/><name val=\"Aptos\"/></font>"));
    QCOMPARE(sheets.at("takeoff summary").at("A1").style, 2 + PDFXlsxWorkbook::StyleTitle);
    QCOMPARE(sheets.at("takeoff summary").at("C4").style, 2);

    // Updated again: the same sheets are replaced, nothing is added
    QByteArray updatedTwice;
    QVERIFY(takeoff.update(updated, updatedTwice, &errorMessage));
    QStringList sheetNamesTwice;
    readWorkbook(updatedTwice, &sheetNamesTwice);
    QCOMPARE(sheetNamesTwice, sheetNames);

    // A workbook without styles gets the own styles
    files.erase(std::remove_if(files.begin(), files.end(), [](const auto& file) { return file.first == "xl/styles.xml"; }), files.end());
    for (auto& file : files)
    {
        if (file.first == "xl/_rels/workbook.xml.rels")
        {
            file.second.replace("<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>", "");
        }
    }
    QByteArray withoutStyles;
    QVERIFY(takeoff.update(PDFDocxExporter::createZipArchive(files, false), withoutStyles, &errorMessage));
    QVERIFY(getZipFile(withoutStyles, "xl/styles.xml").contains("<cellXfs count=\"11\">"));
    QVERIFY(getZipFile(withoutStyles, "xl/_rels/workbook.xml.rels").contains("relationships/styles"));
}

void MarkupsListTest::takeoffWorkbookUpdateErrors()
{
    PDFXlsxWorkbook workbook;
    workbook.addSheet("Takeoff Summary", { { PDFXlsxWorkbook::Cell::createText("x") } });

    QByteArray data;
    QString errorMessage;
    QVERIFY(!workbook.update("not a zip archive", data, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    // An archive, but not a workbook
    errorMessage.clear();
    QVERIFY(!workbook.update(PDFDocxExporter::createZipArchive({ { "readme.txt", "text" } }, true), data, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    // A sheet with the same name, which is a chart sheet, is not overwritten
    PDFXlsxWorkbook chart;
    chart.addSheet("Takeoff Summary", { });
    QByteArray chartData = chart.create(false);
    std::vector<std::pair<QString, QByteArray>> files;
    QVERIFY(PDFDocxExporter::readZipArchive(chartData, files));
    for (auto& file : files)
    {
        if (file.first == "xl/_rels/workbook.xml.rels")
        {
            file.second.replace("relationships/worksheet\"", "relationships/chartsheet\"");
        }
    }
    errorMessage.clear();
    QVERIFY(!workbook.update(PDFDocxExporter::createZipArchive(files, false), data, &errorMessage));
    QVERIFY(errorMessage.contains("Takeoff Summary"));

    // Names of the sheets: forbidden characters, length, uniqueness
    PDFXlsxWorkbook names;
    QCOMPARE(names.addSheet("A/B:C*D?[E]\\F", { }), QString("ABCDEF"));
    QCOMPARE(names.addSheet("abcdef", { }), QString("abcdef (2)"));
    QCOMPARE(names.addSheet(QString(40, 'x'), { }).size(), 31);
    QCOMPARE(names.addSheet(QString(40, 'x'), { }), QString(27, 'x') + " (2)");
    QCOMPARE(names.addSheet("'Quoted'", { }), QString("Quoted"));
    QCOMPARE(names.addSheet("", { }), QString("Sheet"));
    QCOMPARE(PDFXlsxWorkbook::quoteSheetName("Bob's"), QString("'Bob''s'"));
    QCOMPARE(PDFXlsxWorkbook::getColumnName(27), QString("AB"));
    QCOMPARE(PDFXlsxWorkbook::getCellReference(3, 2, true), QString("$C$4"));
    QCOMPARE(PDFXlsxWorkbook::getExactCriterion("<5 \"x\""), QString("\"=<5 \"\"x\"\"\""));
}

QByteArray MarkupsListTest::replaceInZipFile(const QByteArray& archive, const QString& name, const QByteArray& before, const QByteArray& after)
{
    std::vector<std::pair<QString, QByteArray>> files;
    if (!PDFDocxExporter::readZipArchive(archive, files))
    {
        return QByteArray();
    }

    bool found = false;
    for (auto& file : files)
    {
        if (file.first == name && file.second.contains(before))
        {
            file.second.replace(before, after);
            found = true;
        }
    }
    return found ? PDFDocxExporter::createZipArchive(files, false) : QByteArray();
}

PDFXlsxWorkbook MarkupsListTest::createSmallTakeoff(double count)
{
    using Cell = PDFXlsxWorkbook::Cell;

    auto createRows = [](const QString& title, Cell cell) -> std::vector<PDFXlsxWorkbook::Row>
    {
        return { { Cell::createText(title, PDFXlsxWorkbook::StyleTitle) }, { }, { Cell::createText("Item", PDFXlsxWorkbook::StyleBold) }, { std::move(cell) } };
    };

    PDFXlsxWorkbook workbook;
    workbook.addSheet("Takeoff Summary", createRows("Takeoff Summary - Lot", Cell::createFormula("SUM('E-101'!A4,'E-102'!A4)+COUNTIF('E-101'!$A:$A,\"='E-101'!\")", count)));
    workbook.addSheet("E-101", createRows("E-101", Cell::createNumber(count)));
    workbook.addSheet("E-102", createRows("E-102", Cell::createNumber(0.0)));
    workbook.addDefinedName("Poles", "E-101", 3, 0);
    return workbook;
}

void MarkupsListTest::takeoffWorkbookKeepsSheetsOfUser()
{
    // The workbook of the user has an own sheet E-101 (also with its name in the first cell)
    PDFXlsxWorkbook user;
    user.addSheet("Bid", { { PDFXlsxWorkbook::Cell::createFormula("'E-101'!A2", 7.0) } });
    user.addSheet("e-101", { { PDFXlsxWorkbook::Cell::createText("E-101") }, { PDFXlsxWorkbook::Cell::createNumber(7.0) } });
    const QByteArray userData = user.create();
    const QByteArray userSheet = getZipFile(userData, "xl/worksheets/sheet2.xml");
    QVERIFY(!userSheet.isEmpty());

    QByteArray data = userData;
    for (int i = 1; i <= 3; ++i)
    {
        // Each update finds the sheet written under the other name again
        QByteArray updated;
        QString errorMessage;
        QVERIFY2(createSmallTakeoff(i).update(data, updated, &errorMessage), qPrintable(errorMessage));
        data = updated;

        QStringList sheetNames;
        const std::map<QString, XlsxSheet> sheets = readWorkbook(data, &sheetNames);
        QCOMPARE(sheetNames, QStringList({ "Bid", "e-101", "Takeoff Summary", "E-101 (2)", "E-102" }));
        QCOMPARE(getZipFile(data, "xl/worksheets/sheet2.xml"), userSheet);
        QCOMPARE(sheets.at("E-101 (2)").at("A4").value, QString::number(i));

        // Own formulas and defined names follow the sheet, texts of the formulas and the formulas of the user don't
        QCOMPARE(sheets.at("Takeoff Summary").at("A4").formula, QString("SUM('E-101 (2)'!A4,'E-102'!A4)+COUNTIF('E-101 (2)'!$A:$A,\"='E-101'!\")"));
        QCOMPARE(sheets.at("Bid").at("A1").formula, QString("'E-101'!A2"));
        const QByteArray workbookXml = getZipFile(data, "xl/workbook.xml");
        QVERIFY(workbookXml.contains(">'E-101 (2)'!$A$4</definedName>"));
        QCOMPARE(workbookXml.count(PDFXlsxWorkbook::SHEET_MARKER_NAME), 3);
        QCOMPARE(workbookXml.count("localSheetId=\"3\""), 1);
    }

    // The markers were lost (the workbook was saved by another program)
    data = replaceInZipFile(createSmallTakeoff(1.0).create(), "xl/workbook.xml", "PDF4QT_Sheet", "Other_Marker");
    QVERIFY(!data.isEmpty());
    data = replaceInZipFile(data, "xl/workbook.xml", "name=\"E-101\"", "name=\"E-101 (2)\"");
    QByteArray updated;
    QVERIFY(user.update(data, updated, nullptr));
    QVERIFY(createSmallTakeoff(5.0).update(updated, data, nullptr));
    QStringList sheetNames;
    std::map<QString, XlsxSheet> sheets = readWorkbook(data, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "E-101 (2)", "E-102", "Bid", "e-101" }));

    // A copy of the sheet made by the user in Excel has the marker of the original, it is kept
    data = createSmallTakeoff(1.0).create();
    data = replaceInZipFile(data, "xl/workbook.xml", "name=\"E-102\"", "name=\"E-101 (2)\"");
    data = replaceInZipFile(data, "xl/workbook.xml", "&quot;E-102&quot;", "&quot;E-101&quot;");
    QVERIFY(!data.isEmpty());
    const QByteArray copiedSheet = getZipFile(data, "xl/worksheets/sheet3.xml");
    QVERIFY(createSmallTakeoff(2.0).update(data, updated, nullptr));
    sheetNames.clear();
    sheets = readWorkbook(updated, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "E-101", "E-101 (2)", "E-102" }));
    QCOMPARE(sheets.at("E-101").at("A4").value, QString("2"));
    QCOMPARE(getZipFile(updated, "xl/worksheets/sheet3.xml"), copiedSheet);

    // The marked sheet is updated, although the user has changed its title
    data = replaceInZipFile(createSmallTakeoff(1.0).create(), "xl/worksheets/sheet2.xml", "<t>E-101</t>", "<t>Poles of the lot</t>");
    QVERIFY(createSmallTakeoff(2.0).update(data, updated, nullptr));
    sheetNames.clear();
    readWorkbook(updated, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "E-101", "E-102" }));

    // Names of 31 characters are shortened
    const QString longName(31, 'x');
    PDFXlsxWorkbook longUser;
    longUser.addSheet(longName, { { PDFXlsxWorkbook::Cell::createText("Mine") } });
    PDFXlsxWorkbook longTakeoff;
    longTakeoff.addSheet(longName, { { PDFXlsxWorkbook::Cell::createText("Takeoff") } });
    data = longUser.create();
    for (int i = 0; i < 2; ++i)
    {
        QVERIFY(longTakeoff.update(data, updated, nullptr));
        data = updated;
        sheetNames.clear();
        readWorkbook(data, &sheetNames);
        QCOMPARE(sheetNames, QStringList({ longName, QString(27, 'x') + " (2)" }));
    }
}

void MarkupsListTest::takeoffWorkbookFindsSheetsOfOlderVersion()
{
    // A workbook of an older version (without the markers), saved by Excel: texts are shared strings
    QByteArray data = replaceInZipFile(createSmallTakeoff(1.0).create(), "xl/workbook.xml", "PDF4QT_Sheet", "Other_Marker");
    data = replaceInZipFile(data, "xl/worksheets/sheet2.xml", "t=\"inlineStr\"><is><t>E-101</t></is>", "t=\"s\"><v>1</v>");
    data = replaceInZipFile(data, "xl/worksheets/sheet2.xml", "t=\"inlineStr\"><is><t>Item</t></is>", "t=\"s\"><v>0</v>");
    data = replaceInZipFile(data, "xl/_rels/workbook.xml.rels", "</Relationships>",
                            "<Relationship Id=\"rId50\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/sharedStrings\" Target=\"sharedStrings.xml\"/></Relationships>");
    std::vector<std::pair<QString, QByteArray>> files;
    QVERIFY(PDFDocxExporter::readZipArchive(data, files));
    files.emplace_back("xl/sharedStrings.xml", "<sst xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><si><t>Item</t></si><si><r><t>E-</t></r><r><t>101</t></r></si></sst>");
    data = PDFDocxExporter::createZipArchive(files, true);

    QByteArray updated;
    QString errorMessage;
    QVERIFY2(createSmallTakeoff(4.0).update(data, updated, &errorMessage), qPrintable(errorMessage));
    QStringList sheetNames;
    const std::map<QString, XlsxSheet> sheets = readWorkbook(updated, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "E-101", "E-102" }));
    QCOMPARE(sheets.at("E-101").at("A1").value, QString("E-101"));
    QCOMPARE(sheets.at("E-101").at("A4").value, QString("4"));
    QCOMPARE(getZipFile(updated, "xl/workbook.xml").count(PDFXlsxWorkbook::SHEET_MARKER_NAME), 3);
}

void MarkupsListTest::takeoffWorkbookNamespaces()
{
    PDFXlsxWorkbook user;
    user.addSheet("Bid", { { PDFXlsxWorkbook::Cell::createText("Mine") } });
    const QByteArray userData = user.create();

    // Namespace of the relationship id declared only by the existing sheet
    const QByteArray declaration = " xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"";
    QByteArray data = replaceInZipFile(userData, "xl/workbook.xml", declaration, "");
    data = replaceInZipFile(data, "xl/workbook.xml", "<sheet name", "<sheet" + declaration + " name");
    QVERIFY(!data.isEmpty());
    QByteArray updated;
    QVERIFY(createSmallTakeoff(1.0).update(data, updated, nullptr));
    QXmlStreamReader reader(getZipFile(updated, "xl/workbook.xml"));
    while (!reader.atEnd())
    {
        reader.readNext();
    }
    QVERIFY2(!reader.hasError(), qPrintable(reader.errorString()));
    QStringList sheetNames;
    const std::map<QString, XlsxSheet> sheets = readWorkbook(updated, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Bid", "Takeoff Summary", "E-101", "E-102" }));
    QCOMPARE(sheets.at("E-101").at("A1").value, QString("E-101"));

    // Strict Open XML Spreadsheet is refused with an explanation, nothing is written
    data = replaceInZipFile(userData, "_rels/.rels", "http://schemas.openxmlformats.org/officeDocument/2006/relationships", "http://purl.oclc.org/ooxml/officeDocument/relationships");
    data = replaceInZipFile(data, "xl/_rels/workbook.xml.rels", "http://schemas.openxmlformats.org/officeDocument/2006/relationships", "http://purl.oclc.org/ooxml/officeDocument/relationships");
    QVERIFY(!data.isEmpty());
    QString errorMessage;
    updated.clear();
    QVERIFY(!createSmallTakeoff(1.0).update(data, updated, &errorMessage));
    QVERIFY(errorMessage.contains("Strict"));
    QVERIFY(updated.isEmpty());
}

void MarkupsListTest::widgetExportsTakeoffWorkbook()
{
    TestDocument test = createTestDocument();
    MarkupsListFixture fixture(std::move(test.document));
    pdfviewer::PDFMarkupsListWidget* list = fixture.list.get();
    QVERIFY(list->findChild<QAction*>("actionMarkupsExportTakeoffXlsx"));

    QTemporaryDir directory;
    const QString fileName = QDir(directory.path()).filePath("Takeoff.xlsx");
    QString errorMessage;
    QVERIFY2(list->exportTakeoffXlsx(fileName, true, &errorMessage), qPrintable(errorMessage));

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QByteArray data = file.readAll();
    file.close();
    QStringList sheetNames;
    readWorkbook(data, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "All Markups", "LT-1", "LT-2" }));

    // The user adds an own sheet, the takeoff is refreshed and the own sheet is kept
    PDFXlsxWorkbook own;
    own.addSheet("Bid", { { PDFXlsxWorkbook::Cell::createFormula("'Takeoff Summary'!G4*120", 240.0) } });
    QByteArray withOwnSheet;
    QVERIFY(own.update(data, withOwnSheet, &errorMessage));
    QVERIFY(file.open(QFile::WriteOnly | QFile::Truncate));
    file.write(withOwnSheet);
    file.close();

    list->getKindFilter()->setCurrentIndex(list->getKindFilter()->findData(int(PDFMarkupKind::Count)));
    QVERIFY2(list->exportTakeoffXlsx(fileName, true, &errorMessage), qPrintable(errorMessage));
    QVERIFY(file.open(QFile::ReadOnly));
    data = file.readAll();
    file.close();
    sheetNames.clear();
    const std::map<QString, XlsxSheet> sheets = readWorkbook(data, &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "All Markups", "LT-1", "LT-2", "Bid" }));
    QCOMPARE(sheets.at("Bid").at("A1").formula, QString("'Takeoff Summary'!G4*120"));
    QVERIFY(findRow(sheets.at("Takeoff Summary"), "Conduit") == 0);

    // Replace writes a new workbook
    QVERIFY(list->exportTakeoffXlsx(fileName, false, &errorMessage));
    QVERIFY(file.open(QFile::ReadOnly));
    sheetNames.clear();
    readWorkbook(file.readAll(), &sheetNames);
    QCOMPARE(sheetNames, QStringList({ "Takeoff Summary", "All Markups", "LT-1", "LT-2" }));
}

void MarkupsListTest::selectTableOnRotatedPages()
{
    // Table of three rows and two columns displayed upright on the pages of all rotations
    const QStringList texts = { "TYPE", "QTY", "AA", "12", "BB", "34" };

    for (int angle : { 0, 90, 180, 270 })
    {
        // Rotation of the text and position of the displayed point (from the left and from the bottom)
        QByteArray content;
        for (int i = 0; i < texts.size(); ++i)
        {
            const int x = 100 + (i % 2) * 150;
            const int y = 400 - (i / 2) * 60;
            QByteArray matrix;
            switch (angle)
            {
                case 0:
                    matrix = "1 0 0 1 " + QByteArray::number(x) + " " + QByteArray::number(y);
                    break;
                case 90:
                    matrix = "0 1 -1 0 " + QByteArray::number(600 - y) + " " + QByteArray::number(x);
                    break;
                case 180:
                    matrix = "-1 0 0 -1 " + QByteArray::number(600 - x) + " " + QByteArray::number(600 - y);
                    break;
                default:
                    matrix = "0 -1 1 0 " + QByteArray::number(y) + " " + QByteArray::number(600 - x);
                    break;
            }
            content += "BT /F1 12 Tf " + matrix + " Tm (" + texts[i].toLatin1() + ") Tj ET\n";
        }

        const std::vector<QByteArray> objects = {
            "<< /Type /Catalog /Pages 2 0 R >>",
            "<< /Type /Pages /Kids [ 3 0 R ] /Count 1 >>",
            "<< /Type /Page /Parent 2 0 R /MediaBox [ 0 0 600 600 ] /Rotate " + QByteArray::number(angle) + " /Contents 4 0 R /Resources << /Font << /F1 << /Type /Font /Subtype /Type1 /BaseFont /Helvetica >> >> >> >>",
            "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream",
        };
        QByteArray data("%PDF-1.7\n");
        QByteArray table = "xref\n0 5\n0000000000 65535 f \n";
        for (size_t i = 0; i < objects.size(); ++i)
        {
            table += QByteArray::number(data.size()).rightJustified(10, '0') + " 00000 n \n";
            data += QByteArray::number(int(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }
        const QByteArray tableOffset = QByteArray::number(data.size());
        data += table + "trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n" + tableOffset + "\n%%EOF\n";

        PDFDocumentReader reader(nullptr, nullptr, false, false);
        MarkupsListFixture fixture(reader.readFromBuffer(data));
        QCOMPARE(fixture.document->getCatalog()->getPageCount(), size_t(1));

        PDFSelectTableTool tool(fixture.widget.getDrawWidgetProxy(), nullptr, nullptr);
        tool.setDocument(PDFModifiedDocument(fixture.document, nullptr));
        tool.setActive(true);
        PDFPickTool* pickTool = tool.findChild<PDFPickTool*>();
        QVERIFY(pickTool);
        Q_EMIT pickTool->rectanglePicked(0, QRectF(50, 50, 500, 500));

        QKeyEvent event(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        tool.keyPressEvent(&fixture.widget, &event);
        QVERIFY2(QGuiApplication::clipboard()->text() == QString("TYPE\tQTY\nAA\t12\nBB\t34"),
                 qPrintable(QString("Rotation %1: %2").arg(angle).arg(QGuiApplication::clipboard()->text())));
        QVERIFY(!tool.isActive());
    }
}

QTEST_MAIN(MarkupsListTest)

#include "tst_markupslisttest.moc"
