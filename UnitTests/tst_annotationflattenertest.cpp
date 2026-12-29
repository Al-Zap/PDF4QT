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

#include "pdfannotationflattener.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfmarkuplegend.h"
#include "pdfmarkupslist.h"
#include "pdfrenderer.h"
#include "pdfspaces.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfoptionalcontent.h"
#include "pdftextlayout.h"
#include "pdfflattendialog.h"

#include <QtTest>
#include <QBuffer>
#include <QPainter>
#include <QCheckBox>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QTemporaryDir>

using namespace pdf;

/// Tests of the flattening of the markups (PDFAnnotationFlattener, PDFFlattenDialog)
class AnnotationFlattenerTest : public QObject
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
    void kinds();
    void countMarkups();
    void flattenAll();
    void flattenSelectedKinds();
    void flattenSelectedPages();
    void pixelsAreKept();
    void pixelsAreKeptOnRotatedPage();
    void textsAreUprightOnRotatedPage();
    void hiddenAndGroupedMarkups();
    void legendIsFlattened();
    void unbalancedContent();
    void optionalContentIsKept();
    void popupsAndRepliesAreRemoved();
    void writtenAndRead();
    void nothingToFlatten();
    void kindIds();
    void dialog();

private:
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference note;
        PDFObjectReference reply;
        PDFObjectReference textBox;
        PDFObjectReference arrow;
        PDFObjectReference stamp;
        PDFObjectReference cloud;
        PDFObjectReference length;
        PDFObjectReference countA1;
        PDFObjectReference countB2;
        PDFObjectReference link;
    };

    /// Two pages: page 1 with all kinds of markups and a link, page 2 with a cloud and a count marker.
    /// Page 2 is rotated by \p rotation.
    static TestDocument createTestDocument(PageRotation rotation = PageRotation::None);

    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);
    static PDFObject createMeasure();
    static PDFObjectReference addCloud(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rectangle);
    static PDFObjectReference addCount(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rectangle, const QString& type);

    /// Annotations of the page (references)
    static std::vector<PDFObjectReference> getAnnotations(const PDFDocument& document, PDFInteger pageIndex);

    /// Subtypes of the annotations of the page
    static QStringList getSubtypes(const PDFDocument& document, PDFInteger pageIndex);

    /// Decoded content of the page
    static QByteArray getContent(const PDFDocument& document, PDFInteger pageIndex);

    /// Renders the page with its annotations (the same way as the viewer draws it) at 2x
    static QImage renderPage(const PDFDocument& document, PDFInteger pageIndex);

    /// Returns the count of the pixels, which differ by more than \p tolerance in a channel
    static int countDifferentPixels(const QImage& left, const QImage& right, int tolerance);

    /// Returns the count of the pixels, which are not white
    static int countInkPixels(const QImage& image);

    static PDFDocument writeAndRead(const PDFDocument& document);

    QTemporaryDir m_temporaryDirectory;
};

void AnnotationFlattenerTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("AnnotationFlattener");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
}

void AnnotationFlattenerTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

PDFObject AnnotationFlattenerTest::createMeasure()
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
    createFormat(factory, "ft", 1.0 / 72.0);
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

PDFObjectReference AnnotationFlattenerTest::addCloud(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rectangle)
{
    const PDFObjectReference cloud = builder.createAnnotationSquare(page, rectangle, 1.0, QColor(), Qt::red, "Bob", "Revision", "Move the pole 5 ft north");
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << WrapName("C");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("I");
    factory << 1.0;
    factory.endDictionaryItem();
    factory.endDictionary();
    setEntry(builder, cloud, "BE", factory.takeObject());
    builder.updateAnnotationAppearanceStreams(cloud);
    return cloud;
}

PDFObjectReference AnnotationFlattenerTest::addCount(PDFDocumentBuilder& builder, PDFObjectReference page, QRectF rectangle, const QString& type)
{
    const PDFObjectReference marker = builder.createAnnotationCircle(page, rectangle, 1.0, Qt::yellow, Qt::black, "Alice", QString("Fixture %1").arg(type), type);
    PDFObjectFactory factory;
    factory << type;
    setEntry(builder, marker, "PDF4QT_FixtureType", factory.takeObject());
    return marker;
}

