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

#include "pdfsheetreplace.h"
#include "pdfsheetreplacedialog.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfmeasure.h"
#include "pdfoptionalcontent.h"

#include <QtTest>
#include <QTimer>
#include <QAction>
#include <QPainter>
#include <QComboBox>
#include <QTableWidget>
#include <QSettings>
#include <QStandardPaths>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRandomGenerator>

#include <functional>
#include <memory>

/// Tests of the replacement of the sheets by a new revision (PDFSheetReplace),
/// of its dialog (PDFSheetReplaceDialog) and of the ribbon action of the editor
class SheetReplaceTest : public QObject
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
    void cleanupTestCase();
    void transform();
    void transformRotated();
    void replaceMovesMarkups();
    void replaceWithoutMovingMarkups();
    void alignmentModes();
    void viewports();
    void pageSizeAndRotation();
    void layers();
    void layersOfHiddenBaseState();
    void drawingAnnotations();
    void inlineAnnotations();
    void pairs();
    void invalidPairs();
    void writeAndRead();
    void dialog();
    void ribbonAction();

private:
    /// Shift of the drawing of the revision (points of the painter, right and down),
    /// multiple of the pixel at 100 ppi, so the alignment finds it exactly
    static constexpr qreal SHIFT_X = 36.0;
    static constexpr qreal SHIFT_Y = 18.0;

    struct Sheet
    {
        QSizeF size = QSizeF(1224, 792);
        QPointF shift;
        bool extraSquare = false;
        int seed = 1;
    };

    /// Draws a drawing with a lot of distinct lines (so it can be aligned)
    static void drawPlan(QPainter* painter, const Sheet& sheet);
    static pdf::PDFDocument createDocument(const std::vector<Sheet>& sheets, const QStringList& labels = QStringList());
    static pdf::PDFDocument addLabels(const pdf::PDFDocument& document, const QStringList& labels);
    static pdf::PDFObject createMeasure();

    /// Document with markups: a square, an ink, a text note with a popup, a line,
    /// a scale region of the user and a viewport of the drawing on the first sheet
    static pdf::PDFDocument createMarkedDocument(const pdf::PDFDocument& document);

    static QRectF getAnnotationRect(const pdf::PDFDocument* document, pdf::PDFObjectReference annotation);
    static QByteArray getContent(const pdf::PDFDocument* document, pdf::PDFInteger pageIndex);
    static std::vector<pdf::PDFViewport> getViewports(const pdf::PDFDocument* document, pdf::PDFInteger pageIndex);
    static void compareRects(const QRectF& actual, const QRectF& expected, qreal tolerance);
    static QString writeDocument(const QTemporaryDir& directory, const QString& name, const pdf::PDFDocument& document);
    static pdf::PDFDocument readDocument(const QString& fileName);
    static void handleNextModalWidget(std::function<void(QWidget*)> function);

    template<typename T>
    static T* child(QWidget* widget, const char* name)
    {
        T* result = widget->findChild<T*>(QString::fromLatin1(name));
        if (!result)
        {
            qWarning() << "Widget" << name << "not found";
        }
        return result;
    }

    QTemporaryDir m_directory;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

void SheetReplaceTest::drawPlan(QPainter* painter, const Sheet& sheet)
{
    painter->save();
    painter->translate(sheet.shift);
    QRandomGenerator generator(quint32(sheet.seed));
    painter->setPen(QPen(Qt::black, 1.5));
    painter->setBrush(Qt::NoBrush);
    // Drawing has always the same size, so the sheets of other sizes show the same drawing
    const qreal width = 1224.0 - 120.0;
    const qreal height = 792.0 - 120.0;
    for (int i = 0; i < 160; ++i)
    {
        const QPointF start(40.0 + generator.bounded(width), 40.0 + generator.bounded(height));
        const QPointF end = start + QPointF(generator.bounded(80.0) - 40.0, generator.bounded(80.0) - 40.0);
        painter->drawLine(start, end);
    }
    for (int i = 0; i < 30; ++i)
    {
        painter->drawEllipse(QPointF(40.0 + generator.bounded(width), 40.0 + generator.bounded(height)), 4.0, 4.0);
    }
    painter->drawRect(QRectF(30, 30, width + 20, height + 20));
    if (sheet.extraSquare)
    {
        painter->fillRect(QRectF(300, 300, 60, 60), Qt::black);
    }
    painter->restore();
}

pdf::PDFDocument SheetReplaceTest::createDocument(const std::vector<Sheet>& sheets, const QStringList& labels)
{
    pdf::PDFDocumentBuilder builder;
    for (const Sheet& sheet : sheets)
    {
        pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.beginNewPage(QRectF(QPointF(0, 0), sheet.size));
        drawPlan(painter, sheet);
        contentBuilder.end(painter);
    }
    pdf::PDFDocument document = builder.build();
    return labels.isEmpty() ? document : addLabels(document, labels);
}

pdf::PDFDocument SheetReplaceTest::addLabels(const pdf::PDFDocument& document, const QStringList& labels)
{
    pdf::PDFDocumentBuilder builder(&document);
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();
    for (int i = 0; i < labels.size(); ++i)
    {
        factory << pdf::PDFInteger(i);
        factory.beginDictionary();
        factory.beginDictionaryItem("P");
        factory << labels[i];
        factory.endDictionaryItem();
        factory.endDictionary();
    }
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    return builder.build();
}

