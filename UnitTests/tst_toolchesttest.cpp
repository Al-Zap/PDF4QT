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


#include "pdfcustomstamp.h"
#include "pdftoolchest.h"
#include "pdfbluebeam.h"
#include "pdfsequence.h"
#include "pdfsequencedialog.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfmarkupslist.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"
#include "pdfplacemarkuptool.h"
#include "pdfcms.h"
#include "pdffont.h"
#include "pdfconstants.h"
#include "pdfutils.h"
#include "pdfprogress.h"
#include "pdftoolchestwidget.h"
#include "pdfcustomstampdialog.h"

#include <QtTest>
#include <QFontDatabase>
#include <QBuffer>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QListWidget>
#include <QToolButton>
#include <QPlainTextEdit>
#include <QDoubleSpinBox>
#include <QTemporaryDir>

#include <array>

using namespace pdf;

/// Tests of the tool chest (PDFToolChest, PDFToolChestWidget), of the
/// custom stamps (PDFCustomStampLibrary, PDFCustomStampDialog) and of the
/// numbered tags (PDFSequenceLibrary, PDFSequenceDialog)
class ToolChestTest : public QObject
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
    void stampText();
    void stampJson();
    void stampLoadAndSave();
    void stampAnnotation();
    void stampAnnotationOnRotatedPage();
    void stampFontAfterUndo();
    void customStampNames();
    void toolChestItemWithoutReplies();
    void toolChestPlaceItem();
    void toolChestRenderItem();
    void toolChestJson();
    void widgetSavesAndPlacesMarkups();
    void widgetMeasuresByScaleOfSheet();
    void widgetPlacesStamp();
    void widgetEditsItems();
    void widgetShowsAssemblies();
    void stampDialog();
    void sequenceLabels();
    void sequenceJson();
    void sequenceShapes();
    void sequenceAnnotation();
    void sequenceAnnotationOnRotatedPage();
    void sequenceNextNumber();
    void sequenceRenumber();
    void sequenceCopies();
    void widgetPlacesSequence();
    void sequenceDialog();
    void clicksOnMoreSheets();
    void damagedFileIsKept();
    void sequenceInRotatedView();

private:
    /// Test document: two pages, a cloud with a reply and a popup, a note
    struct TestDocument
    {
        PDFDocument document;
        PDFObjectReference page1;
        PDFObjectReference page2;
        PDFObjectReference cloud;
        PDFObjectReference reply;
        PDFObjectReference note;
    };

    static TestDocument createTestDocument(PageRotation rotation = PageRotation::None);

    /// Merges a single entry into the dictionary of the object
    static void setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value);

    /// Returns the annotations of the page
    static std::vector<PDFObjectReference> getAnnotations(const PDFDocument& document, size_t pageIndex);

    /// Writes the document and reads it back
    static PDFDocument writeAndRead(const PDFDocument& document);

    /// Returns a stamp with all fields set (also a logo)
    static PDFCustomStamp createStamp();

    /// Returns the number of pixels, which are not transparent
    static int countOpaquePixels(const QImage& image);

    /// Returns the sequence of the pole tags P1, P2, ...
    static PDFSequence createPoleSequence();

    /// Returns the labels (contents) of the tags of the sequence in the document
    static QStringList getTagLabels(const PDFDocument& document, const QString& sequenceId, PDFInteger pageIndex = -1);

    QTemporaryDir m_temporaryDirectory;
};

void ToolChestTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("ToolChest");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    QStandardPaths::setTestModeEnabled(true);
}

void ToolChestTest::setEntry(PDFDocumentBuilder& builder, PDFObjectReference reference, const char* key, PDFObject value)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(key);
    factory << value;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(reference, factory.takeObject());
}

std::vector<PDFObjectReference> ToolChestTest::getAnnotations(const PDFDocument& document, size_t pageIndex)
{
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    return page ? page->getAnnotations() : std::vector<PDFObjectReference>();
}

PDFDocument ToolChestTest::writeAndRead(const PDFDocument& document)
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

PDFCustomStamp ToolChestTest::createStamp()
{
    QImage logo(80, 40, QImage::Format_ARGB32);
    logo.fill(Qt::transparent);
    QPainter painter(&logo);
    painter.fillRect(QRect(10, 5, 60, 30), QColor(255, 160, 0));
    painter.end();
    QByteArray logoData;
    QBuffer buffer(&logoData);
    buffer.open(QBuffer::WriteOnly);
    logo.save(&buffer, "PNG");

    PDFCustomStamp stamp;
    stamp.id = QStringLiteral("TestReviewed");
    stamp.name = QStringLiteral("Reviewed (Test)");
    stamp.title = QStringLiteral("REVIEWED");
    stamp.text = QStringLiteral("{company}\nBy {author}\n{date}");
    stamp.company = QStringLiteral("Test Lighting Company");
    stamp.color = QColor(21, 101, 192);
    stamp.logo = logoData;
    stamp.width = 216.0;
    return stamp;
}

int ToolChestTest::countOpaquePixels(const QImage& image)
{
    int count = 0;
    const QImage converted = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < converted.height(); ++y)
    {
        for (int x = 0; x < converted.width(); ++x)
        {
            count += qAlpha(converted.pixel(x, y)) > 0 ? 1 : 0;
        }
    }
    return count;
}

ToolChestTest::TestDocument ToolChestTest::createTestDocument(PageRotation rotation)
{
    TestDocument result;

    PDFDocumentBuilder builder;
    result.page1 = builder.appendPage(QRectF(0, 0, 792, 612));
    result.page2 = builder.appendPage(QRectF(0, 0, 792, 612));
    builder.setPageRotation(result.page1, rotation);
    builder.setPageRotation(result.page2, rotation);

    result.cloud = builder.createAnnotationSquare(result.page1, QRectF(200, 200, 100, 60), 2.0, QColor(255, 255, 0), Qt::red, "Bob", "Pole Move", "Move the pole 5 ft north");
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
    builder.updateAnnotationAppearanceStreams(result.cloud);

    result.reply = builder.createAnnotationText(result.page1, QRectF(10, 10, 10, 10), TextAnnotationIcon::Comment, "Alice", QString(), "Agreed", false);
    setEntry(builder, result.reply, "IRT", PDFObject::createReference(result.cloud));

    result.note = builder.createAnnotationText(result.page1, QRectF(500, 400, 20, 20), TextAnnotationIcon::Comment, "Alice", "Question", "Is this pole height correct?", false);

    result.document = builder.build();
    return result;
}

void ToolChestTest::stampText()
{
    PDFCustomStamp stamp = createStamp();
    const QDateTime dateTime(QDate(2026, 3, 14), QTime(9, 30));

    QCOMPARE(PDFCustomStampLibrary::expandText("{author} - {company}", stamp, "Gremlin", dateTime), QString("Gremlin - Test Lighting Company"));
    QVERIFY(PDFCustomStampLibrary::expandText("{date}", stamp, "Gremlin", dateTime) == QLocale().toString(dateTime.date(), QLocale::ShortFormat));
    QVERIFY(PDFCustomStampLibrary::expandText("{time}", stamp, "Gremlin", dateTime) == QLocale().toString(dateTime.time(), QLocale::ShortFormat));

    // Line with the company is left out, when there is no company
    QCOMPARE(PDFCustomStampLibrary::getLines(stamp, "Gremlin", dateTime).size(), 3);
    stamp.company.clear();
    const QStringList lines = PDFCustomStampLibrary::getLines(stamp, "Gremlin", dateTime);
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines.front(), QString("By Gremlin"));

    // More lines make the stamp higher, width is the width of the stamp
    const QSizeF size2 = PDFCustomStampLibrary::getSize(stamp, "Gremlin", dateTime);
    stamp.company = QStringLiteral("Company");
    const QSizeF size3 = PDFCustomStampLibrary::getSize(stamp, "Gremlin", dateTime);
    QCOMPARE(size2.width(), 216.0);
    QVERIFY(size3.height() > size2.height());

    // Preview has the size of the stamp at the scale and something is drawn
    const QImage preview = PDFCustomStampLibrary::renderPreview(stamp, "Gremlin", dateTime, 2.0);
    QCOMPARE(preview.size(), (size3 * 2.0).toSize());
    QVERIFY(countOpaquePixels(preview) > preview.width() * preview.height() / 2);
}

void ToolChestTest::stampJson()
{
    PDFCustomStamps stamps = PDFCustomStampLibrary::getDefaultStamps();
    QVERIFY(stamps.size() >= 5);
    stamps.push_back(createStamp());

    bool ok = false;
    const PDFCustomStamps readStamps = PDFCustomStampLibrary::fromJson(PDFCustomStampLibrary::toJson(stamps), &ok);
    QVERIFY(ok);
    QVERIFY(readStamps == stamps);
    QVERIFY(!readStamps.back().getLogoImage().isNull());

    // Not a file of the stamps
    PDFCustomStampLibrary::fromJson("{\"type\":\"something\"}", &ok);
    QVERIFY(!ok);
    PDFCustomStampLibrary::fromJson("garbage", &ok);
    QVERIFY(!ok);

    // Invalid stamps are skipped, invalid logo is removed
    const QByteArray data = R"({"type":"PDF4QT-Stamps","version":1,"stamps":[{"id":"","name":"No id"},{"id":"A","name":"Valid","logo":"bm90IGFuIGltYWdl"}]})";
    const PDFCustomStamps filtered = PDFCustomStampLibrary::fromJson(data, &ok);
    QVERIFY(ok);
    QCOMPARE(filtered.size(), size_t(1));
    QCOMPARE(filtered.front().name, QString("Valid"));
    QVERIFY(filtered.front().logo.isEmpty());

    // Identifiers are unique
    QVERIFY(PDFCustomStampLibrary::createId() != PDFCustomStampLibrary::createId());
}