AnnotationFlattenerTest::TestDocument AnnotationFlattenerTest::createTestDocument(PageRotation rotation)
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));
    if (rotation != PageRotation::None)
    {
        builder.setPageRotation(result.page2, rotation);
    }

    result.note = builder.createAnnotationText(result.page1, QRectF(100, 500, 20, 20), TextAnnotationIcon::Comment, "Alice", "Question", "Is this pole height correct?", false);
    result.reply = builder.createAnnotationText(result.page1, QRectF(10, 10, 10, 10), TextAnnotationIcon::Comment, "Bob", QString(), "Yes, 20 ft", false);
    setEntry(builder, result.reply, "IRT", PDFObject::createReference(result.note));

    result.textBox = builder.createAnnotationFreeText(result.page1, QRectF(400, 450, 200, 40), "Alice", "Note", "Verify the pole base", TextAlignment(Qt::AlignLeft));
    result.arrow = builder.createAnnotationLine(result.page1, QRectF(0, 0, 792, 612), QPointF(50, 50), QPointF(150, 150), 2.0, QColor(), Qt::red, "Bob", QString(), "Here", AnnotationLineEnding::None, AnnotationLineEnding::OpenArrow);
    result.stamp = builder.createAnnotationStamp(result.page1, QRectF(550, 50, 150, 50), Stamp::Approved, "Alice", "Approved", QString());
    result.cloud = addCloud(builder, result.page1, QRectF(200, 200, 100, 60));

    result.length = builder.createAnnotationPolygon(result.page1, QPolygonF({ QPointF(300, 300), QPointF(372, 300), QPointF(372, 336), QPointF(390, 336) }), 1.0, QColor(), Qt::blue, "Alice", "Conduit", "1.75 ft");
    setEntry(builder, result.length, "Subtype", PDFObject::createName("PolyLine"));
    setEntry(builder, result.length, "IT", PDFObject::createName("PolyLineDimension"));
    setEntry(builder, result.length, "Measure", createMeasure());
    builder.updateAnnotationAppearanceStreams(result.length);

    result.countA1 = addCount(builder, result.page1, QRectF(400, 400, 12, 12), "A1");
    result.link = builder.createAnnotationLink(result.page1, QRectF(10, 580, 50, 20), QString("https://example.com"), LinkHighlightMode::Invert);

    addCloud(builder, result.page2, QRectF(100, 100, 300, 150));
    result.countB2 = addCount(builder, result.page2, QRectF(450, 400, 14, 14), "B2");

    result.document = builder.build();
    return result;
}

std::vector<PDFObjectReference> AnnotationFlattenerTest::getAnnotations(const PDFDocument& document, PDFInteger pageIndex)
{
    return document.getCatalog()->getPage(pageIndex)->getAnnotations();
}

QStringList AnnotationFlattenerTest::getSubtypes(const PDFDocument& document, PDFInteger pageIndex)
{
    QStringList subtypes;
    PDFDocumentDataLoaderDecorator loader(&document);
    for (const PDFObjectReference& reference : getAnnotations(document, pageIndex))
    {
        const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(reference));
        subtypes << QString::fromLatin1(loader.readNameFromDictionary(dictionary, "Subtype"));
    }
    return subtypes;
}

QByteArray AnnotationFlattenerTest::getContent(const PDFDocument& document, PDFInteger pageIndex)
{
    QByteArray content;
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    PDFObject contents = page->getContents();
    if (contents.isStream())
    {
        return document.getDecodedStream(contents.getStream());
    }
    if (contents.isArray())
    {
        for (const PDFObject& item : *contents.getArray())
        {
            const PDFObject object = document.getObject(item);
            if (object.isStream())
            {
                content += document.getDecodedStream(object.getStream());
                content += "\n";
            }
        }
    }
    return content;
}

QImage AnnotationFlattenerTest::renderPage(const PDFDocument& document, PDFInteger pageIndex)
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
    const QSize size = page->getRotatedMediaBox().size().toSize() * 2;
    QImage image(size, QImage::Format_ARGB32_Premultiplied);

    // 96 DPI, so the markups with the flag NoZoom (sticky notes) are drawn at 100 %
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

int AnnotationFlattenerTest::countDifferentPixels(const QImage& left, const QImage& right, int tolerance)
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