pdf::PDFObject SheetReplaceTest::createMeasure()
{
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 10 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("NumberFormat");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("U");
    factory << QString("ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << 10.0 / 72.0;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("D");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("NumberFormat");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("U");
    factory << QString("ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << 1.0;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("A");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("NumberFormat");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("U");
    factory << QString("sq ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << 1.0;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    return factory.takeObject();
}

pdf::PDFDocument SheetReplaceTest::createMarkedDocument(const pdf::PDFDocument& document)
{
    pdf::PDFDocumentBuilder builder(&document);
    const pdf::PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
    builder.createAnnotationSquare(page, QRectF(200, 300, 100, 50), 2.0, Qt::yellow, Qt::red, "Reviewer", "Cloud", "Changed area");
    builder.createAnnotationInk(page, QPolygonF({ QPointF(400, 400), QPointF(450, 420), QPointF(500, 380) }), 2.0, Qt::blue, "Reviewer", "Ink", "Note");
    const pdf::PDFObjectReference text = builder.createAnnotationText(page, QRectF(600, 500, 24, 24), pdf::TextAnnotationIcon::Comment, "Reviewer", "Comment", "Check this", false);
    builder.createAnnotationPopup(page, text, QRectF(630, 400, 200, 100), false);
    builder.createAnnotationLine(page, QRectF(100, 100, 200, 20), QPointF(100, 110), QPointF(300, 110), 1.0, Qt::black, Qt::black, "Reviewer", "Line", "Length", pdf::AnnotationLineEnding::OpenArrow, pdf::AnnotationLineEnding::OpenArrow);

    const pdf::PDFObject measure = createMeasure();
    pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(0, 0, 1224, 792), "Old drawing", measure, false));
    pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(700, 100, 200, 150), "Detail 3", measure, true));
    return builder.build();
}

QRectF SheetReplaceTest::getAnnotationRect(const pdf::PDFDocument* document, pdf::PDFObjectReference annotation)
{
    const pdf::PDFDictionary* dictionary = document->getDictionaryFromObject(pdf::PDFObject::createReference(annotation));
    pdf::PDFDocumentDataLoaderDecorator loader(document);
    return dictionary ? loader.readRectangle(dictionary->get("Rect"), QRectF()) : QRectF();
}

QByteArray SheetReplaceTest::getContent(const pdf::PDFDocument* document, pdf::PDFInteger pageIndex)
{
    const pdf::PDFPage* page = document->getCatalog()->getPage(pageIndex);
    const pdf::PDFDictionary* pageDictionary = document->getDictionaryFromObject(pdf::PDFObject::createReference(page->getPageReference()));
    const pdf::PDFObject& contents = document->getObject(pageDictionary->get("Contents"));
    QByteArray content;
    if (contents.isStream())
    {
        content = document->getDecodedStream(contents.getStream());
    }
    else if (contents.isArray())
    {
        for (const pdf::PDFObject& item : *contents.getArray())
        {
            const pdf::PDFObject& stream = document->getObject(item);
            if (stream.isStream())
            {
                content += document->getDecodedStream(stream.getStream());
            }
        }
    }
    return content;
}

std::vector<pdf::PDFViewport> SheetReplaceTest::getViewports(const pdf::PDFDocument* document, pdf::PDFInteger pageIndex)
{
    const pdf::PDFPage* page = document->getCatalog()->getPage(pageIndex);
    return pdf::PDFViewport::parseViewports(&document->getStorage(), page->getViewports(&document->getStorage()));
}

void SheetReplaceTest::compareRects(const QRectF& actual, const QRectF& expected, qreal tolerance)
{
    const bool equal = qAbs(actual.left() - expected.left()) <= tolerance && qAbs(actual.top() - expected.top()) <= tolerance &&
                       qAbs(actual.right() - expected.right()) <= tolerance && qAbs(actual.bottom() - expected.bottom()) <= tolerance;
    if (!equal)
    {
        qWarning() << "Actual" << actual << "expected" << expected;
    }
    QVERIFY(equal);
}

QString SheetReplaceTest::writeDocument(const QTemporaryDir& directory, const QString& name, const pdf::PDFDocument& document)
{
    const QString fileName = directory.filePath(name);
    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        qWarning() << "Cannot write" << fileName;
    }
    return fileName;
}

pdf::PDFDocument SheetReplaceTest::readDocument(const QString& fileName)
{
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument document = reader.readFromFile(fileName);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        qWarning() << "Cannot read" << fileName << reader.getErrorMessage();
    }
    return document;
}

void SheetReplaceTest::handleNextModalWidget(std::function<void(QWidget*)> function)
{
    QTimer* timer = new QTimer();
    timer->setInterval(20);
    QObject::connect(timer, &QTimer::timeout, timer, [timer, function]()
    {
        if (QWidget* widget = QApplication::activeModalWidget())
        {
            timer->stop();
            timer->deleteLater();
            function(widget);
        }
    });
    timer->start();
}

void SheetReplaceTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the application are not touched by the test (without the name
    // of the organization QSettings can't read or write anything on Windows)
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Sheet Replace Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.filePath("settings"));
    QSettings().clear();
}

void SheetReplaceTest::cleanupTestCase()
{
    m_window.reset();
    QSettings().clear();
}

void SheetReplaceTest::transform()
{
    const pdf::PDFDocument document = createDocument({ Sheet() });
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);

    QVERIFY(pdf::PDFSheetReplace::createTransform(page, page, QPointF()).isIdentity());

    // Shift right and down on the displayed page is right and down in the page coordinates
    const QTransform shifted = pdf::PDFSheetReplace::createTransform(page, page, QPointF(10, 20));
    const QPointF point = shifted.map(QPointF(100, 100));
    QCOMPARE(point.x(), 110.0);
    QCOMPARE(point.y(), 80.0);
}

void SheetReplaceTest::transformRotated()
{
    // Old sheet is landscape, the new one is a portrait page rotated by 90 degrees,
    // so both are displayed as the same landscape sheet
    pdf::PDFDocument document = createDocument({ Sheet(), Sheet{ QSizeF(792, 1224) } });
    pdf::PDFDocumentBuilder builder(&document);
    builder.setPageRotation(document.getCatalog()->getPage(1)->getPageReference(), pdf::PageRotation::Rotate90);
    document = builder.build();

    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    const pdf::PDFPage* rotatedPage = document.getCatalog()->getPage(1);
    const QTransform transform = pdf::PDFSheetReplace::createTransform(page, rotatedPage, QPointF());

    // Top left corner of the displayed old page is the top left corner of the displayed rotated page
    const QPointF topLeft = transform.map(QPointF(0, 792));
    QVERIFY(qAbs(topLeft.x() - 0.0) < 1e-6 && qAbs(topLeft.y() - 0.0) < 1e-6);
    const QPointF topRight = transform.map(QPointF(1224, 792));
    QVERIFY(qAbs(topRight.x() - 0.0) < 1e-6 && qAbs(topRight.y() - 1224.0) < 1e-6);
}