void ToolChestTest::stampLoadAndSave()
{
    const QString fileName = m_temporaryDirectory.filePath("stamps/stamps.json");

    // Default stamps, when nothing has been saved yet
    QVERIFY(PDFCustomStampLibrary::load(fileName) == PDFCustomStampLibrary::getDefaultStamps());

    PDFCustomStamps stamps = { createStamp() };
    QVERIFY(PDFCustomStampLibrary::save(stamps, fileName));
    QVERIFY(PDFCustomStampLibrary::load(fileName) == stamps);

    // The user can delete all stamps
    QVERIFY(PDFCustomStampLibrary::save({ }, fileName));
    QVERIFY(PDFCustomStampLibrary::load(fileName).empty());
}

void ToolChestTest::stampAnnotation()
{
    TestDocument test = createTestDocument();
    const PDFCustomStamp stamp = createStamp();
    const QDateTime dateTime(QDate(2026, 3, 14), QTime(9, 30));
    const QSizeF size = PDFCustomStampLibrary::getSize(stamp, "Gremlin", dateTime);

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference annotationReference = PDFCustomStampLibrary::createAnnotation(&builder, test.page2, QPointF(400, 300), stamp, "Gremlin", dateTime);
    QVERIFY(annotationReference.isValid());

    // Appearance stream of the stamp is kept, when the appearance streams are updated
    const PDFDocument created = builder.build();
    const PDFDictionary* dictionary = created.getDictionaryFromObject(created.getObjectByReference(annotationReference));
    QVERIFY(dictionary);
    const PDFObject appearance = created.getObject(created.getDictionaryFromObject(dictionary->get("AP"))->get("N"));
    builder.updateAnnotationAppearanceStreams(annotationReference);
    PDFDocument document = writeAndRead(builder.build());
    QVERIFY(document.getCatalog());

    const std::vector<PDFObjectReference> annotations = getAnnotations(document, 1);
    QCOMPARE(annotations.size(), size_t(1));
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), annotations.front());
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    QVERIFY(annotation->getContents().contains("REVIEWED"));
    QVERIFY(annotation->getContents().contains("Test Lighting Company"));
    QCOMPARE(annotation->asMarkupAnnotation()->getWindowTitle(), QString("Gremlin"));
    QCOMPARE(annotation->asMarkupAnnotation()->getSubject(), stamp.name);

    const QRectF rectangle = annotation->getRectangle();
    QVERIFY(qAbs(rectangle.center().x() - 400) < 0.01);
    QVERIFY(qAbs(rectangle.center().y() - 300) < 0.01);
    QVERIFY(qAbs(rectangle.width() - size.width()) < 0.01);
    QVERIFY(qAbs(rectangle.height() - size.height()) < 0.01);

    const PDFDictionary* readDictionary = document.getDictionaryFromObject(document.getObjectByReference(annotations.front()));
    QCOMPARE(readDictionary->get("Name").getString(), QByteArray("PDF4QT_TestReviewed"));
    const PDFObject& readAppearance = document.getObject(document.getDictionaryFromObject(readDictionary->get("AP"))->get("N"));
    QVERIFY(readAppearance.isStream());
    QVERIFY(appearance.isStream());
    QCOMPARE(readAppearance.getStream()->getContent()->size(), appearance.getStream()->getContent()->size());

    // The stamp is drawn by the appearance stream (logo is an image of the form)
    PDFToolChestItem item = PDFToolChest::createItem(&document, annotations, QString());
    QVERIFY(item.isValid());
    QCOMPARE(item.name, stamp.name);
    const QImage image = PDFToolChest::renderItem(item, QSize(400, 200));
    QVERIFY(countOpaquePixels(image) > image.width() * image.height() / 2);
}

void ToolChestTest::stampAnnotationOnRotatedPage()
{
    TestDocument test = createTestDocument(PageRotation::Rotate90);
    const PDFCustomStamp stamp = createStamp();
    const QDateTime dateTime(QDate(2026, 3, 14), QTime(9, 30));
    const QSizeF size = PDFCustomStampLibrary::getSize(stamp, "Gremlin", dateTime);

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference annotationReference = PDFCustomStampLibrary::createAnnotation(&builder, test.page2, QPointF(400, 300), stamp, "Gremlin", dateTime, 90);
    const PDFDocument document = builder.build();

    // The stamp is upright on the screen - its rectangle on the page is transposed
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), annotationReference);
    QVERIFY(annotation);
    QVERIFY(qAbs(annotation->getRectangle().width() - size.height()) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().height() - size.width()) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().center().x() - 400) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().center().y() - 300) < 0.01);
}

void ToolChestTest::stampFontAfterUndo()
{
    // A stamp placed after the undo of another stamp gets the same object numbers
    // (both are created from the same document), so the font of its appearance stream
    // has the reference of the font of the undone stamp

    // The offscreen platform of Windows has no fonts of the system (Qt no longer ships fonts),
    // so the text of the stamp would be drawn without a font. The font of the resources of
    // Pdf4QtLibCore is used for the Helvetica of the stamps.
    static const int fontId = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/liberation-fonts-ttf/LiberationSans-Regular.ttf"));
    const QStringList families = QFontDatabase::applicationFontFamilies(fontId);
    if (!families.isEmpty())
    {
        QFont::insertSubstitution(QStringLiteral("Helvetica"), families.front());
    }
    PDFDocumentBuilder baseBuilder;
    const PDFObjectReference page = baseBuilder.appendPage(QRectF(0, 0, 612, 792));
    const PDFDocument baseDocument = baseBuilder.build();

    auto placeStamp = [&](const QString& title, PDFObjectReference* fontReference)
    {
        PDFCustomStamp stamp = createStamp();
        stamp.title = title;
        stamp.logo.clear();
        PDFDocumentBuilder builder(&baseDocument);
        const PDFObjectReference annotation = PDFCustomStampLibrary::createAnnotation(&builder, page, QPointF(300, 400), stamp, "Author", QDateTime(QDate(2026, 1, 2), QTime(10, 0)), 0);
        PDFDocument document = builder.build();

        // The first font of the normal appearance stream
        const PDFDictionary* annotationDictionary = document.getDictionaryFromObject(document.getObjectByReference(annotation));
        const PDFDictionary* appearanceDictionary = annotationDictionary ? document.getDictionaryFromObject(annotationDictionary->get("AP")) : nullptr;
        const PDFObject& normalAppearance = appearanceDictionary ? document.getObject(appearanceDictionary->get("N")) : PDFObject();
        std::vector<const PDFDictionary*> resources;
        if (normalAppearance.isStream())
        {
            resources.push_back(document.getDictionaryFromObject(normalAppearance.getStream()->getDictionary()->get("Resources")));
        }
        for (size_t i = 0; i < resources.size() && !fontReference->isValid(); ++i)
        {
            if (!resources[i])
            {
                continue;
            }
            if (const PDFDictionary* fonts = document.getDictionaryFromObject(resources[i]->get("Font")))
            {
                for (size_t j = 0; j < fonts->getCount() && !fontReference->isValid(); ++j)
                {
                    if (fonts->getValue(j).isReference())
                    {
                        *fontReference = fonts->getValue(j).getReference();
                    }
                }
            }
            // Fonts of the forms painted by the appearance stream
            if (const PDFDictionary* xobjects = document.getDictionaryFromObject(resources[i]->get("XObject")))
            {
                for (size_t j = 0; j < xobjects->getCount(); ++j)
                {
                    const PDFObject& xobject = document.getObject(xobjects->getValue(j));
                    if (xobject.isStream())
                    {
                        resources.push_back(document.getDictionaryFromObject(xobject.getStream()->getDictionary()->get("Resources")));
                    }
                }
            }
        }
        return document;
    };

    PDFObjectReference firstFont;
    PDFObjectReference secondFont;
    PDFDocument firstDocument = placeStamp("APPROVED", &firstFont);
    PDFDocument secondDocument = placeStamp("REJECTED WITH COMMENTS", &secondFont);
    QVERIFY(firstFont.isValid());
    QCOMPARE(secondFont, firstFont);

    // The font cache keeps the fonts over the changes of the annotations, but not the font,
    // whose objects were replaced (the stamp showed the text of the undone stamp)
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    fontCache.setDocument(PDFModifiedDocument(&firstDocument, nullptr, PDFModifiedDocument::Reset));
    const PDFFontPointer first = fontCache.getFont(PDFObject::createReference(firstFont), "F1");
    QVERIFY(first);
    QCOMPARE(fontCache.getFont(PDFObject::createReference(firstFont), "F1"), first);

    PDFDocument undoneDocument = baseDocument;
    fontCache.setDocument(PDFModifiedDocument(&undoneDocument, nullptr, PDFModifiedDocument::Annotation));
    fontCache.setDocument(PDFModifiedDocument(&secondDocument, nullptr, PDFModifiedDocument::Annotation));
    const PDFFontPointer second = fontCache.getFont(PDFObject::createReference(secondFont), "F1");
    QVERIFY(second);
    QVERIFY(second != first);

    // A change, which keeps the objects of the font, keeps the font in the cache
    PDFDocumentBuilder noteBuilder(&secondDocument);
    noteBuilder.createAnnotationText(page, QRectF(10, 10, 20, 20), TextAnnotationIcon::Note, "Author", QString(), "Note", false);
    PDFDocument noteDocument = noteBuilder.build();
    fontCache.setDocument(PDFModifiedDocument(&noteDocument, nullptr, PDFModifiedDocument::Annotation));
    QCOMPARE(fontCache.getFont(PDFObject::createReference(secondFont), "F1"), second);
}