int AnnotationFlattenerTest::countInkPixels(const QImage& image)
{
    const QImage a = image.convertToFormat(QImage::Format_ARGB32);
    int count = 0;
    for (int y = 0; y < a.height(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        for (int x = 0; x < a.width(); ++x)
        {
            if (qRed(line[x]) < 240 || qGreen(line[x]) < 240 || qBlue(line[x]) < 240)
            {
                ++count;
            }
        }
    }
    return count;
}

PDFDocument AnnotationFlattenerTest::writeAndRead(const PDFDocument& document)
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

void AnnotationFlattenerTest::kinds()
{
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Note), PDFAnnotationFlattener::Comments);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::TextBox), PDFAnnotationFlattener::Comments);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Callout), PDFAnnotationFlattener::Comments);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Typewriter), PDFAnnotationFlattener::Comments);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::TextMarkup), PDFAnnotationFlattener::Comments);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Other), PDFAnnotationFlattener::Comments);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Line), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Arrow), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Rectangle), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Ellipse), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Polygon), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Polyline), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Ink), PDFAnnotationFlattener::Drawings);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Stamp), PDFAnnotationFlattener::Stamps);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Cloud), PDFAnnotationFlattener::Clouds);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Length), PDFAnnotationFlattener::Measurements);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Area), PDFAnnotationFlattener::Measurements);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Angle), PDFAnnotationFlattener::Measurements);
    QCOMPARE(PDFAnnotationFlattener::getKind(PDFMarkupKind::Count), PDFAnnotationFlattener::Counts);

    PDFAnnotationFlattener::Kinds all = PDFAnnotationFlattener::None;
    for (PDFAnnotationFlattener::Kind kind : PDFAnnotationFlattener::getKinds())
    {
        QVERIFY(!PDFAnnotationFlattener::getKindName(kind).isEmpty());
        QVERIFY(!PDFAnnotationFlattener::getKindDescription(kind).isEmpty());
        QVERIFY(!all.testFlag(kind));
        all |= kind;
    }
    QCOMPARE(all, PDFAnnotationFlattener::Kinds(PDFAnnotationFlattener::AllKinds));
}

void AnnotationFlattenerTest::countMarkups()
{
    const TestDocument test = createTestDocument();
    const PDFAnnotationFlattener::KindCounts counts = PDFAnnotationFlattener::countMarkups(&test.document);
    auto count = [&counts](PDFAnnotationFlattener::Kind kind) { return counts[PDFAnnotationFlattener::getKindIndex(kind)]; };

    // The reply is not a markup of its own, the link is not a markup
    QCOMPARE(count(PDFAnnotationFlattener::Comments), 2);
    QCOMPARE(count(PDFAnnotationFlattener::Drawings), 1);
    QCOMPARE(count(PDFAnnotationFlattener::Stamps), 1);
    QCOMPARE(count(PDFAnnotationFlattener::Clouds), 2);
    QCOMPARE(count(PDFAnnotationFlattener::Measurements), 1);
    QCOMPARE(count(PDFAnnotationFlattener::Counts), 2);

    // Selected pages
    const PDFAnnotationFlattener::KindCounts page2Counts = PDFAnnotationFlattener::countMarkups(&test.document, { 1 });
    QCOMPARE(std::accumulate(page2Counts.cbegin(), page2Counts.cend(), 0), 2);
    QCOMPARE(page2Counts[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Clouds)], 1);
    QCOMPARE(page2Counts[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Counts)], 1);

    // Redaction marks are not markups to flatten
    PDFDocumentBuilder builder(&test.document);
    builder.createAnnotationRedact(test.page2, QRectF(10, 10, 50, 50), Qt::black, Qt::red);
    const PDFDocument redacted = builder.build();
    QCOMPARE(PDFAnnotationFlattener::countMarkups(&redacted), counts);
}