void SheetReplaceTest::replaceMovesMarkups()
{
    const pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet(), Sheet{ QSizeF(1224, 792), QPointF(), false, 2 } }));
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } });

    const pdf::PDFPage* oldPage = original.getCatalog()->getPage(0);
    const std::vector<pdf::PDFObjectReference> annotations = oldPage->getAnnotations();
    QCOMPARE(annotations.size(), size_t(5));
    const QByteArray oldContent = getContent(&original, 0);
    const pdf::PDFDictionary* oldPageDictionary = original.getDictionaryFromObject(pdf::PDFObject::createReference(oldPage->getPageReference()));
    const pdf::PDFObject oldContentsObject = oldPageDictionary->get("Contents");
    QVERIFY(oldContentsObject.isReference());

    pdf::PDFSheetReplaceSettings settings;
    pdf::PDFSheetReplace sheetReplace(&original, &revision, settings);
    const QPointF shift = sheetReplace.findShift(pdf::PDFSheetReplacePair{ 0, 0 }, nullptr);
    QVERIFY2(qAbs(shift.x() - SHIFT_X) < 0.01 && qAbs(shift.y() - SHIFT_Y) < 0.01, qPrintable(QString("%1 %2").arg(shift.x()).arg(shift.y())));

    const pdf::PDFSheetReplaceResult result = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QVERIFY(result.document);
    QCOMPARE(result.getReplacedCount(), 1);
    QCOMPARE(result.pages.size(), size_t(1));
    QVERIFY(result.pages[0].alignmentError.isEmpty());
    QCOMPARE(result.pages[0].keptMarkupCount, 4);
    QCOMPARE(result.pages[0].movedMarkupCount, 4);
    QCOMPARE(result.pages[0].scaleRegionCount, 1);
    QVERIFY(qAbs(result.pages[0].shiftMM.x() - pdf::convertPDFPointToMM(SHIFT_X)) < 0.01);
    QVERIFY(result.flags.testFlag(pdf::PDFModifiedDocument::Reset));
    QCOMPARE(result.getKeptMarkupCount(), 4);

    const pdf::PDFDocument* document = result.document.data();
    QCOMPARE(document->getCatalog()->getPageCount(), size_t(2));

    // Page object stays, the content is the content of the revision
    const pdf::PDFPage* page = document->getCatalog()->getPage(0);
    QCOMPARE(page->getPageReference(), oldPage->getPageReference());
    QCOMPARE(getContent(document, 0), getContent(&revision, 0));
    QVERIFY(getContent(document, 0) != oldContent);
    QCOMPARE(getContent(document, 1), getContent(&original, 1));
    QCOMPARE(page->getAnnotations(), annotations);

    // Old content stream is removed
    QVERIFY(document->getObject(oldContentsObject).isNull());

    // Markups follow the drawing (right and down on the sheet = +x, -y in the page)
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        compareRects(getAnnotationRect(document, annotation), getAnnotationRect(&original, annotation).translated(SHIFT_X, -SHIFT_Y), 0.01);
    }

    // Viewport of the old drawing stays (the revision has none), the scale region moved
    const std::vector<pdf::PDFViewport> viewports = getViewports(document, 0);
    QCOMPARE(viewports.size(), size_t(2));
    compareRects(viewports[0].getBoundingBox(), QRectF(SHIFT_X, -SHIFT_Y, 1224, 792), 0.01);
    QVERIFY(viewports[1].isUserRegion());
    compareRects(viewports[1].getBoundingBox(), QRectF(700 + SHIFT_X, 100 - SHIFT_Y, 200, 150), 0.01);

    // Sheet replaced by itself is not changed
    pdf::PDFSheetReplace identity(&original, &original, settings);
    const pdf::PDFSheetReplaceResult identityResult = identity.replace({ pdf::PDFSheetReplacePair{ 1, 1 } });
    QVERIFY(identityResult.isSuccess());
    QCOMPARE(identityResult.pages[0].movedMarkupCount, 0);
    QVERIFY(identityResult.pages[0].transform.isIdentity());
}

void SheetReplaceTest::replaceWithoutMovingMarkups()
{
    const pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet() }));
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } });

    pdf::PDFSheetReplaceSettings settings;
    settings.moveMarkups = false;
    settings.keepScaleRegions = false;
    pdf::PDFSheetReplace sheetReplace(&original, &revision, settings);
    const pdf::PDFSheetReplaceResult result = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());
    QCOMPARE(result.pages[0].movedMarkupCount, 0);
    QCOMPARE(result.pages[0].keptMarkupCount, 4);
    QCOMPARE(result.pages[0].scaleRegionCount, 0);

    for (const pdf::PDFObjectReference& annotation : original.getCatalog()->getPage(0)->getAnnotations())
    {
        compareRects(getAnnotationRect(result.document.data(), annotation), getAnnotationRect(&original, annotation), 1e-6);
    }

    const std::vector<pdf::PDFViewport> viewports = getViewports(result.document.data(), 0);
    QCOMPARE(viewports.size(), size_t(1));
    QVERIFY(!viewports[0].isUserRegion());
}