void ToolChestTest::customStampNames()
{
    QVERIFY(PDFCustomStampLibrary::isCustomStampName("PDF4QT_Reviewed"));
    QVERIFY(PDFCustomStampLibrary::isCustomStampName("#ApprovedByJohn"));
    QVERIFY(!PDFCustomStampLibrary::isCustomStampName("Approved"));
    QVERIFY(!PDFCustomStampLibrary::isCustomStampName("Draft"));
    QVERIFY(!PDFCustomStampLibrary::isCustomStampName("TopSecret"));
    QVERIFY(!PDFCustomStampLibrary::isCustomStampName(QByteArray()));
}

void ToolChestTest::toolChestItemWithoutReplies()
{
    TestDocument test = createTestDocument();

    PDFToolChestItem item = PDFToolChest::createItem(&test.document, { test.cloud }, QString());
    QVERIFY(item.isValid());
    QCOMPARE(item.name, QString("Pole Move"));

    // Reply is not saved
    PDFAnnotationManipulator::SerializedAnnotations serialized = PDFAnnotationManipulator::deserializeAnnotations(item.data);
    QVERIFY(serialized.isValid());
    QCOMPARE(serialized.annotations.size(), size_t(1));
    for (const PDFObjectReference& reference : serialized.document.getCatalog()->getPage(0)->getAnnotations())
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&serialized.document.getStorage(), reference);
        QVERIFY(annotation);
        QVERIFY(!annotation->asMarkupAnnotation() || !annotation->asMarkupAnnotation()->getInReplyTo().isValid());
    }
    QVERIFY(qAbs(serialized.boundingRectangle.width() - 100) < 5.0);
    QVERIFY(qAbs(PDFToolChest::getBoundingRectangle(item).center().x() - 250) < 2.5);

    // Names
    QCOMPARE(PDFToolChest::createItem(&test.document, { test.cloud }, "  Standard cloud ").name, QString("Standard cloud"));
    QCOMPARE(PDFToolChest::getDefaultName(&test.document, { test.cloud, test.note }), QString("Pole Move (+1)"));
    QVERIFY(!PDFToolChest::createItem(&test.document, { }, QString()).isValid());
    QVERIFY(!PDFToolChest::createItem(nullptr, { test.cloud }, QString()).isValid());
    QVERIFY(PDFToolChest::getBoundingRectangle(PDFToolChestItem()).isNull());
}

void ToolChestTest::toolChestPlaceItem()
{
    TestDocument test = createTestDocument();
    PDFToolChestItem item = PDFToolChest::createItem(&test.document, { test.cloud, test.note }, "Pair");
    QVERIFY(item.isValid());

    const QRectF boundingRectangle = PDFToolChest::getBoundingRectangle(item);
    PDFDocumentBuilder builder(&test.document);
    const std::vector<PDFObjectReference> placed = PDFToolChest::placeItem(&builder, test.page2, QPointF(100, 100), item, "Gremlin");
    QCOMPARE(placed.size(), size_t(2));
    PDFDocument document = writeAndRead(builder.build());

    // Placed on the second page around the point, with the author
    QRectF placedRectangle;
    int clouds = 0;
    for (const PDFObjectReference& reference : getAnnotations(document, 1))
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), reference);
        QVERIFY(annotation);
        if (annotation->getType() == AnnotationType::Popup)
        {
            continue;
        }

        placedRectangle = placedRectangle.united(annotation->getRectangle());
        QCOMPARE(annotation->asMarkupAnnotation()->getWindowTitle(), QString("Gremlin"));
        if (annotation->getType() == AnnotationType::Square)
        {
            ++clouds;
            QCOMPARE(annotation->getContents(), QString("Move the pole 5 ft north"));
        }
    }
    QCOMPARE(clouds, 1);
    QVERIFY(qAbs(placedRectangle.center().x() - 100) < 2.5);
    QVERIFY(qAbs(placedRectangle.center().y() - 100) < 2.5);
    QVERIFY(qAbs(placedRectangle.width() - boundingRectangle.width()) < 2.5);

    // Original annotations on the first page are not changed
    QCOMPARE(getAnnotations(document, 0).size(), getAnnotations(test.document, 0).size());

    // Invalid data
    QVERIFY(PDFToolChest::placeItem(&builder, test.page2, QPointF(), PDFToolChestItem(), "Gremlin").empty());
}

void ToolChestTest::toolChestRenderItem()
{
    TestDocument test = createTestDocument();
    PDFToolChestItem item = PDFToolChest::createItem(&test.document, { test.cloud }, QString());

    const QImage image = PDFToolChest::renderItem(item, QSize(100, 100));
    QVERIFY(!image.isNull());
    QVERIFY(image.width() <= 100 && image.height() <= 100);
    QVERIFY(image.width() == 100 || image.height() == 100);

    // Cloud has a red border and a yellow fill
    int red = 0;
    int yellow = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        for (int x = 0; x < image.width(); ++x)
        {
            const QColor color = image.pixelColor(x, y);
            if (color.alpha() > 200 && color.red() > 200 && color.green() < 80 && color.blue() < 80)
            {
                ++red;
            }
            if (color.alpha() > 200 && color.red() > 200 && color.green() > 200 && color.blue() < 80)
            {
                ++yellow;
            }
        }
    }
    QVERIFY(red > 50);
    QVERIFY(yellow > 500);

    QVERIFY(PDFToolChest::renderItem(PDFToolChestItem(), QSize(100, 100)).isNull());
    QVERIFY(PDFToolChest::renderItem(item, QSize()).isNull());
}

void ToolChestTest::toolChestJson()
{
    TestDocument test = createTestDocument();
    PDFToolChestItems items = { PDFToolChest::createItem(&test.document, { test.cloud }, "Cloud"),
                                PDFToolChest::createItem(&test.document, { test.note }, "Note") };

    bool ok = false;
    const PDFToolChestItems readItems = PDFToolChest::fromJson(PDFToolChest::toJson(items), &ok);
    QVERIFY(ok);
    QCOMPARE(readItems.size(), size_t(2));
    QCOMPARE(readItems[0].id, items[0].id);
    QCOMPARE(readItems[1].name, QString("Note"));
    QCOMPARE(readItems[1].data, items[1].data);

    // Items with data, which are not annotations, are skipped
    const QByteArray data = R"({"type":"PDF4QT-ToolChest","version":1,"items":[{"id":"x","name":"Bad","data":"bm90IGEgcGRm"}]})";
    QVERIFY(PDFToolChest::fromJson(data, &ok).empty());
    QVERIFY(ok);
    PDFToolChest::fromJson("{\"type\":\"PDF4QT-Stamps\"}", &ok);
    QVERIFY(!ok);

    // Files
    const QString fileName = m_temporaryDirectory.filePath("toolchest/toolchest.json");
    QVERIFY(PDFToolChest::load(fileName).empty());
    QVERIFY(PDFToolChest::save(items, fileName));
    QCOMPARE(PDFToolChest::load(fileName).size(), size_t(2));
}

/// Draw widget with the annotation manager and the tool manager, tool chest
/// with its own files
struct ToolChestFixture
{
    PDFDocumentPointer document;
    PDFCMSManager cms{ nullptr };
    PDFProgress progress{ nullptr };
    PDFWidget widget{ &cms, RendererEngine::QPainter, nullptr };
    PDFWidgetAnnotationManager annotations{ widget.getDrawWidgetProxy(), nullptr };
    std::array<QAction, 10> actions;
    PDFToolManager tools{ widget.getDrawWidgetProxy(),
        { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
          &actions[6], &actions[7], &actions[8], &actions[9] }, nullptr, &widget };
    std::unique_ptr<pdfviewer::PDFToolChestWidget> toolChest;
    int modifications = 0;

    explicit ToolChestFixture(PDFDocument initialDocument, const QString& directory) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        toolChest.reset(new pdfviewer::PDFToolChestWidget(widget.getDrawWidgetProxy(), &tools, nullptr,
                                                          QDir(directory).filePath("toolchest.json"),
                                                          QDir(directory).filePath("stamps.json"),
                                                          QDir(directory).filePath("estimate-library.json"),
                                                          QDir(directory).filePath("sequences.json")));
        apply(PDFModifiedDocument(document, nullptr));

        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, [this](PDFModifiedDocument modified)
        {
            ++modifications;
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
    }

    ~ToolChestFixture()
    {
        tools.setActiveTool(nullptr);
        toolChest.reset();
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setToolManager(nullptr);
        widget.setAnnotationManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
        toolChest->setDocument(modified);
    }
};

void ToolChestTest::widgetShowsAssemblies()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();

    // Empty library: a hint, which can't be selected
    QVERIFY(toolChest->getEstimateLibrary().isEmpty());
    QCOMPARE(toolChest->getAssembliesListWidget()->count(), 1);
    QCOMPARE(toolChest->getAssembliesListWidget()->item(0)->flags(), Qt::NoItemFlags);

    // The library is saved next to the tool chest and listed with the unit prices
    QSignalSpy changedSpy(toolChest, &pdfviewer::PDFToolChestWidget::estimateLibraryChanged);
    PDFEstimateLibrary library = PDFEstimateLibrary::createExample();
    QVERIFY(toolChest->setEstimateLibrary(library));
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(PDFEstimateLibrary::load(QDir(directory.path()).filePath("estimate-library.json")), library);
    QCOMPARE(toolChest->getAssembliesListWidget()->count(), int(library.assemblies.size()));
    QListWidgetItem* first = toolChest->getAssembliesListWidget()->item(0);
    QCOMPARE(first->data(Qt::UserRole).toString(), library.assemblies.front().id);
    QVERIFY(first->text().startsWith("SL1 - "));
    QVERIFY(first->text().endsWith(" / ea"));
    QVERIFY(first->toolTip().contains("LED area light"));
    QVERIFY(first->toolTip().contains("Labor: 5 hr per ea"));

    // A change of the file made in another window is shown
    library.assemblies.pop_back();
    QVERIFY(PDFEstimateLibrary::save(library, QDir(directory.path()).filePath("estimate-library.json")));
    QTRY_COMPARE(toolChest->getAssembliesListWidget()->count(), int(library.assemblies.size()));
    QVERIFY(changedSpy.count() >= 2);
}