void AnnotationFlattenerTest::flattenAll()
{
    const TestDocument test = createTestDocument();
    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::AllKinds);
    QVERIFY(result.isChanged());
    QCOMPARE(result.flattenedCount, 9);
    QCOMPARE(result.flattenedKinds[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Clouds)], 2);
    QCOMPARE(result.flattenedKinds[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Counts)], 2);
    QVERIFY(result.removedCount >= 1); // the reply (and the popups, if any)

    // Only the link is left
    QCOMPARE(getSubtypes(result.document, 0), QStringList({ "Link" }));
    QVERIFY(getAnnotations(result.document, 1).empty());
    QVERIFY(PDFMarkupsList::collect(&result.document).empty());

    // Markups are drawn as form XObjects after the original content enclosed in q/Q
    const QByteArray content = getContent(result.document, 0);
    QCOMPARE(content.count(" Do Q"), 7);
    QVERIFY(content.trimmed().startsWith("q"));
    QCOMPARE(getContent(result.document, 1).count(" Do Q"), 2);

    // The texts of the comments are not in the file
    const QByteArray written = [&result]()
    {
        QBuffer buffer;
        buffer.open(QBuffer::WriteOnly);
        PDFDocumentWriter writer(nullptr);
        writer.write(&buffer, &result.document);
        return buffer.data();
    }();
    QVERIFY(!written.contains("Yes, 20 ft"));
    QVERIFY(!written.contains("Is this pole height correct?"));

    // The original document is not changed
    QCOMPARE(PDFMarkupsList::collect(&test.document).size(), size_t(9));
}

void AnnotationFlattenerTest::flattenSelectedKinds()
{
    const TestDocument test = createTestDocument();
    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::Clouds | PDFAnnotationFlattener::Counts);
    QCOMPARE(result.flattenedCount, 4);

    const std::vector<PDFObjectReference> annotations = getAnnotations(result.document, 0);
    for (PDFObjectReference kept : { test.note, test.reply, test.textBox, test.arrow, test.stamp, test.length, test.link })
    {
        QVERIFY(std::find(annotations.cbegin(), annotations.cend(), kept) != annotations.cend());
    }
    for (PDFObjectReference flattened : { test.cloud, test.countA1 })
    {
        QVERIFY(std::find(annotations.cbegin(), annotations.cend(), flattened) == annotations.cend());
    }
    QVERIFY(getAnnotations(result.document, 1).empty());

    const PDFMarkupsListItems items = PDFMarkupsList::collect(&result.document);
    QCOMPARE(items.size(), size_t(5));
    QCOMPARE(getContent(result.document, 0).count(" Do Q"), 2);

    // Measurements only
    const PDFAnnotationFlattener::Result measurements = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::Measurements);
    QCOMPARE(measurements.flattenedCount, 1);
    QCOMPARE(PDFMarkupsList::collect(&measurements.document).size(), size_t(8));
}

void AnnotationFlattenerTest::flattenSelectedPages()
{
    const TestDocument test = createTestDocument();
    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::AllKinds, { 1 });
    QCOMPARE(result.flattenedCount, 2);
    QCOMPARE(getAnnotations(result.document, 0).size(), getAnnotations(test.document, 0).size());
    QVERIFY(getAnnotations(result.document, 1).empty());
    QCOMPARE(getContent(result.document, 0).count(" Do Q"), 0);
}

void AnnotationFlattenerTest::pixelsAreKept()
{
    const TestDocument test = createTestDocument();
    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::AllKinds);

    for (PDFInteger pageIndex : { 0, 1 })
    {
        const QImage original = renderPage(test.document, pageIndex);
        const QImage flattened = renderPage(result.document, pageIndex);
        const int ink = countInkPixels(original);
        QVERIFY(ink > 1000);
        QVERIFY2(countInkPixels(flattened) > ink * 9 / 10, qPrintable(QString("page %1").arg(pageIndex)));

        // Antialiased edges can differ a little
        const int different = countDifferentPixels(original, flattened, 48);
        QVERIFY2(different < ink / 50, qPrintable(QString("page %1: %2 of %3 pixels differ").arg(pageIndex).arg(different).arg(ink)));
    }
}

void AnnotationFlattenerTest::pixelsAreKeptOnRotatedPage()
{
    for (PageRotation rotation : { PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        TestDocument test = createTestDocument(rotation);

        // Sticky note (flags NoZoom and NoRotate) on the rotated page
        PDFDocumentBuilder builder(&test.document);
        builder.createAnnotationText(test.page2, QRectF(600, 300, 20, 20), TextAnnotationIcon::Note, "Alice", "Question", "Rotated", false);
        const PDFDocument document = builder.build();

        const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::AllKinds);
        QCOMPARE(result.flattenedCount, 10);

        const QImage original = renderPage(document, 1);
        const QImage flattened = renderPage(result.document, 1);
        const int ink = countInkPixels(original);
        const int different = countDifferentPixels(original, flattened, 48);
        QVERIFY2(different < ink / 50, qPrintable(QString("rotation %1: %2 of %3 pixels differ").arg(int(rotation)).arg(different).arg(ink)));
    }
}