void SheetReplaceTest::alignmentModes()
{
    const pdf::PDFDocument original = createDocument({ Sheet() });
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1296, 864), QPointF(SHIFT_X, SHIFT_Y), false, 1 } });

    pdf::PDFSheetReplaceSettings settings;
    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageOrigin;
    QCOMPARE(pdf::PDFSheetReplace(&original, &revision, settings).findShift(pdf::PDFSheetReplacePair{ 0, 0 }, nullptr), QPointF());

    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageCenter;
    QCOMPARE(pdf::PDFSheetReplace(&original, &revision, settings).findShift(pdf::PDFSheetReplacePair{ 0, 0 }, nullptr), QPointF(36, 36));

    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::Automatic;
    const QPointF shift = pdf::PDFSheetReplace(&original, &revision, settings).findShift(pdf::PDFSheetReplacePair{ 0, 0 }, nullptr);
    QVERIFY2(qAbs(shift.x() - SHIFT_X) < 0.01 && qAbs(shift.y() - SHIFT_Y) < 0.01, qPrintable(QString("%1 %2").arg(shift.x()).arg(shift.y())));

    // Missing page
    QString errorMessage;
    pdf::PDFSheetReplace(&original, &revision, settings).findShift(pdf::PDFSheetReplacePair{ 0, 5 }, &errorMessage);
    QVERIFY(!errorMessage.isEmpty());
}

void SheetReplaceTest::viewports()
{
    // Viewports of the new drawing replace the viewports of the old drawing,
    // scale regions of the user are kept after them (they take precedence)
    const pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet() }));
    pdf::PDFDocument revision = createDocument({ Sheet() });
    {
        pdf::PDFDocumentBuilder builder(&revision);
        const pdf::PDFObjectReference page = revision.getCatalog()->getPage(0)->getPageReference();
        pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(10, 10, 600, 700), "New plan", createMeasure(), false));
        revision = builder.build();
    }

    pdf::PDFSheetReplace sheetReplace(&original, &revision, pdf::PDFSheetReplaceSettings());
    const pdf::PDFSheetReplaceResult result = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());
    QVERIFY(result.pages[0].hasRevisionViewports);

    const std::vector<pdf::PDFViewport> viewports = getViewports(result.document.data(), 0);
    QCOMPARE(viewports.size(), size_t(2));
    QCOMPARE(viewports[0].getName(), QString("New plan"));
    QVERIFY(!viewports[0].isUserRegion());
    QCOMPARE(viewports[1].getName(), QString("Detail 3"));
    QVERIFY(viewports[1].isUserRegion());
    compareRects(viewports[1].getBoundingBox(), QRectF(700, 100, 200, 150), 0.01);
}

void SheetReplaceTest::pageSizeAndRotation()
{
    // Old sheet inherits the rotation from the page tree, the new sheet has another size
    pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet() }));
    {
        pdf::PDFDocumentBuilder builder(&original);
        const pdf::PDFDictionary* pageDictionary = original.getDictionaryFromObject(pdf::PDFObject::createReference(original.getCatalog()->getPage(0)->getPageReference()));
        const pdf::PDFObjectReference parent = pageDictionary->get("Parent").getReference();
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Rotate");
        factory << pdf::PDFInteger(90);
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(parent, factory.takeObject());
        original = builder.build();
    }
    QCOMPARE(original.getCatalog()->getPage(0)->getPageRotation(), pdf::PageRotation::Rotate90);

    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1728, 1152), QPointF(), false, 1 } });
    pdf::PDFSheetReplaceSettings settings;
    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageOrigin;
    pdf::PDFSheetReplace sheetReplace(&original, &revision, settings);
    const pdf::PDFSheetReplaceResult result = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());

    const pdf::PDFPage* page = result.document->getCatalog()->getPage(0);
    QCOMPARE(page->getMediaBox(), QRectF(0, 0, 1728, 1152));
    QCOMPARE(page->getPageRotation(), pdf::PageRotation::None);
    QVERIFY(!page->getResources().isNull());

    // Markups keep their place relative to the top left corner of the displayed sheet
    const QTransform transform = result.pages[0].transform;
    const QPointF oldTopLeft(0, 0); // rotated by 90 degrees: the origin is displayed at the top left corner
    const QPointF newTopLeft = transform.map(oldTopLeft);
    QVERIFY(qAbs(newTopLeft.x() - 0.0) < 1e-6 && qAbs(newTopLeft.y() - 1152.0) < 1e-6);
}