void ToolChestTest::widgetSavesAndPlacesMarkups()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    const PDFObjectReference cloud = test.cloud;
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();

    // Nothing is selected
    QVERIFY(toolChest->getItems().empty());
    QVERIFY(!toolChest->getAddButton()->isEnabled());
    QVERIFY(!toolChest->addSelectedMarkups());

    // Selected cloud is saved (also to the file)
    fixture.annotations.setSelectedAnnotations({ cloud });
    QVERIFY(toolChest->getAddButton()->isEnabled());
    QVERIFY(toolChest->addSelectedMarkups());
    QCOMPARE(toolChest->getItems().size(), size_t(1));
    QCOMPARE(toolChest->getItemsListWidget()->count(), 1);
    QCOMPARE(toolChest->getItemsListWidget()->item(0)->text(), QString("Pole Move"));
    QVERIFY(!toolChest->getItemsListWidget()->item(0)->icon().isNull());
    QCOMPARE(PDFToolChest::load(QDir(directory.path()).filePath("toolchest.json")).size(), size_t(1));

    // Item is placed on the second page by the placing tool
    QVERIFY(toolChest->activateItem(0));
    QCOMPARE(fixture.tools.getActiveTool(), toolChest->getPlaceTool());
    QCOMPARE(toolChest->getPlaceTool()->getName(), QString("Pole Move"));
    const std::vector<PDFObjectReference> placed = toolChest->getPlaceTool()->placeMarkup(1, QPointF(400, 300));
    QVERIFY(!placed.empty());
    QCOMPARE(fixture.modifications, 1);

    const std::vector<PDFObjectReference> pageAnnotations = getAnnotations(*fixture.document, 1);
    QCOMPARE(pageAnnotations.size(), placed.size());
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&fixture.document->getStorage(), placed.front());
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Square);
    QVERIFY(qAbs(annotation->getRectangle().center().x() - 400) < 2.5);

    // A new tool chest reads the saved items
    pdfviewer::PDFToolChestWidget secondToolChest(fixture.widget.getDrawWidgetProxy(), nullptr, nullptr,
                                                  QDir(directory.path()).filePath("toolchest.json"),
                                                  QDir(directory.path()).filePath("stamps.json"));
    QCOMPARE(secondToolChest.getItems().size(), size_t(1));
    QVERIFY(!secondToolChest.activateItem(0)); // no document
}

void ToolChestTest::widgetMeasuresByScaleOfSheet()
{
    auto createMeasure = [](PDFReal feetPerPoint)
    {
        auto addFormat = [](PDFObjectFactory& factory, const char* key, const char* unit, PDFReal conversion)
        {
            factory.beginDictionaryItem(key);
            factory.beginArray();
            factory.beginDictionary();
            factory.beginDictionaryItem("U");
            factory << QString::fromLatin1(unit);
            factory.endDictionaryItem();
            factory.beginDictionaryItem("C");
            factory << conversion;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endArray();
            factory.endDictionaryItem();
        };

        PDFObjectFactory factory;
        factory.beginDictionary();
        addFormat(factory, "X", "ft", feetPerPoint);
        addFormat(factory, "D", "ft", 1.0);
        addFormat(factory, "A", "sq ft", 1.0);
        factory.endDictionary();
        return factory.takeObject();
    };

    QTemporaryDir directory;
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 792, 612));
    builder.appendPage(QRectF(0, 0, 792, 612));
    const PDFObjectReference trench = builder.createAnnotationLine(page, QRectF(0, 0, 792, 612), QPointF(100, 100), QPointF(200, 100), 1.0, Qt::red, Qt::blue,
                                                                   "Alice", "Trench", "50 ft", AnnotationLineEnding::None, AnnotationLineEnding::None);
    setEntry(builder, trench, "IT", PDFObject::createName("LineDimension"));
    setEntry(builder, trench, "Measure", createMeasure(0.5));
    builder.updateAnnotationAppearanceStreams(trench);

    ToolChestFixture fixture(builder.build(), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();
    QVERIFY(toolChest->addMarkups({ trench }));
    QSignalSpy messageSpy(toolChest, &pdfviewer::PDFToolChestWidget::statusMessageRequested);

    // Only the first sheet has a scale, twice as large as the scale of the saved markup
    toolChest->setMeasureProvider([&](PDFInteger pageIndex, QPointF) { return pageIndex == 0 ? createMeasure(1.0) : PDFObject(); });

    QVERIFY(toolChest->activateItem(0));
    std::vector<PDFObjectReference> placed = toolChest->getPlaceTool()->placeMarkup(0, QPointF(400, 300));
    QCOMPARE(placed.size(), size_t(1));
    QCOMPARE(messageSpy.count(), 0);
    PDFMarkupsListItems items = PDFMarkupsList::collect(fixture.document.data());
    QCOMPARE(items.size(), size_t(2));
    QCOMPARE(items[0].length, 50.0);
    QCOMPARE(items[1].length, 100.0);
    QCOMPARE(PDFAnnotation::parse(&fixture.document->getStorage(), placed.front())->getContents(), QString("100 ft"));

    // The scale of the tool is used on a sheet without a scale, the user is told about it
    QVERIFY(toolChest->activateItem(0));
    placed = toolChest->getPlaceTool()->placeMarkup(1, QPointF(400, 300));
    QCOMPARE(placed.size(), size_t(1));
    QCOMPARE(messageSpy.count(), 1);
    QVERIFY(messageSpy.front().front().toString().contains("no scale"));
    items = PDFMarkupsList::collect(fixture.document.data());
    QCOMPARE(items.size(), size_t(3));
    QCOMPARE(items[2].length, 50.0);
}

void ToolChestTest::widgetPlacesStamp()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();

    // Default stamps are offered
    QCOMPARE(toolChest->getStamps().size(), PDFCustomStampLibrary::getDefaultStamps().size());
    QCOMPARE(toolChest->getStampsListWidget()->count(), int(toolChest->getStamps().size()));

    QSignalSpy stampsChanged(toolChest, &pdfviewer::PDFToolChestWidget::stampsChanged);
    toolChest->setStamps({ createStamp() });
    QCOMPARE(stampsChanged.count(), 1);
    QCOMPARE(toolChest->getStampsListWidget()->count(), 1);
    QVERIFY(PDFCustomStampLibrary::load(QDir(directory.path()).filePath("stamps.json")) == toolChest->getStamps());

    // Actions of the stamp menu
    QObject parent;
    const QList<QAction*> actions = toolChest->createStampActions(&parent);
    QCOMPARE(actions.size(), 1);
    QCOMPARE(actions.front()->text(), QString("Reviewed (Test)"));
    QVERIFY(actions.front()->isEnabled());

    actions.front()->trigger();
    QCOMPARE(fixture.tools.getActiveTool(), toolChest->getPlaceTool());

    // The preview of a stamp stays upright on a page rotated by 90 degrees (the stamp is
    // placed upright), it is not stretched to the rotated rectangle
    const QSizeF stampSize = PDFCustomStampLibrary::getSize(createStamp(), PDFAuthorSettings::getAuthorName(), QDateTime::currentDateTime());
    QTransform rotatedPage;
    rotatedPage.rotate(90);
    rotatedPage.scale(2.0, -2.0);
    const QRectF uprightOutline = toolChest->getPlaceTool()->getPreviewOutline(rotatedPage).boundingRect();
    QVERIFY(qAbs(uprightOutline.width() - stampSize.width() * 2.0) < 0.01);
    QVERIFY(qAbs(uprightOutline.height() - stampSize.height() * 2.0) < 0.01);

    // Markups of the tool chest are rotated together with the page
    toolChest->getPlaceTool()->setMarkup("Rotated", toolChest->getPlaceTool()->getCreator(), QImage(), stampSize, false);
    const QRectF rotatedOutline = toolChest->getPlaceTool()->getPreviewOutline(rotatedPage).boundingRect();
    QVERIFY(qAbs(rotatedOutline.width() - stampSize.height() * 2.0) < 0.01);
    QVERIFY(qAbs(rotatedOutline.height() - stampSize.width() * 2.0) < 0.01);
    const std::vector<PDFObjectReference> placed = toolChest->getPlaceTool()->placeMarkup(0, QPointF(600, 100));
    QCOMPARE(placed.size(), size_t(1));

    PDFAnnotationPtr annotation = PDFAnnotation::parse(&fixture.document->getStorage(), placed.front());
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    QCOMPARE(annotation->asMarkupAnnotation()->getSubject(), QString("Reviewed (Test)"));
    QVERIFY(qAbs(annotation->getRectangle().center().x() - 600) < 0.01);

    // Invalid index
    QVERIFY(!toolChest->activateStamp(5));
    QVERIFY(!toolChest->activateStamp(-1));
}