void AnnotationFlattenerTest::textsAreUprightOnRotatedPage()
{
    // The same markups are placed at the same places of the displayed page, whose size is 600 x 400
    const QSizeF displayedSize(600.0, 400.0);
    auto createDocument = [displayedSize](PageRotation rotation, bool reversedLines)
    {
        const bool isTransposed = rotation == PageRotation::Rotate90 || rotation == PageRotation::Rotate270;
        QTransform displayedToPage = PDFPage::getUprightMatrix(rotation);
        const QPointF origin = displayedToPage.mapRect(QRectF(QPointF(0.0, 0.0), displayedSize)).topLeft();
        displayedToPage *= QTransform::fromTranslate(-origin.x(), -origin.y());

        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(QPointF(0.0, 0.0), isTransposed ? displayedSize.transposed() : displayedSize));
        builder.setPageRotation(page, rotation);

        // Measured area, a space and a length along a horizontal, a sloped and a vertical line
        const QPolygonF area({ QPointF(50, 50), QPointF(250, 50), QPointF(250, 150), QPointF(50, 150) });
        const PDFObjectReference areaAnnotation = builder.createAnnotationPolygon(page, displayedToPage.map(area), 1.0, QColor(), Qt::blue, "Alice", "Paving", "A = 1234.50 sq. ft");
        setEntry(builder, areaAnnotation, "IT", PDFObject::createName("PolygonDimension"));
        setEntry(builder, areaAnnotation, "Measure", createMeasure());
        builder.updateAnnotationAppearanceStreams(areaAnnotation);

        const QPolygonF space({ QPointF(300, 50), QPointF(580, 50), QPointF(580, 90), QPointF(330, 90), QPointF(330, 180), QPointF(300, 180) });
        PDFSpaces::createSpace(&builder, page, displayedToPage.map(space), "Parking Lot", Qt::darkGreen, "Alice");

        for (QLineF line : { QLineF(50, 200, 250, 200), QLineF(300, 200, 400, 300), QLineF(450, 200, 450, 380) })
        {
            if (reversedLines)
            {
                line.setPoints(line.p2(), line.p1());
            }
            line = displayedToPage.map(line);
            const bool isAbove = !qFuzzyIsNull(line.dx()) && !qFuzzyIsNull(line.dy());
            builder.createAnnotationLine(page, QRectF(line.p1(), line.p2()).normalized(), line.p1(), line.p2(), 1.0, Qt::red, Qt::red, "Alice", "Length", "123.45 ft",
                                         AnnotationLineEnding::Butt, AnnotationLineEnding::Butt, 0.0, 0.0, 0.0, true, isAbove);
        }

        // Text box and a text box enlarged to its text, the text starts at the top left corner
        builder.createAnnotationFreeText(page, displayedToPage.mapRect(QRectF(50, 300, 200, 60)), "Alice", "Note", "Verify the pole base", TextAlignment(Qt::AlignLeft));
        PDFFreeTextStyle style;
        style.fontFamily = "Liberation Sans";
        style.fontSize = 12.0;
        builder.createAnnotationFreeText(page, displayedToPage.mapRect(QRectF(470, 350, 10, 10)), "Alice", "Note", "Pole base\nby others", style, true);
        return builder.build();
    };

    const QImage reference = renderPage(createDocument(PageRotation::None, false), 0);
    const int ink = countInkPixels(reference);
    QVERIFY(ink > 5000);

    for (PageRotation rotation : { PageRotation::None, PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        for (const bool reversedLines : { false, true })
        {
            const QImage image = renderPage(createDocument(rotation, reversedLines), 0);
            QCOMPARE(image.size(), reference.size());
            const int different = countDifferentPixels(reference, image, 128);
            QVERIFY2(different < ink / 50, qPrintable(QString("rotation %1, reversed %2: %3 of %4 pixels differ").arg(int(rotation)).arg(reversedLines).arg(different).arg(ink)));
        }
    }

    // Stamps have the size of their text as it is displayed
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 400, 600));
    builder.setPageRotation(page, PageRotation::Rotate90);
    const PDFObjectReference stamp = builder.createAnnotationStamp(page, QRectF(100, 100, 10, 10), Stamp::NotForPublicRelease, "Alice", QString(), QString());
    const PDFDocument document = builder.build();
    PDFDocumentDataLoaderDecorator loader(&document);
    const QRectF stampRectangle = loader.readRectangle(document.getDictionaryFromObject(document.getObjectByReference(stamp))->get("Rect"), QRectF());
    QVERIFY(stampRectangle.height() > 3.0 * stampRectangle.width());
}