void SheetReplaceTest::layers()
{
    // Revision with a hidden layer
    pdf::PDFDocumentBuilder builder;
    pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
    QPainter* painter = contentBuilder.beginNewPage(QRectF(0, 0, 612, 792));
    drawPlan(painter, Sheet{ QSizeF(612, 792) });
    contentBuilder.end(painter);
    pdf::PDFDocument revision = builder.build();

    pdf::PDFDocumentBuilder layerBuilder(&revision);
    pdf::PDFObjectFactory groupFactory;
    groupFactory.beginDictionary();
    groupFactory.beginDictionaryItem("Type");
    groupFactory << pdf::WrapName("OCG");
    groupFactory.endDictionaryItem();
    groupFactory.beginDictionaryItem("Name");
    groupFactory << QString("Hidden notes");
    groupFactory.endDictionaryItem();
    groupFactory.endDictionary();
    const pdf::PDFObjectReference group = layerBuilder.addObject(groupFactory.takeObject());

    const pdf::PDFObjectReference pageReference = revision.getCatalog()->getPage(0)->getPageReference();
    const pdf::PDFDictionary* pageDictionary = revision.getDictionaryFromObject(pdf::PDFObject::createReference(pageReference));
    pdf::PDFDictionaryBuilder resources(*revision.getDictionaryFromObject(pageDictionary->get("Resources")));
    pdf::PDFDictionaryBuilder properties;
    properties.setEntry(pdf::PDFInplaceOrMemoryString("OC1"), pdf::PDFObject::createReference(group));
    resources.setEntry(pdf::PDFInplaceOrMemoryString("Properties"), pdf::PDFObject::createDictionary(std::move(properties)));
    pdf::PDFDictionaryBuilder newPage(*pageDictionary);
    newPage.setEntry(pdf::PDFInplaceOrMemoryString("Resources"), pdf::PDFObject::createDictionary(std::move(resources)));
    layerBuilder.setObject(pageReference, pdf::PDFObject::createDictionary(std::move(newPage)));

    pdf::PDFArrayBuilder groups;
    groups.appendItem(pdf::PDFObject::createReference(group));
    pdf::PDFArrayBuilder offGroups;
    offGroups.appendItem(pdf::PDFObject::createReference(group));
    pdf::PDFDictionaryBuilder configuration;
    configuration.setEntry(pdf::PDFInplaceOrMemoryString("OFF"), pdf::PDFObject::createArray(std::move(offGroups)));
    pdf::PDFDictionaryBuilder ocPropertiesBuilder;
    ocPropertiesBuilder.setEntry(pdf::PDFInplaceOrMemoryString("OCGs"), pdf::PDFObject::createArray(std::move(groups)));
    ocPropertiesBuilder.setEntry(pdf::PDFInplaceOrMemoryString("D"), pdf::PDFObject::createDictionary(std::move(configuration)));
    const pdf::PDFObjectReference catalogReference = layerBuilder.getCatalogReference();
    pdf::PDFDictionaryBuilder catalog(*layerBuilder.getStorage()->getDictionaryFromObject(pdf::PDFObject::createReference(catalogReference)));
    catalog.setEntry(pdf::PDFInplaceOrMemoryString("OCProperties"), pdf::PDFObject::createDictionary(std::move(ocPropertiesBuilder)));
    layerBuilder.setObject(catalogReference, pdf::PDFObject::createDictionary(std::move(catalog)));
    revision = layerBuilder.build();
    QCOMPARE(revision.getCatalog()->getOptionalContentProperties()->getAllOptionalContentGroups().size(), size_t(1));

    const pdf::PDFDocument original = createDocument({ Sheet{ QSizeF(612, 792) } });
    pdf::PDFSheetReplaceSettings settings;
    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageOrigin;
    const pdf::PDFSheetReplaceResult result = pdf::PDFSheetReplace(&original, &revision, settings).replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());

    const pdf::PDFOptionalContentProperties* ocProperties = result.document->getCatalog()->getOptionalContentProperties();
    QCOMPARE(ocProperties->getAllOptionalContentGroups().size(), size_t(1));
    QCOMPARE(ocProperties->getDefaultConfiguration().getOffArray().size(), size_t(1));
    QCOMPARE(ocProperties->getDefaultConfiguration().getOffArray().front(), ocProperties->getAllOptionalContentGroups().front());
}

void SheetReplaceTest::layersOfHiddenBaseState()
{
    // Document with layers on its first page, the state of the layers is given by the base state OFF
    auto addLayers = [](const pdf::PDFDocument& document, const QStringList& names, const QStringList& visibleNames)
    {
        pdf::PDFDocumentBuilder builder(&document);
        pdf::PDFArrayBuilder groups;
        pdf::PDFArrayBuilder onGroups;
        pdf::PDFDictionaryBuilder properties;
        for (const QString& name : names)
        {
            pdf::PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("Type");
            factory << pdf::WrapName("OCG");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("Name");
            factory << name;
            factory.endDictionaryItem();
            factory.endDictionary();
            const pdf::PDFObjectReference group = builder.addObject(factory.takeObject());
            groups.appendItem(pdf::PDFObject::createReference(group));
            properties.setEntry(pdf::PDFInplaceOrMemoryString(name.toLatin1()), pdf::PDFObject::createReference(group));
            if (visibleNames.contains(name))
            {
                onGroups.appendItem(pdf::PDFObject::createReference(group));
            }
        }

        const pdf::PDFObjectReference pageReference = document.getCatalog()->getPage(0)->getPageReference();
        const pdf::PDFDictionary* pageDictionary = document.getDictionaryFromObject(pdf::PDFObject::createReference(pageReference));
        pdf::PDFDictionaryBuilder resources(*document.getDictionaryFromObject(pageDictionary->get("Resources")));
        resources.setEntry(pdf::PDFInplaceOrMemoryString("Properties"), pdf::PDFObject::createDictionary(std::move(properties)));
        pdf::PDFDictionaryBuilder page(*pageDictionary);
        page.setEntry(pdf::PDFInplaceOrMemoryString("Resources"), pdf::PDFObject::createDictionary(std::move(resources)));
        builder.setObject(pageReference, pdf::PDFObject::createDictionary(std::move(page)));

        pdf::PDFDictionaryBuilder configuration;
        configuration.setEntry(pdf::PDFInplaceOrMemoryString("BaseState"), pdf::PDFObject::createName("OFF"));
        configuration.setEntry(pdf::PDFInplaceOrMemoryString("ON"), pdf::PDFObject::createArray(std::move(onGroups)));
        pdf::PDFDictionaryBuilder ocProperties;
        ocProperties.setEntry(pdf::PDFInplaceOrMemoryString("OCGs"), pdf::PDFObject::createArray(std::move(groups)));
        ocProperties.setEntry(pdf::PDFInplaceOrMemoryString("D"), pdf::PDFObject::createDictionary(std::move(configuration)));
        const pdf::PDFObjectReference catalogReference = builder.getCatalogReference();
        pdf::PDFDictionaryBuilder catalog(*builder.getStorage()->getDictionaryFromObject(pdf::PDFObject::createReference(catalogReference)));
        catalog.setEntry(pdf::PDFInplaceOrMemoryString("OCProperties"), pdf::PDFObject::createDictionary(std::move(ocProperties)));
        builder.setObject(catalogReference, pdf::PDFObject::createDictionary(std::move(catalog)));
        return builder.build();
    };

    auto isVisible = [](const pdf::PDFDocument* document, const QString& name)
    {
        const pdf::PDFOptionalContentProperties* ocProperties = document->getCatalog()->getOptionalContentProperties();
        const pdf::PDFOptionalContentActivity activity(document, pdf::OCUsage::View, nullptr);
        for (const pdf::PDFObjectReference& group : ocProperties->getAllOptionalContentGroups())
        {
            if (ocProperties->getOptionalContentGroup(group).getName() == name)
            {
                return activity.getState(group) == pdf::OCState::ON;
            }
        }
        qWarning() << "Layer" << name << "not found";
        return false;
    };

    const pdf::PDFDocument plain = createDocument({ Sheet() });
    const pdf::PDFDocument revision = addLayers(plain, { "Walls", "Hidden" }, { "Walls" });
    QVERIFY(isVisible(&revision, "Walls"));
    QVERIFY(!isVisible(&revision, "Hidden"));

    // Base state of the document can differ from the base state of the revision
    const pdf::PDFDocument layered = addLayers(createDocument({ Sheet(), Sheet() }), { "Own" }, { "Own" });
    pdf::PDFSheetReplaceSettings settings;
    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageOrigin;
    for (const pdf::PDFDocument* document : { &plain, &layered })
    {
        const pdf::PDFInteger pageIndex = pdf::PDFInteger(document->getCatalog()->getPageCount()) - 1;
        const pdf::PDFSheetReplaceResult result = pdf::PDFSheetReplace(document, &revision, settings).replace({ pdf::PDFSheetReplacePair{ pageIndex, 0 } });
        QVERIFY(result.isSuccess());
        QVERIFY(isVisible(result.document.data(), "Walls"));
        QVERIFY(!isVisible(result.document.data(), "Hidden"));
        if (document == &layered)
        {
            QVERIFY(isVisible(result.document.data(), "Own"));
        }
    }
}