void ToolChestTest::widgetEditsItems()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    const PDFObjectReference cloud = test.cloud;
    const PDFObjectReference note = test.note;
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();

    QVERIFY(toolChest->addMarkups({ cloud }, "Cloud"));
    QVERIFY(toolChest->addMarkups({ note }, "Note"));
    QVERIFY(!toolChest->addMarkups({ }, "Nothing"));
    QCOMPARE(toolChest->getItems().size(), size_t(2));

    toolChest->renameItem(0, "  Standard Cloud ");
    QCOMPARE(toolChest->getItems()[0].name, QString("Standard Cloud"));
    toolChest->renameItem(0, "   ");
    QCOMPARE(toolChest->getItems()[0].name, QString("Standard Cloud"));

    toolChest->moveItem(0, +1);
    QCOMPARE(toolChest->getItems()[0].name, QString("Note"));
    QCOMPARE(toolChest->getItemsListWidget()->item(1)->text(), QString("Standard Cloud"));
    toolChest->moveItem(0, -1);
    QCOMPARE(toolChest->getItems()[0].name, QString("Note"));

    // Export, removal and import (items, which exist, are not added twice)
    const QString exportFileName = QDir(directory.path()).filePath("exported.json");
    QVERIFY(toolChest->exportItems(exportFileName));
    toolChest->removeItem(0);
    QCOMPARE(toolChest->getItems().size(), size_t(1));
    QCOMPARE(toolChest->importItems(exportFileName), 1);
    QCOMPARE(toolChest->getItems().size(), size_t(2));
    QCOMPARE(toolChest->importItems(exportFileName), 0);
    QCOMPARE(toolChest->importItems(QDir(directory.path()).filePath("missing.json")), -1);

    // Bluebeam tool set: readable tools are added (once), the others are reported
    const QString toolSetFileName = QDir(directory.path()).filePath("lighting.btx");
    {
        QFile toolSetFile(toolSetFileName);
        QVERIFY(toolSetFile.open(QFile::WriteOnly));
        toolSetFile.write("<?xml version=\"1.0\" encoding=\"utf-8\"?>\r\n<BluebeamRevuToolSet Version=\"1\"><Title>Lighting</Title>"
                          "<ToolChestItem Version=\"1\"><Name>Pole Cloud</Name><Type>Bluebeam.PDF.Annotations.AnnotationPolygon</Type><Raw>");
        toolSetFile.write(PDFBluebeam::encodeData("<</IT/PolygonCloud/Vertices[0 0 50 0 50 50 0 50]/C[1 0 0]>>"));
        toolSetFile.write("</Raw></ToolChestItem><ToolChestItem Version=\"1\"><Name>Broken</Name><Type>Bluebeam.PDF.Annotations.AnnotationPolygon</Type><Raw>00</Raw></ToolChestItem>"
                          "</BluebeamRevuToolSet>");
    }
    const size_t countBeforeToolSet = toolChest->getItems().size();
    QCOMPARE(toolChest->importItems(toolSetFileName), 1);
    QCOMPARE(toolChest->getLastSkippedTools(), QStringList({ "Broken" }));
    QCOMPARE(toolChest->getItems().size(), countBeforeToolSet + 1);
    QCOMPARE(toolChest->getItems().back().name, QString("Pole Cloud"));
    QCOMPARE(toolChest->importItems(toolSetFileName), 0);
    toolChest->removeItem(int(toolChest->getItems().size()) - 1);
    QCOMPARE(toolChest->getItems().size(), countBeforeToolSet);
    QCOMPARE(PDFToolChest::load(QDir(directory.path()).filePath("toolchest.json")).size(), size_t(2));

    // Second panel (another tab of the editor) shares the files: its changes start from
    // the current files, so neither panel overwrites the items added by the other one
    pdfviewer::PDFToolChestWidget secondToolChest(fixture.widget.getDrawWidgetProxy(), nullptr, nullptr,
                                                  QDir(directory.path()).filePath("toolchest.json"),
                                                  QDir(directory.path()).filePath("stamps.json"));
    QCOMPARE(secondToolChest.getItems().size(), size_t(2));
    QVERIFY(toolChest->addMarkups({ cloud }, "Added in the first tab"));
    secondToolChest.renameItem(0, "Renamed in the second tab");
    const PDFToolChestItems savedItems = PDFToolChest::load(QDir(directory.path()).filePath("toolchest.json"));
    QCOMPARE(savedItems.size(), size_t(3));
    QCOMPARE(savedItems[0].name, QString("Renamed in the second tab"));
    QCOMPARE(savedItems[2].name, QString("Added in the first tab"));
    QCOMPARE(secondToolChest.getItems().size(), size_t(3));

    // The first panel shows the change of the second one (file watcher), and its next
    // change keeps it
    QTRY_COMPARE(toolChest->getItems()[0].name, QString("Renamed in the second tab"));
    QVERIFY(toolChest->addMarkups({ note }, "Added again in the first tab"));
    QCOMPARE(PDFToolChest::load(QDir(directory.path()).filePath("toolchest.json")).size(), size_t(4));
    QCOMPARE(PDFToolChest::load(QDir(directory.path()).filePath("toolchest.json"))[0].name, QString("Renamed in the second tab"));
}

void ToolChestTest::stampDialog()
{
    QTemporaryDir directory;
    pdfviewer::PDFCustomStampDialog dialog({ createStamp() }, nullptr);
    QCOMPARE(dialog.getCurrentIndex(), 0);
    QCOMPARE(dialog.getNameEdit()->text(), QString("Reviewed (Test)"));
    QCOMPARE(dialog.getWidthSpinBox()->value(), 3.0);
    QVERIFY(!dialog.getPreviewLabel()->pixmap().isNull());

    // Editing changes the stamp
    dialog.getTitleEdit()->setText("CHECKED");
    Q_EMIT dialog.getTitleEdit()->textEdited("CHECKED");
    dialog.getTextEdit()->setPlainText("{author}");
    dialog.getWidthSpinBox()->setValue(4.0);
    QCOMPARE(dialog.getStamps().front().title, QString("CHECKED"));
    QCOMPARE(dialog.getStamps().front().text, QString("{author}"));
    QCOMPARE(dialog.getStamps().front().width, 288.0);

    // New stamp takes the company and the logo of the current stamp
    dialog.addStamp();
    QCOMPARE(dialog.getStamps().size(), size_t(2));
    QCOMPARE(dialog.getCurrentIndex(), 1);
    QCOMPARE(dialog.getStamps()[1].company, QString("Test Lighting Company"));
    QVERIFY(!dialog.getStamps()[1].logo.isEmpty());
    QVERIFY(dialog.getStamps()[1].id != dialog.getStamps()[0].id);

    dialog.duplicateStamp();
    QCOMPARE(dialog.getStamps().size(), size_t(3));
    QCOMPARE(dialog.getListWidget()->count(), 3);
    dialog.moveStamp(-1);
    QCOMPARE(dialog.getCurrentIndex(), 1);
    dialog.removeStamp();
    dialog.removeStamp();
    QCOMPARE(dialog.getStamps().size(), size_t(1));

    // Logo: large images are scaled down, other files are refused
    dialog.removeLogo();
    QVERIFY(dialog.getStamps().front().logo.isEmpty());
    QImage logo(1920, 772, QImage::Format_ARGB32);
    logo.fill(QColor(0, 90, 160, 200));
    const QString logoFileName = QDir(directory.path()).filePath("logo.png");
    QVERIFY(logo.save(logoFileName));
    QVERIFY(dialog.setLogoFromFile(logoFileName));
    QCOMPARE(dialog.getStamps().front().getLogoImage().width(), 600);
    QVERIFY(!dialog.setLogoFromFile(QDir(directory.path()).filePath("missing.png")));

    dialog.setColor(QColor(Qt::darkGreen));
    QCOMPARE(dialog.getStamps().front().color, QColor(Qt::darkGreen));

    // Export and import (a stamp with the same identifier is replaced)
    const QString fileName = QDir(directory.path()).filePath("stamps.json");
    QVERIFY(dialog.exportStamps(fileName));
    QCOMPARE(dialog.importStamps(fileName), 1);
    QCOMPARE(dialog.getStamps().size(), size_t(1));
    PDFCustomStamps otherStamps = PDFCustomStampLibrary::getDefaultStamps();
    QVERIFY(PDFCustomStampLibrary::save(otherStamps, fileName));
    QCOMPARE(dialog.importStamps(fileName), int(otherStamps.size()));
    QCOMPARE(dialog.getStamps().size(), otherStamps.size() + 1);
    QCOMPARE(dialog.importStamps(QDir(directory.path()).filePath("missing.json")), -1);
}

PDFSequence ToolChestTest::createPoleSequence()
{
    PDFSequence sequence;
    sequence.id = QStringLiteral("TestPoles");
    sequence.name = QStringLiteral("Pole Tag (Test)");
    sequence.prefix = QStringLiteral("P");
    sequence.shape = PDFSequence::Shape::Circle;
    sequence.color = QColor(198, 40, 40);
    return sequence;
}

QStringList ToolChestTest::getTagLabels(const PDFDocument& document, const QString& sequenceId, PDFInteger pageIndex)
{
    QStringList labels;
    for (const PDFSequenceLibrary::Tag& tag : PDFSequenceLibrary::findTags(&document, sequenceId, pageIndex))
    {
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), tag.annotation);
        labels << (annotation ? annotation->getContents() : QString());
    }
    return labels;
}

void ToolChestTest::sequenceLabels()
{
    PDFSequence sequence = createPoleSequence();
    QCOMPARE(PDFSequenceLibrary::getLabel(sequence, 1), QString("P1"));
    QCOMPARE(PDFSequenceLibrary::getLabel(sequence, 12), QString("P12"));

    sequence.digits = 3;
    sequence.suffix = QStringLiteral("-A");
    QCOMPARE(PDFSequenceLibrary::getLabel(sequence, 7), QString("P007-A"));
    QCOMPARE(PDFSequenceLibrary::getLabel(sequence, 1234), QString("P1234-A"));
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 0), QString("000"));

    // Letters: bijective base 26
    sequence.prefix.clear();
    sequence.suffix.clear();
    sequence.digits = 1;
    sequence.format = PDFSequence::NumberFormat::UpperLetters;
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 1), QString("A"));
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 26), QString("Z"));
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 27), QString("AA"));
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 52), QString("AZ"));
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 702), QString("ZZ"));
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 703), QString("AAA"));
    sequence.format = PDFSequence::NumberFormat::LowerLetters;
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 3), QString("c"));

    // Zero can't be a letter
    QCOMPARE(PDFSequenceLibrary::formatNumber(sequence, 0), QString("0"));
}