void AnnotationFlattenerTest::hiddenAndGroupedMarkups()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);

    // Hidden cloud is removed, but not drawn
    setEntry(builder, test.cloud, "F", PDFObject::createInteger(PDFAnnotation::Hidden | PDFAnnotation::Print));

    // Ellipse grouped with the count marker A1 is drawn with it
    const PDFObjectReference grouped = builder.createAnnotationCircle(test.page1, QRectF(600, 300, 40, 40), 2.0, QColor(), Qt::green, "Alice", QString(), QString());
    setEntry(builder, grouped, "IRT", PDFObject::createReference(test.countA1));
    setEntry(builder, grouped, "RT", PDFObject::createName("Group"));
    const PDFDocument document = builder.build();

    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::Clouds | PDFAnnotationFlattener::Counts);
    const std::vector<PDFObjectReference> annotations = getAnnotations(result.document, 0);
    QVERIFY(std::find(annotations.cbegin(), annotations.cend(), grouped) == annotations.cend());
    QVERIFY(std::find(annotations.cbegin(), annotations.cend(), test.cloud) == annotations.cend());

    // Page 1: count marker and the grouped ellipse, page 2: cloud and count marker
    QCOMPARE(getContent(result.document, 0).count(" Do Q"), 2);
    QCOMPARE(result.flattenedCount, 4);
    QVERIFY(result.removedCount >= 1);

    // A group member without its markup in the selection stays
    const PDFAnnotationFlattener::Result clouds = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::Clouds);
    const std::vector<PDFObjectReference> cloudAnnotations = getAnnotations(clouds.document, 0);
    QVERIFY(std::find(cloudAnnotations.cbegin(), cloudAnnotations.cend(), grouped) != cloudAnnotations.cend());
}

void AnnotationFlattenerTest::legendIsFlattened()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference legend = PDFMarkupLegend::createLegend(&builder, &test.document, 0, QPointF(20, 500), PDFMarkupLegendSettings());
    QVERIFY(legend.isValid());
    const PDFDocument document = builder.build();

    // A legend is a stamp on the sheet, nothing is left to be moved or edited
    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::AllKinds);
    const std::vector<PDFObjectReference> annotations = getAnnotations(result.document, 0);
    QVERIFY(std::find(annotations.cbegin(), annotations.cend(), legend) == annotations.cend());
    QVERIFY(countDifferentPixels(renderPage(document, 0), renderPage(result.document, 0), 40) < 50);

    const PDFAnnotationFlattener::Result clouds = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::Clouds);
    const std::vector<PDFObjectReference> cloudAnnotations = getAnnotations(clouds.document, 0);
    QVERIFY(std::find(cloudAnnotations.cbegin(), cloudAnnotations.cend(), legend) != cloudAnnotations.cend());
}

void AnnotationFlattenerTest::unbalancedContent()
{
    // Content with one "q" too many or one "Q" too many, both change the coordinate system
    for (const char* content : { "q 0.5 0 0 0.5 100 100 cm 0 0 50 50 re f\n", "Q 0.5 0 0 0.5 100 100 cm 0 0 50 50 re f\n" })
    {
        TestDocument test = createTestDocument();
        PDFDocumentBuilder builder(&test.document);
        PDFDictionaryBuilder dictionary;
        const QByteArray data(content);
        dictionary.addEntry(PDFInplaceOrMemoryString(PDF_STREAM_DICT_LENGTH), PDFObject::createInteger(data.size()));
        const PDFObjectReference stream = builder.addObject(PDFObject::createStream(PDFStream(std::move(dictionary), QByteArray(data))));
        setEntry(builder, test.page2, "Contents", PDFObject::createReference(stream));
        const PDFDocument document = builder.build();

        // The markups are drawn at their places
        const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::AllKinds);
        QVERIFY(getAnnotations(result.document, 1).empty());
        const int differentPixels = countDifferentPixels(renderPage(document, 1), renderPage(result.document, 1), 40);
        QVERIFY2(differentPixels < 50, qPrintable(QString("%1: %2").arg(content).arg(differentPixels)));
    }
}