void SheetReplaceTest::inlineAnnotations()
{
    // An annotation written directly in the array of the page (not as a reference)
    pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet() }));
    const std::vector<pdf::PDFObjectReference> annotations = original.getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(annotations.size(), size_t(5));
    const pdf::PDFObjectReference pageReference = original.getCatalog()->getPage(0)->getPageReference();
    const QRectF inkRect = getAnnotationRect(&original, annotations[1]);

    pdf::PDFArrayBuilder items;
    for (size_t i = 0; i < annotations.size(); ++i)
    {
        items.appendItem(i == 1 ? original.getObjectByReference(annotations[i]) : pdf::PDFObject::createReference(annotations[i]));
    }
    pdf::PDFDocumentBuilder builder(&original);
    pdf::PDFDictionaryBuilder page(*original.getDictionaryFromObject(pdf::PDFObject::createReference(pageReference)));
    page.setEntry(pdf::PDFInplaceOrMemoryString("Annots"), pdf::PDFObject::createArray(std::move(items)));
    builder.setObject(pageReference, pdf::PDFObject::createDictionary(std::move(page)));
    original = builder.build();

    // No markup is lost, all of them follow the drawing
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } });
    const pdf::PDFSheetReplaceResult result = pdf::PDFSheetReplace(&original, &revision, pdf::PDFSheetReplaceSettings()).replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());
    QCOMPARE(result.pages[0].keptMarkupCount, 4);
    QCOMPARE(result.pages[0].movedMarkupCount, 4);

    const std::vector<pdf::PDFObjectReference> keptAnnotations = result.document->getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(keptAnnotations.size(), size_t(5));
    compareRects(getAnnotationRect(result.document.data(), keptAnnotations[1]), inkRect.translated(SHIFT_X, -SHIFT_Y), 0.01);
}

void SheetReplaceTest::drawingAnnotations()
{
    // Searchable text of AutoCAD (invisible square annotations) belongs to the drawing
    auto addShxText = [](pdf::PDFDocument document, const QRectF& rectangle, const QString& text)
    {
        pdf::PDFDocumentBuilder builder(&document);
        const pdf::PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
        const pdf::PDFObjectReference annotation = builder.createAnnotationSquare(page, rectangle, 0.0, Qt::transparent, Qt::transparent, "AutoCAD SHX Text", QString(), text);
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("T");
        factory << QString("AutoCAD SHX Text");
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(annotation, factory.takeObject());
        return builder.build();
    };

    const pdf::PDFDocument original = addShxText(createMarkedDocument(createDocument({ Sheet() })), QRectF(50, 50, 40, 10), "OLD NOTE");
    pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } });
    revision = addShxText(revision, QRectF(60, 60, 40, 10), "NEW NOTE");
    revision = addShxText(revision, QRectF(60, 80, 40, 10), "SECOND NOTE");

    const pdf::PDFObjectReference oldShxText = original.getCatalog()->getPage(0)->getAnnotations().back();
    QVERIFY(pdf::PDFSheetReplace::isDrawingAnnotation(&original.getStorage(), original.getDictionaryFromObject(pdf::PDFObject::createReference(oldShxText))));
    QVERIFY(!pdf::PDFSheetReplace::isDrawingAnnotation(&original.getStorage(), original.getDictionaryFromObject(pdf::PDFObject::createReference(original.getCatalog()->getPage(0)->getAnnotations().front()))));

    const pdf::PDFSheetReplaceResult result = pdf::PDFSheetReplace(&original, &revision, pdf::PDFSheetReplaceSettings()).replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());
    QCOMPARE(result.pages[0].keptMarkupCount, 4);
    QCOMPARE(result.pages[0].drawingAnnotationCount, 2);

    const pdf::PDFDocument* document = result.document.data();
    const pdf::PDFPage* page = document->getCatalog()->getPage(0);
    const std::vector<pdf::PDFObjectReference> annotations = page->getAnnotations();
    QCOMPARE(annotations.size(), size_t(7));
    QVERIFY(document->getObjectByReference(oldShxText).isNull());

    // Text of the new drawing is under the markups, at its own position, on this page
    pdf::PDFDocumentDataLoaderDecorator loader(document);
    for (size_t i = 0; i < 2; ++i)
    {
        const pdf::PDFDictionary* dictionary = document->getDictionaryFromObject(pdf::PDFObject::createReference(annotations[i]));
        QVERIFY(pdf::PDFSheetReplace::isDrawingAnnotation(&document->getStorage(), dictionary));
        QCOMPARE(loader.readReferenceFromDictionary(dictionary, "P"), page->getPageReference());
    }
    compareRects(getAnnotationRect(document, annotations[0]), getAnnotationRect(&revision, revision.getCatalog()->getPage(0)->getAnnotations()[0]), 1e-6);
    QCOMPARE(loader.readTextStringFromDictionary(document->getDictionaryFromObject(pdf::PDFObject::createReference(annotations[1])), "Contents", QString()), QString("SECOND NOTE"));
}