void ToolChestTest::sequenceJson()
{
    PDFSequence sequence = createPoleSequence();
    sequence.suffix = QStringLiteral("x");
    sequence.start = 10;
    sequence.step = 2;
    sequence.digits = 2;
    sequence.format = PDFSequence::NumberFormat::LowerLetters;
    sequence.shape = PDFSequence::Shape::Hexagon;
    sequence.scope = PDFSequence::Scope::Page;
    sequence.fontSize = 14.0;
    sequence.filled = false;

    PDFSequence invalid;
    invalid.name = QStringLiteral("No identifier");

    bool ok = false;
    const PDFSequences sequences = PDFSequenceLibrary::fromJson(PDFSequenceLibrary::toJson({ sequence, invalid }), &ok);
    QVERIFY(ok);
    QCOMPARE(sequences.size(), size_t(1));
    QVERIFY(sequences.front() == sequence);

    // Values out of range are corrected
    QJsonObject object = sequence.toJson();
    object["step"] = -5;
    object["digits"] = 50;
    object["fontSize"] = 1000.0;
    object["shape"] = "star";
    const PDFSequence corrected = PDFSequence::fromJson(object);
    QCOMPARE(corrected.step, PDFInteger(1));
    QCOMPARE(corrected.digits, 9);
    QCOMPARE(corrected.fontSize, 72.0);
    QCOMPARE(corrected.shape, PDFSequence::Shape::Circle);

    PDFSequenceLibrary::fromJson("{\"type\":\"PDF4QT-ToolChest\"}", &ok);
    QVERIFY(!ok);

    // Missing file gives the default tags, the user can delete all of them
    QTemporaryDir directory;
    const QString fileName = QDir(directory.path()).filePath("sequences.json");
    QCOMPARE(PDFSequenceLibrary::load(fileName).size(), PDFSequenceLibrary::getDefaultSequences().size());
    QVERIFY(PDFSequenceLibrary::save({ sequence }, fileName));
    QVERIFY(PDFSequenceLibrary::load(fileName) == PDFSequences({ sequence }));
    QVERIFY(PDFSequenceLibrary::save({ }, fileName));
    QVERIFY(PDFSequenceLibrary::load(fileName).empty());

    for (const PDFSequence& defaultSequence : PDFSequenceLibrary::getDefaultSequences())
    {
        QVERIFY(defaultSequence.isValid());
    }
}

void ToolChestTest::sequenceShapes()
{
    PDFSequence sequence = createPoleSequence();
    for (PDFSequence::Shape shape : { PDFSequence::Shape::None, PDFSequence::Shape::Box, PDFSequence::Shape::RoundedBox,
                                      PDFSequence::Shape::Circle, PDFSequence::Shape::Hexagon, PDFSequence::Shape::Diamond })
    {
        sequence.shape = shape;
        const QSizeF shortSize = PDFSequenceLibrary::getSize(sequence, "P1");
        const QSizeF longSize = PDFSequenceLibrary::getSize(sequence, "P1000");
        QVERIFY(shortSize.width() > 5.0 && shortSize.height() > 5.0);
        QVERIFY(longSize.width() > shortSize.width());

        const QImage image = PDFSequenceLibrary::renderPreview(sequence, "P1", 4.0);
        QCOMPARE(image.size(), (shortSize * 4.0).toSize());
        QVERIFY(countOpaquePixels(image) > 0);

        // Text is drawn in the color of the tag in the middle
        bool hasTextColor = false;
        const QImage converted = image.convertToFormat(QImage::Format_ARGB32);
        for (int x = 0; x < converted.width() && !hasTextColor; ++x)
        {
            const QColor color = converted.pixelColor(x, converted.height() / 2);
            hasTextColor = color.alpha() == 255 && color.red() > 150 && color.green() < 90;
        }
        QVERIFY(hasTextColor);
    }

    sequence.shape = PDFSequence::Shape::Circle;
    const QSizeF circle = PDFSequenceLibrary::getSize(sequence, "P1");
    QCOMPARE(circle.width(), circle.height());

    // Larger text gives a larger tag
    sequence.fontSize = 20.0;
    QVERIFY(PDFSequenceLibrary::getSize(sequence, "P1").width() > circle.width() * 1.8);

    // White background hides the lines below the tag
    sequence.filled = true;
    const QImage filled = PDFSequenceLibrary::renderPreview(sequence, "P1", 2.0);
    sequence.filled = false;
    const QImage transparent = PDFSequenceLibrary::renderPreview(sequence, "P1", 2.0);
    QVERIFY(countOpaquePixels(filled) > countOpaquePixels(transparent));

    // Point inside of the circle below its border (border is 2 pt = 4 px, the text
    // is in the middle) is white or transparent
    const QColor filledColor = filled.convertToFormat(QImage::Format_ARGB32).pixelColor(filled.width() / 2, 9);
    const QColor transparentColor = transparent.convertToFormat(QImage::Format_ARGB32).pixelColor(transparent.width() / 2, 9);
    QCOMPARE(filledColor, QColor(Qt::white));
    QCOMPARE(transparentColor.alpha(), 0);
}

void ToolChestTest::sequenceAnnotation()
{
    TestDocument test = createTestDocument();
    const PDFSequence sequence = createPoleSequence();

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference annotationReference = PDFSequenceLibrary::createAnnotation(&builder, test.page2, QPointF(400, 300), sequence, 7, "Gremlin");
    QVERIFY(annotationReference.isValid());

    // Appearance stream of the tag is kept, when the appearance streams are updated
    builder.updateAnnotationAppearanceStreams(annotationReference);
    PDFDocument document = writeAndRead(builder.build());
    QVERIFY(document.getCatalog());

    const std::vector<PDFObjectReference> annotations = getAnnotations(document, 1);
    QCOMPARE(annotations.size(), size_t(1));
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), annotations.front());
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Stamp);
    QCOMPARE(annotation->getContents(), QString("P7"));
    QCOMPARE(annotation->asMarkupAnnotation()->getWindowTitle(), QString("Gremlin"));
    QCOMPARE(annotation->asMarkupAnnotation()->getSubject(), sequence.name);

    const QSizeF size = PDFSequenceLibrary::getSize(sequence, "P7");
    const QRectF rectangle = annotation->getRectangle();
    QVERIFY(qAbs(rectangle.center().x() - 400) < 0.01);
    QVERIFY(qAbs(rectangle.center().y() - 300) < 0.01);
    QVERIFY(qAbs(rectangle.width() - size.width()) < 0.01);
    QVERIFY(qAbs(rectangle.height() - size.height()) < 0.01);

    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(annotations.front()));
    const PDFObject& form = document.getObject(document.getDictionaryFromObject(dictionary->get("AP"))->get("N"));
    QVERIFY(form.isStream());

    // Text is drawn as outlines, the appearance has no font (fonts of an undone
    // change with the same object numbers can still be in the font cache of a viewer)
    const PDFDictionary* resources = document.getDictionaryFromObject(form.getStream()->getDictionary()->get("Resources"));
    const PDFDictionary* fonts = resources ? document.getDictionaryFromObject(resources->get("Font")) : nullptr;
    QVERIFY(!fonts || fonts->getCount() == 0);

    // The tag is found with its number also in the written document
    const std::vector<PDFSequenceLibrary::Tag> tags = PDFSequenceLibrary::findTags(&document, sequence.id);
    QCOMPARE(tags.size(), size_t(1));
    QCOMPARE(tags.front().number, PDFInteger(7));
    QCOMPARE(tags.front().pageIndex, PDFInteger(1));
    QVERIFY(PDFSequenceLibrary::findTags(&document, sequence.id, 0).empty());
    QVERIFY(PDFSequenceLibrary::findTags(&document, "OtherSequence").empty());

    // The tag is drawn by its appearance stream
    PDFToolChestItem item = PDFToolChest::createItem(&document, annotations, QString());
    QVERIFY(item.isValid());
    const QImage image = PDFToolChest::renderItem(item, QSize(200, 200));
    QVERIFY(countOpaquePixels(image) > image.width() * image.height() / 3);
}

void ToolChestTest::sequenceAnnotationOnRotatedPage()
{
    TestDocument test = createTestDocument(PageRotation::Rotate90);
    PDFSequence sequence = createPoleSequence();
    sequence.shape = PDFSequence::Shape::Box;
    const QSizeF size = PDFSequenceLibrary::getSize(sequence, "P1000");
    QVERIFY(size.width() > size.height() * 1.5);

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference annotationReference = PDFSequenceLibrary::createAnnotation(&builder, test.page2, QPointF(400, 300), sequence, 1000, "Gremlin", 90);
    const PDFDocument document = builder.build();

    // The tag is upright on the screen - its rectangle on the page is transposed
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), annotationReference);
    QVERIFY(annotation);
    QVERIFY(qAbs(annotation->getRectangle().width() - size.height()) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().height() - size.width()) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().center().x() - 400) < 0.01);
    QVERIFY(qAbs(annotation->getRectangle().center().y() - 300) < 0.01);
}