void AnnotationFlattenerTest::optionalContentIsKept()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);

    // Layer "Revisions"
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("OCG");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << QString("Revisions");
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObjectReference layer = builder.addObject(factory.takeObject());
    setEntry(builder, test.cloud, "OC", PDFObject::createReference(layer));
    const PDFDocument document = builder.build();

    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::Clouds);
    const QByteArray content = getContent(result.document, 0);
    QVERIFY(content.contains("/OC /PDF4QT_FlatOC0 BDC"));
    QVERIFY(content.contains("EMC"));

    const PDFPage* page = result.document.getCatalog()->getPage(0);
    const PDFDictionary* resources = result.document.getDictionaryFromObject(page->getResources());
    QVERIFY(resources);
    const PDFDictionary* properties = result.document.getDictionaryFromObject(resources->get("Properties"));
    QVERIFY(properties);
    QCOMPARE(properties->get("PDF4QT_FlatOC0").getReference(), layer);
}

void AnnotationFlattenerTest::popupsAndRepliesAreRemoved()
{
    TestDocument test = createTestDocument();
    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference popup = builder.createAnnotationPopup(test.page1, test.cloud, QRectF(500, 300, 200, 100), false);
    setEntry(builder, test.cloud, "Popup", PDFObject::createReference(popup));

    // Popup is in the annotations of the page (as other applications write it)
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory.beginArray();
    factory << popup;
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.appendTo(test.page1, factory.takeObject());

    // Reply to the reply
    const PDFObjectReference secondReply = builder.createAnnotationText(test.page2, QRectF(10, 10, 10, 10), TextAnnotationIcon::Comment, "Alice", QString(), "Thanks", false);
    setEntry(builder, secondReply, "IRT", PDFObject::createReference(test.reply));
    const PDFDocument document = builder.build();

    // Comments: the note, its replies (also on the other page) are removed
    const PDFAnnotationFlattener::Result comments = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::Comments);
    std::vector<PDFObjectReference> page1 = getAnnotations(comments.document, 0);
    std::vector<PDFObjectReference> page2 = getAnnotations(comments.document, 1);
    QVERIFY(std::find(page1.cbegin(), page1.cend(), test.reply) == page1.cend());
    QVERIFY(std::find(page2.cbegin(), page2.cend(), secondReply) == page2.cend());
    QVERIFY(std::find(page1.cbegin(), page1.cend(), popup) != page1.cend());

    // Clouds: the popup of the cloud is removed, the replies of the note stay
    const PDFAnnotationFlattener::Result clouds = PDFAnnotationFlattener::flatten(&document, PDFAnnotationFlattener::Clouds);
    page1 = getAnnotations(clouds.document, 0);
    page2 = getAnnotations(clouds.document, 1);
    QVERIFY(std::find(page1.cbegin(), page1.cend(), popup) == page1.cend());
    QVERIFY(std::find(page1.cbegin(), page1.cend(), test.reply) != page1.cend());
    QVERIFY(std::find(page2.cbegin(), page2.cend(), secondReply) != page2.cend());
    QVERIFY(getSubtypes(document, 0).contains("Popup"));
    QCOMPARE(getSubtypes(clouds.document, 0).count("Popup"), getSubtypes(document, 0).count("Popup") - 1);
}

void AnnotationFlattenerTest::writtenAndRead()
{
    const TestDocument test = createTestDocument();
    const PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::AllKinds);
    const PDFDocument reread = writeAndRead(result.document);
    QCOMPARE(reread.getCatalog()->getPageCount(), size_t(2));
    QVERIFY(PDFMarkupsList::collect(&reread).empty());
    QCOMPARE(getSubtypes(reread, 0), QStringList({ "Link" }));

    const int different = countDifferentPixels(renderPage(result.document, 0), renderPage(reread, 0), 0);
    QCOMPARE(different, 0);
}