void SheetReplaceTest::pairs()
{
    // Same sheet names in another order, a sheet removed from the set and a new sheet added
    const pdf::PDFDocument document = createDocument({ Sheet(), Sheet(), Sheet() }, { "E-101", "E-102", "E-103" });
    const pdf::PDFDocument revision = createDocument({ Sheet(), Sheet(), Sheet() }, { "E-100", "E-103", "E-101" });

    const pdf::PDFSheetReplacePairs pairs = pdf::PDFSheetReplace::createPairs(&document, &revision);
    QCOMPARE(pairs.size(), size_t(2));
    QCOMPARE(pairs[0], (pdf::PDFSheetReplacePair{ 0, 2 }));
    QCOMPARE(pairs[1], (pdf::PDFSheetReplacePair{ 2, 1 }));

    // Documents without sheet names are paired in the order
    const pdf::PDFDocument plain = createDocument({ Sheet(), Sheet(), Sheet() });
    const pdf::PDFDocument plainRevision = createDocument({ Sheet(), Sheet() });
    const pdf::PDFSheetReplacePairs orderPairs = pdf::PDFSheetReplace::createPairs(&plain, &plainRevision);
    QCOMPARE(orderPairs.size(), size_t(2));
    QCOMPARE(orderPairs[0], (pdf::PDFSheetReplacePair{ 0, 0 }));
    QCOMPARE(orderPairs[1], (pdf::PDFSheetReplacePair{ 1, 1 }));

    // An addendum without sheet names can be any sheet of a named set, only a whole
    // set of the same number of sheets is paired in the order
    const pdf::PDFDocument addendum = createDocument({ Sheet() });
    QVERIFY(pdf::PDFSheetReplace::createPairs(&document, &addendum).empty());
    QCOMPARE(pdf::PDFSheetReplace::createPairs(&document, &plain).size(), size_t(3));

    // AutoCAD names the sheets by the drawing file and the default layout name, the drawing
    // of a revision has another date in its file name ("[1] Plan 2025-7-21-Layout1")
    const pdf::PDFDocument cadDocument = createDocument({ Sheet(), Sheet() }, { "[1] Quarry Lighting Plan 2025-7-21-Layout1", "[2] Quarry Lighting Plan 2025-7-21-Layout2" });
    const pdf::PDFDocument cadRevision = createDocument({ Sheet(), Sheet() }, { "[1] Quarry Lighting Plan 2025-9-3-Layout2", "[2] Quarry Lighting Plan 2025-9-3-Layout1" });
    const pdf::PDFSheetReplacePairs cadPairs = pdf::PDFSheetReplace::createPairs(&cadDocument, &cadRevision);
    QCOMPARE(cadPairs.size(), size_t(2));
    QCOMPARE(cadPairs[0], (pdf::PDFSheetReplacePair{ 0, 1 }));
    QCOMPARE(cadPairs[1], (pdf::PDFSheetReplacePair{ 1, 0 }));

    // Layouts of the same name of more drawings in one set are not paired by the layout name
    const pdf::PDFDocument cadSet = createDocument({ Sheet(), Sheet() }, { "Site Plan-Layout1", "Pump Station-Layout1" });
    const pdf::PDFDocument cadSetRevision = createDocument({ Sheet() }, { "Pump Station-Layout1" });
    const pdf::PDFSheetReplacePairs cadSetPairs = pdf::PDFSheetReplace::createPairs(&cadSet, &cadSetRevision);
    QCOMPARE(cadSetPairs.size(), size_t(1));
    QCOMPARE(cadSetPairs[0], (pdf::PDFSheetReplacePair{ 1, 0 }));

    const pdf::PDFSheetReplacePairs listPairs = pdf::PDFSheetReplace::createPairs({ 4, 5, 6 }, { 1, 0 });
    QCOMPARE(listPairs.size(), size_t(2));
    QCOMPARE(listPairs[1], (pdf::PDFSheetReplacePair{ 5, 0 }));
}

void SheetReplaceTest::invalidPairs()
{
    const pdf::PDFDocument document = createDocument({ Sheet() });
    const pdf::PDFDocument revision = createDocument({ Sheet() });
    pdf::PDFSheetReplaceSettings settings;
    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageOrigin;
    pdf::PDFSheetReplace sheetReplace(&document, &revision, settings);

    const pdf::PDFSheetReplaceResult empty = sheetReplace.replace(pdf::PDFSheetReplacePairs());
    QVERIFY(!empty.isSuccess());
    QVERIFY(!empty.document);

    const pdf::PDFSheetReplaceResult invalid = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 3, 0 }, pdf::PDFSheetReplacePair{ 0, 7 } });
    QVERIFY(!invalid.isSuccess());
    QCOMPARE(invalid.pages.size(), size_t(2));
    QVERIFY(!invalid.pages[0].isSuccess());
    QVERIFY(!invalid.pages[1].isSuccess());

    // Duplicate sheet: the first pair is used
    const pdf::PDFSheetReplaceResult duplicate = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 0, 0 }, pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(duplicate.isSuccess());
    QCOMPARE(duplicate.getReplacedCount(), 1);
    QVERIFY(!duplicate.pages[1].isSuccess());

    const pdf::PDFSheetReplaceResult wrongShifts = sheetReplace.replace({ pdf::PDFSheetReplacePair{ 0, 0 } }, {});
    QVERIFY(!wrongShifts.isSuccess());
}