void ToolChestTest::sequenceNextNumber()
{
    TestDocument test = createTestDocument();
    PDFSequence sequence = createPoleSequence();
    PDFSequence other = createPoleSequence();
    other.id = QStringLiteral("Other");

    QCOMPARE(PDFSequenceLibrary::getNextNumber(&test.document, sequence, 0), PDFInteger(1));
    QCOMPARE(PDFSequenceLibrary::getNextNumber(nullptr, sequence, 0), PDFInteger(1));

    PDFDocumentBuilder builder(&test.document);
    PDFSequenceLibrary::createAnnotation(&builder, test.page1, QPointF(100, 100), sequence, 1, "Gremlin");
    const PDFObjectReference second = PDFSequenceLibrary::createAnnotation(&builder, test.page2, QPointF(100, 100), sequence, 2, "Gremlin");
    PDFSequenceLibrary::createAnnotation(&builder, test.page1, QPointF(200, 100), other, 40, "Gremlin");
    PDFDocument document = builder.build();

    // Numbers continue over the pages, tags of other sequences are ignored
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 0), PDFInteger(3));
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 1), PDFInteger(3));
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, other, 0), PDFInteger(41));

    // Each sheet starts again
    sequence.scope = PDFSequence::Scope::Page;
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 0), PDFInteger(2));
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 1), PDFInteger(3));
    sequence.scope = PDFSequence::Scope::Document;

    // Step and a start above the existing numbers
    sequence.step = 10;
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 0), PDFInteger(12));
    sequence.step = 1;
    sequence.start = 100;
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 0), PDFInteger(100));
    sequence.start = 1;

    // A deleted tag (or an undo) gives its number back
    builder.removeAnnotation(test.page2, second);
    document = builder.build();
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 0), PDFInteger(2));
}

void ToolChestTest::sequenceRenumber()
{
    TestDocument test = createTestDocument();
    PDFSequence sequence = createPoleSequence();

    PDFDocumentBuilder builder(&test.document);
    PDFSequenceLibrary::createAnnotation(&builder, test.page1, QPointF(100, 100), sequence, 1, "Gremlin");
    PDFSequenceLibrary::createAnnotation(&builder, test.page1, QPointF(200, 100), sequence, 5, "Gremlin");
    PDFSequenceLibrary::createAnnotation(&builder, test.page2, QPointF(100, 100), sequence, 2, "Gremlin");
    PDFSequenceLibrary::createAnnotation(&builder, test.page2, QPointF(300, 100), sequence, 5, "Gremlin");
    const PDFDocument original = builder.build();
    QCOMPARE(getTagLabels(original, sequence.id), QStringList({ "P1", "P5", "P2", "P5" }));

    // Gaps and duplicates are removed, the order of the numbers is kept
    sequence.digits = 2;
    QCOMPARE(PDFSequenceLibrary::renumber(&builder, sequence), 4);
    PDFDocument document = writeAndRead(builder.build());
    QCOMPARE(getTagLabels(document, sequence.id), QStringList({ "P01", "P03", "P02", "P04" }));
    QCOMPARE(PDFSequenceLibrary::getNextNumber(&document, sequence, 0), PDFInteger(5));

    // Tags keep their centers
    const std::vector<PDFSequenceLibrary::Tag> tags = PDFSequenceLibrary::findTags(&document, sequence.id, 1);
    QCOMPARE(tags.size(), size_t(2));
    QVERIFY(qAbs(tags.back().rectangle.center().x() - 300) < 0.01);
    QVERIFY(qAbs(tags.back().rectangle.center().y() - 100) < 0.01);

    // Each sheet starts again
    PDFDocumentBuilder pageBuilder(&original);
    sequence.digits = 1;
    sequence.scope = PDFSequence::Scope::Page;
    QCOMPARE(PDFSequenceLibrary::renumber(&pageBuilder, sequence), 4);
    QCOMPARE(getTagLabels(pageBuilder.build(), sequence.id), QStringList({ "P1", "P2", "P1", "P2" }));

    // Nothing to renumber
    PDFDocumentBuilder emptyBuilder(&test.document);
    QCOMPARE(PDFSequenceLibrary::renumber(&emptyBuilder, sequence), 0);
}

void ToolChestTest::sequenceCopies()
{
    TestDocument test = createTestDocument();
    PDFSequence sequence = createPoleSequence();

    PDFDocumentBuilder builder(&test.document);
    const PDFObjectReference first = PDFSequenceLibrary::createAnnotation(&builder, test.page1, QPointF(100, 100), sequence, 1, "Gremlin", 90);
    const PDFObjectReference second = PDFSequenceLibrary::createAnnotation(&builder, test.page1, QPointF(200, 100), sequence, 2, "Gremlin");
    PDFAnnotationManipulator::transformAnnotation(&builder, second, QTransform::fromScale(2.0, 2.0));
    const PDFDocument original = builder.build();
    const QSizeF firstSize = PDFSequenceLibrary::findTags(&original, sequence.id).front().rectangle.size();
    const QSizeF secondSize = PDFSequenceLibrary::findTags(&original, sequence.id).back().rectangle.size();

    // Copies have the next numbers in their order, the original tags keep theirs
    PDFDocumentBuilder copyBuilder(&original);
    std::vector<PDFObjectReference> copies = { PDFAnnotationManipulator::copyAnnotation(&copyBuilder, first, test.page1),
                                               PDFAnnotationManipulator::copyAnnotation(&copyBuilder, second, test.page1),
                                               PDFAnnotationManipulator::copyAnnotation(&copyBuilder, first, test.page2) };
    QCOMPARE(PDFSequenceLibrary::renumberCopies(&copyBuilder, copies, { sequence }), 3);
    const PDFDocument document = writeAndRead(copyBuilder.build());
    QCOMPARE(getTagLabels(document, sequence.id), QStringList({ "P1", "P2", "P3", "P4", "P5" }));

    // Size, center and rotation are kept
    const std::vector<PDFSequenceLibrary::Tag> tags = PDFSequenceLibrary::findTags(&document, sequence.id);
    QVERIFY(qAbs(tags[2].rectangle.width() - firstSize.width()) < 1.0);
    QVERIFY(qAbs(tags[2].rectangle.center().x() - 100.0) < 0.01);
    QVERIFY(qAbs(tags[3].rectangle.width() - secondSize.width()) < 2.0);
    QVERIFY(qAbs(tags[3].rectangle.center().x() - 400.0) < 0.01);
    const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(tags[2].annotation));
    const PDFDictionary* appearance = document.getDictionaryFromObject(dictionary->get("AP"));
    const PDFObject form = document.getObject(appearance->get("N"));
    PDFDocumentDataLoaderDecorator loader(&document);
    const QTransform matrix = loader.readMatrixFromDictionary(form.getStream()->getDictionary(), "Matrix", QTransform());
    QVERIFY(qAbs(matrix.m11()) < 0.001);
    QVERIFY(qAbs(matrix.m12() - 1.0) < 0.001);

    // A free number is kept (cut and paste), as well as a number of another sheet, when each sheet starts again
    PDFDocumentBuilder movedBuilder(&original);
    PDFObjectReference moved = PDFAnnotationManipulator::copyAnnotation(&movedBuilder, first, test.page2);
    movedBuilder.removeAnnotation(test.page1, first);
    QCOMPARE(PDFSequenceLibrary::renumberCopies(&movedBuilder, { moved }, { sequence }), 0);

    PDFDocumentBuilder pageBuilder(&original);
    moved = PDFAnnotationManipulator::copyAnnotation(&pageBuilder, first, test.page2);
    sequence.scope = PDFSequence::Scope::Page;
    QCOMPARE(PDFSequenceLibrary::renumberCopies(&pageBuilder, { moved }, { sequence }), 0);

    // The style of an unknown sequence is not known
    sequence.scope = PDFSequence::Scope::Document;
    QCOMPARE(PDFSequenceLibrary::renumberCopies(&pageBuilder, { moved }, { }), 0);
    QCOMPARE(PDFSequenceLibrary::renumberCopies(&pageBuilder, { moved }, { sequence }), 1);
}