void AnnotationFlattenerTest::nothingToFlatten()
{
    const TestDocument test = createTestDocument();
    PDFAnnotationFlattener::Result result = PDFAnnotationFlattener::flatten(&test.document, PDFAnnotationFlattener::None);
    QVERIFY(!result.isChanged());
    QCOMPARE(result.flattenedCount, 0);
    QCOMPARE(getAnnotations(result.document, 0).size(), getAnnotations(test.document, 0).size());

    PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFDocument empty = builder.build();
    result = PDFAnnotationFlattener::flatten(&empty, PDFAnnotationFlattener::AllKinds);
    QVERIFY(!result.isChanged());
    QCOMPARE(result.document.getCatalog()->getPageCount(), size_t(1));

    result = PDFAnnotationFlattener::flatten(nullptr, PDFAnnotationFlattener::AllKinds);
    QVERIFY(!result.isChanged());
}

void AnnotationFlattenerTest::kindIds()
{
    const PDFAnnotationFlattener::Kinds kinds = PDFAnnotationFlattener::Clouds | PDFAnnotationFlattener::Counts;
    QCOMPARE(PDFAnnotationFlattener::toIds(kinds), QStringList({ "clouds", "counts" }));
    QCOMPARE(PDFAnnotationFlattener::fromIds({ "counts", "clouds", "unknown" }), kinds);
    QCOMPARE(PDFAnnotationFlattener::fromIds(PDFAnnotationFlattener::toIds(PDFAnnotationFlattener::AllKinds)), PDFAnnotationFlattener::Kinds(PDFAnnotationFlattener::AllKinds));
    QCOMPARE(PDFAnnotationFlattener::getKindsSummary(PDFAnnotationFlattener::AllKinds), QString("All markups"));
    QCOMPARE(PDFAnnotationFlattener::getKindsSummary(kinds), QString("Clouds, count markers"));
    QCOMPARE(PDFAnnotationFlattener::getKindsSummary(PDFAnnotationFlattener::None), QString("No markups"));
}

void AnnotationFlattenerTest::dialog()
{
    QSettings().remove("FlattenDialog");

    PDFAnnotationFlattener::KindCounts counts = { };
    counts[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Clouds)] = 3;
    counts[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Counts)] = 12;

    {
        pdfviewer::PDFFlattenDialog dialog(counts, 0, nullptr);

        // Kinds without markups are disabled, all available kinds are checked by default
        QCheckBox* clouds = dialog.findChild<QCheckBox*>("flattenCheckBox_clouds");
        QCheckBox* comments = dialog.findChild<QCheckBox*>("flattenCheckBox_comments");
        QCheckBox* forms = dialog.findChild<QCheckBox*>("flattenFormsCheckBox");
        QVERIFY(clouds && comments && forms);
        QVERIFY(clouds->isEnabled());
        QVERIFY(clouds->text().contains("(3)"));
        QVERIFY(!comments->isEnabled());
        QVERIFY(!forms->isEnabled());
        QCOMPARE(dialog.getKinds(), PDFAnnotationFlattener::Clouds | PDFAnnotationFlattener::Counts);
        QVERIFY(!dialog.isFlattenFormsChecked());

        // Nothing checked - nothing to save
        dialog.findChild<QPushButton*>("selectNoneButton")->click();
        QCOMPARE(dialog.getKinds(), PDFAnnotationFlattener::Kinds(PDFAnnotationFlattener::None));
        QDialogButtonBox* buttonBox = dialog.findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(!buttonBox->button(QDialogButtonBox::Ok)->isEnabled());
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));

        clouds->setChecked(true);
        QVERIFY(buttonBox->button(QDialogButtonBox::Ok)->isEnabled());
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
    }

    // The choice is remembered (the disabled kinds keep the earlier choice)
    {
        counts[PDFAnnotationFlattener::getKindIndex(PDFAnnotationFlattener::Comments)] = 1;
        pdfviewer::PDFFlattenDialog dialog(counts, 4, nullptr);
        QCOMPARE(dialog.getKinds(), PDFAnnotationFlattener::Clouds | PDFAnnotationFlattener::Comments);
        QVERIFY(dialog.isFlattenFormsChecked());
        dialog.findChild<QPushButton*>("selectAllButton")->click();
        QCOMPARE(dialog.getKinds(), PDFAnnotationFlattener::Clouds | PDFAnnotationFlattener::Comments | PDFAnnotationFlattener::Counts);
    }
}

QTEST_MAIN(AnnotationFlattenerTest)
#include "tst_annotationflattenertest.moc"