void SheetReplaceTest::writeAndRead()
{
    const pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet() }));
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } });
    const pdf::PDFSheetReplaceResult result = pdf::PDFSheetReplace(&original, &revision, pdf::PDFSheetReplaceSettings()).replace({ pdf::PDFSheetReplacePair{ 0, 0 } });
    QVERIFY(result.isSuccess());

    const QString fileName = writeDocument(m_directory, "written.pdf", *result.document);
    const pdf::PDFDocument document = readDocument(fileName);
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), size_t(5));
    QCOMPARE(getContent(&document, 0), getContent(&revision, 0));
    QCOMPARE(getViewports(&document, 0).size(), size_t(2));
}

void SheetReplaceTest::dialog()
{
    QSettings().clear();
    const pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet(), Sheet() }, { "LT-1", "LT-2" }));
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } }, { "LT-1" });
    const QString revisionFileName = writeDocument(m_directory, "revision.pdf", revision);

    pdfviewer::PDFSheetReplaceDialog dialog(&original, 0, nullptr);
    QPushButton* replaceButton = child<QPushButton>(&dialog, "replaceButton");
    QVERIFY(replaceButton);
    QVERIFY(!replaceButton->isEnabled());
    QVERIFY(dialog.getPairs().empty());

    QVERIFY(!dialog.setRevisionFileName(m_directory.filePath("missing.pdf")));
    QVERIFY(!dialog.getErrorMessage().isEmpty());

    // Sheet LT-1 is paired by its name, LT-2 is kept
    QVERIFY(dialog.setRevisionFileName(revisionFileName));
    QVERIFY(dialog.getErrorMessage().isEmpty());
    QCOMPARE(dialog.getPairs(), (pdf::PDFSheetReplacePairs{ pdf::PDFSheetReplacePair{ 0, 0 } }));
    QVERIFY(replaceButton->isEnabled());

    QComboBox* secondComboBox = qobject_cast<QComboBox*>(child<QTableWidget>(&dialog, "sheetsTable")->cellWidget(1, 1));
    QVERIFY(secondComboBox);
    QCOMPARE(secondComboBox->count(), 2);
    QCOMPARE(secondComboBox->currentData().toLongLong(), -1);

    dialog.pairByOrder();
    QCOMPARE(dialog.getPairs().size(), size_t(1));
    child<QPushButton>(&dialog, "keepAllButton")->click();
    QVERIFY(dialog.getPairs().empty());
    QVERIFY(!replaceButton->isEnabled());
    dialog.setRevisionPage(0, 0);
    QVERIFY(replaceButton->isEnabled());

    QSignalSpy spy(&dialog, &pdfviewer::PDFSheetReplaceDialog::replaceFinished);
    replaceButton->click();
    QVERIFY(spy.wait(30000) || spy.count() == 1);
    QVERIFY2(dialog.getResult().isSuccess(), qPrintable(dialog.getErrorMessage()));
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.getResult().getReplacedCount(), 1);
    QVERIFY(dialog.getResultSummary().contains("1 sheet(s) replaced"));

    // Settings are remembered
    QCOMPARE(QSettings().value("SheetReplace/moveMarkups").toBool(), true);
}

void SheetReplaceTest::ribbonAction()
{
    QSettings().clear();
    const pdf::PDFDocument original = createMarkedDocument(createDocument({ Sheet() }));
    const pdf::PDFDocument revision = createDocument({ Sheet{ QSizeF(1224, 792), QPointF(SHIFT_X, SHIFT_Y), true, 1 } });
    const QString originalFileName = writeDocument(m_directory, "ribbon-original.pdf", original);
    const QString revisionFileName = writeDocument(m_directory, "ribbon-revision.pdf", revision);

    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

    QAction* action = m_window->findChild<QAction*>("actionReplaceSheets");
    QVERIFY(action);
    QVERIFY(!action->isEnabled());
    QVERIFY(!action->icon().isNull());

    pdfviewer::PDFRibbonGroup* compareGroup = m_window->getRibbon()->getPage("comment")->findGroup("compare");
    QVERIFY(compareGroup);
    bool isInGroup = false;
    for (pdfviewer::PDFRibbonButton* button : compareGroup->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        isInGroup = isInGroup || button->getAction() == action;
    }
    QVERIFY(isInGroup);

    pdfviewer::PDFProgramController* controller = m_window->getProgramController();
    controller->openDocument(originalFileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QVERIFY(action->isEnabled());
    const pdf::PDFObjectReference annotation = controller->getDocument()->getCatalog()->getPage(0)->getAnnotations().front();
    const QRectF oldRect = getAnnotationRect(controller->getDocument(), annotation);

    bool dialogHandled = false;
    handleNextModalWidget([&](QWidget* widget)
    {
        pdfviewer::PDFSheetReplaceDialog* dialog = qobject_cast<pdfviewer::PDFSheetReplaceDialog*>(widget);
        if (!dialog)
        {
            widget->close();
            return;
        }

        dialogHandled = dialog->setRevisionFileName(revisionFileName);
        child<QPushButton>(dialog, "replaceButton")->click();
    });
    action->trigger();
    QVERIFY(dialogHandled);

    QTRY_VERIFY_WITH_TIMEOUT(getContent(controller->getDocument(), 0) == getContent(&revision, 0), 30000);
    compareRects(getAnnotationRect(controller->getDocument(), annotation), oldRect.translated(SHIFT_X, -SHIFT_Y), 0.01);

    // Replacement can be undone
    QAction* undoAction = m_window->findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    QTRY_VERIFY_WITH_TIMEOUT(undoAction->isEnabled(), 20000);
    undoAction->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(getContent(controller->getDocument(), 0) == getContent(&original, 0), 10000);
    compareRects(getAnnotationRect(controller->getDocument(), annotation), oldRect, 1e-6);
}

QTEST_MAIN(SheetReplaceTest)

#include "tst_sheetreplacetest.moc"