void ToolChestTest::widgetPlacesSequence()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    const PDFObjectReference page2 = test.page2;
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();

    // Default tags are offered
    QCOMPARE(toolChest->getSequences().size(), PDFSequenceLibrary::getDefaultSequences().size());
    QCOMPARE(toolChest->getSequencesListWidget()->count(), int(toolChest->getSequences().size()));
    QVERIFY(!toolChest->getSequencesListWidget()->item(0)->icon().isNull());

    toolChest->setSequences({ createPoleSequence() });
    QCOMPARE(toolChest->getSequencesListWidget()->count(), 1);
    QVERIFY(PDFSequenceLibrary::load(QDir(directory.path()).filePath("sequences.json")) == toolChest->getSequences());
    QCOMPARE(toolChest->getSequencesListWidget()->item(0)->text(), QString("Pole Tag (Test) - next P1"));

    // Each click places the next number, the tool stays active
    QVERIFY(toolChest->activateSequence(0));
    PDFPlaceMarkupTool* tool = toolChest->getPlaceTool();
    QCOMPARE(fixture.tools.getActiveTool(), tool);
    QVERIFY(tool->isRepeated());
    QCOMPARE(tool->getName(), QString("P1"));
    QCOMPARE(tool->placeMarkup(0, QPointF(100, 100)).size(), size_t(1));
    QCOMPARE(tool->getName(), QString("P2"));
    QCOMPARE(tool->placeMarkup(0, QPointF(200, 100)).size(), size_t(1));
    QCOMPARE(tool->placeMarkup(1, QPointF(300, 100)).size(), size_t(1));
    QCOMPARE(fixture.modifications, 3);
    QCOMPARE(getTagLabels(*fixture.document, "TestPoles"), QStringList({ "P1", "P2", "P3" }));
    QCOMPARE(tool->getName(), QString("P4"));
    QCOMPARE(toolChest->getSequencesListWidget()->item(0)->text(), QString("Pole Tag (Test) - next P4"));

    // Undo (a document without the last tag) gives the number back
    const std::vector<PDFSequenceLibrary::Tag> tags = PDFSequenceLibrary::findTags(fixture.document.get(), "TestPoles");
    PDFDocumentBuilder builder(fixture.document.get());
    builder.removeAnnotation(page2, tags.back().annotation);
    builder.removeAnnotation(fixture.document->getCatalog()->getPage(0)->getPageReference(), tags.front().annotation);
    fixture.document.reset(new PDFDocument(builder.build()));
    fixture.apply(PDFModifiedDocument(fixture.document, nullptr, PDFModifiedDocument::Annotation));
    QCOMPARE(tool->getName(), QString("P3"));
    QCOMPARE(toolChest->getNextLabel(0, 0), QString("P3"));

    // A change of the style is used for the next tag
    PDFSequence changed = createPoleSequence();
    changed.prefix = QStringLiteral("SL-");
    toolChest->setSequences({ changed });
    QCOMPARE(fixture.tools.getActiveTool(), tool);
    QCOMPARE(tool->getName(), QString("SL-3"));
    QCOMPARE(tool->placeMarkup(1, QPointF(400, 100)).size(), size_t(1));
    QCOMPARE(getTagLabels(*fixture.document, "TestPoles"), QStringList({ "P2", "SL-3" }));

    // Renumbering closes the gap of the deleted first tag
    QCOMPARE(toolChest->renumberSequence(0), 2);
    QCOMPARE(getTagLabels(*fixture.document, "TestPoles"), QStringList({ "SL-1", "SL-2" }));
    QCOMPARE(tool->getName(), QString("SL-3"));

    // Other markups of the tool chest are placed once again
    QVERIFY(toolChest->activateStamp(0));
    QVERIFY(!tool->isRepeated());

    // Removed tag stops its placing
    QVERIFY(toolChest->activateSequence(0));
    toolChest->removeSequence(0);
    QVERIFY(toolChest->getSequences().empty());
    QCOMPARE(fixture.tools.getActiveTool(), nullptr);
    QVERIFY(!toolChest->activateSequence(0));
    QCOMPARE(toolChest->renumberSequence(0), 0);

    // No document
    pdfviewer::PDFToolChestWidget secondToolChest(fixture.widget.getDrawWidgetProxy(), nullptr, nullptr,
                                                  QDir(directory.path()).filePath("toolchest.json"),
                                                  QDir(directory.path()).filePath("stamps.json"),
                                                  QDir(directory.path()).filePath("estimate-library.json"),
                                                  QDir(directory.path()).filePath("other-sequences.json"));
    QCOMPARE(secondToolChest.getSequences().size(), PDFSequenceLibrary::getDefaultSequences().size());
    QVERIFY(!secondToolChest.activateSequence(0));
}

void ToolChestTest::sequenceDialog()
{
    PDFSequence sequence = createPoleSequence();
    pdfviewer::PDFSequenceDialog dialog(sequence, nullptr);
    QVERIFY(dialog.getSequence() == sequence);
    QVERIFY(!dialog.getPreviewLabel()->pixmap().isNull());

    dialog.findChild<QLineEdit*>("prefixEdit")->setText("C");
    dialog.findChild<QLineEdit*>("suffixEdit")->setText("a");
    dialog.findChild<QSpinBox*>("startSpinBox")->setValue(5);
    dialog.findChild<QSpinBox*>("stepSpinBox")->setValue(2);
    dialog.findChild<QSpinBox*>("digitsSpinBox")->setValue(2);
    QComboBox* shapeComboBox = dialog.findChild<QComboBox*>("shapeComboBox");
    shapeComboBox->setCurrentIndex(shapeComboBox->findData(int(PDFSequence::Shape::Hexagon)));
    QComboBox* scopeComboBox = dialog.findChild<QComboBox*>("scopeComboBox");
    scopeComboBox->setCurrentIndex(scopeComboBox->findData(int(PDFSequence::Scope::Page)));
    dialog.findChild<QDoubleSpinBox*>("fontSizeSpinBox")->setValue(14.0);
    dialog.findChild<QCheckBox*>("filledCheckBox")->setChecked(false);

    const PDFSequence edited = dialog.getSequence();
    QCOMPARE(edited.id, sequence.id);
    QCOMPARE(PDFSequenceLibrary::getLabel(edited, edited.start), QString("C05a"));
    QCOMPARE(edited.step, PDFInteger(2));
    QCOMPARE(edited.shape, PDFSequence::Shape::Hexagon);
    QCOMPARE(edited.scope, PDFSequence::Scope::Page);
    QCOMPARE(edited.fontSize, 14.0);
    QVERIFY(!edited.filled);

    // Digits are used only for the numbers, not for the letters
    QComboBox* formatComboBox = dialog.findChild<QComboBox*>("formatComboBox");
    formatComboBox->setCurrentIndex(formatComboBox->findData(int(PDFSequence::NumberFormat::UpperLetters)));
    QVERIFY(!dialog.findChild<QSpinBox*>("digitsSpinBox")->isEnabled());
    QCOMPARE(PDFSequenceLibrary::getLabel(dialog.getSequence(), 5), QString("CEa"));

    // A tag must have a name
    QPushButton* okButton = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    QVERIFY(okButton->isEnabled());
    dialog.findChild<QLineEdit*>("nameEdit")->setText("  ");
    QVERIFY(!okButton->isEnabled());
}

void ToolChestTest::clicksOnMoreSheets()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();
    toolChest->setSequences({ createPoleSequence() });
    QVERIFY(toolChest->activateSequence(0));

    auto click = [&fixture](PDFInteger pageIndex, QPointF pagePoint)
    {
        fixture.widget.getDrawWidgetProxy()->goToPage(pageIndex);
        const PDFWidgetSnapshot snapshot = fixture.widget.getDrawWidgetProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        QVERIFY(item);
        const QPoint position = item->pageToDeviceMatrix.map(pagePoint).toPoint();
        PDFWidgetTool* tool = fixture.tools.getActiveTool();
        QVERIFY(tool);
        QMouseEvent move(QEvent::MouseMove, position, position, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        tool->mouseMoveEvent(&fixture.widget, &move);
        QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        tool->mousePressEvent(&fixture.widget, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        tool->mouseReleaseEvent(&fixture.widget, &release);
    };

    // The tag was not placed on the second sheet, the tool waited for the first one
    click(0, QPointF(100, 100));
    QCOMPARE(fixture.modifications, 1);
    click(1, QPointF(100, 100));
    QCOMPARE(fixture.modifications, 2);
    click(0, QPointF(200, 100));
    QCOMPARE(fixture.modifications, 3);
    QCOMPARE(PDFSequenceLibrary::findTags(fixture.document.get(), "TestPoles").size(), size_t(3));
}

void ToolChestTest::damagedFileIsKept()
{
    QTemporaryDir directory;
    const QByteArray damaged("{ \"stamps\": [ { \"name\": \"Half writ");

    for (const QString& name : { QString("toolchest.json"), QString("stamps.json"), QString("sequences.json") })
    {
        const QString fileName = QDir(directory.path()).filePath(name);
        QFile file(fileName);
        QVERIFY(file.open(QFile::WriteOnly));
        file.write(damaged);
        file.close();
    }

    // The files are written again, the damaged ones are kept next to them
    QVERIFY(PDFToolChest::save({ }, QDir(directory.path()).filePath("toolchest.json")));
    QVERIFY(PDFCustomStampLibrary::save({ createStamp() }, QDir(directory.path()).filePath("stamps.json")));
    QVERIFY(PDFSequenceLibrary::save({ createPoleSequence() }, QDir(directory.path()).filePath("sequences.json")));
    for (const QString& name : { QString("toolchest.json"), QString("stamps.json"), QString("sequences.json") })
    {
        QFile file(QDir(directory.path()).filePath(name + ".damaged"));
        QVERIFY2(file.open(QFile::ReadOnly), qPrintable(name));
        QCOMPARE(file.readAll(), damaged);
    }

    // A file, which can be read, is not copied
    QVERIFY(QFile::remove(QDir(directory.path()).filePath("stamps.json.damaged")));
    QVERIFY(PDFCustomStampLibrary::save({ }, QDir(directory.path()).filePath("stamps.json")));
    QVERIFY(!QFile::exists(QDir(directory.path()).filePath("stamps.json.damaged")));
}

void ToolChestTest::sequenceInRotatedView()
{
    QTemporaryDir directory;
    TestDocument test = createTestDocument();
    ToolChestFixture fixture(std::move(test.document), directory.path());
    pdfviewer::PDFToolChestWidget* toolChest = fixture.toolChest.get();
    PDFSequence sequence = createPoleSequence();
    sequence.shape = PDFSequence::Shape::Box;
    sequence.prefix = "LONGPREFIX-";
    toolChest->setSequences({ sequence });
    QVERIFY(toolChest->activateSequence(0));

    // A tag is wide in the view, so it is high on the page of a view turned by 90 degrees
    const std::vector<PDFObjectReference> normal = toolChest->getPlaceTool()->placeMarkup(0, QPointF(200, 200));
    fixture.widget.getDrawWidgetProxy()->performOperation(PDFDrawWidgetProxy::RotateRight);
    const std::vector<PDFObjectReference> rotated = toolChest->getPlaceTool()->placeMarkup(0, QPointF(200, 400));
    QCOMPARE(normal.size(), size_t(1));
    QCOMPARE(rotated.size(), size_t(1));
    const QRectF normalRectangle = PDFAnnotation::parse(&fixture.document->getStorage(), normal.front())->getRectangle();
    const QRectF rotatedRectangle = PDFAnnotation::parse(&fixture.document->getStorage(), rotated.front())->getRectangle();
    QVERIFY(normalRectangle.width() > normalRectangle.height());
    QVERIFY(rotatedRectangle.height() > rotatedRectangle.width());
}

QTEST_MAIN(ToolChestTest)

#include "tst_toolchesttest.moc"
