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

#include "pdfpagetransform.h"
#include "pdfworkingarea.h"
#include "pdfannotation.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdffont.h"
#include "pdfmeasure.h"
#include "pdfocrpagepreparer.h"
#include "pdfocrtextlayerwriter.h"
#include "pdfoptionalcontent.h"
#include "pdfrenderer.h"
#include "pdftextlayout.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"

#include <QtTest>
#include <QAction>
#include <QInputDialog>
#include <QLineEdit>
#include <QPainter>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QElapsedTimer>

#include <cmath>
#include <functional>
#include <memory>

/// Tests of the page tools of the takeoff (PDFPageTransform): Level by two points,
/// Flip and Crop as New Page, and their tools in a real PDFEditorMainWindow
class PageTransformTest : public QObject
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
    void levelAngle();
    void levelDrawing();
    void levelMovesMarkupsAndViewports();
    void viewportsOfRotatedSheet();
    void levelRefused();
    void unbalancedContent();
    void flip();
    void flipRotatedPage();
    void cropAsNewPage();
    void cropPageLabels();
    void cropRefused();
    void writeAndRead();
    void toolsInEditor();
    void workingArea();
    void workingAreaOnAllPages();
    void workingAreaInEditor();
    void realDocument();

private:
    /// Slant of the line of the test drawing (degrees, counterclockwise in the page space)
    static constexpr qreal SLANT = 4.0;

    /// Page 1224 x 792 with a frame and a long slanted line from (100, 400) of the page space
    static pdf::PDFDocument createDocument(int pageCount = 1, qreal penWidth = 2.0);
    static pdf::PDFDocument addLabels(const pdf::PDFDocument& document, const QStringList& labels);
    static pdf::PDFDocument addMarkups(const pdf::PDFDocument& document);
    static QPointF getLineEnd();
    static pdf::PDFObject createMeasure();
    static QRectF getAnnotationRect(const pdf::PDFDocument* document, pdf::PDFObjectReference annotation);
    static QImage renderPage(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, qreal scale);

    /// Returns the rows (top, bottom) of the ink in the column of the image
    static std::pair<int, int> getInkRows(const QImage& image, int column, QRect excluded = QRect());
    static pdf::PDFDocument writeAndRead(const QTemporaryDir& directory, const QString& name, const pdf::PDFDocument& document);
    static void handleNextModalWidget(std::function<void(QWidget*)> function);

    QTemporaryDir m_directory;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

QPointF PageTransformTest::getLineEnd()
{
    return QPointF(100.0, 400.0) + 1000.0 * QPointF(std::cos(qDegreesToRadians(SLANT)), std::sin(qDegreesToRadians(SLANT)));
}

pdf::PDFDocument PageTransformTest::createDocument(int pageCount, qreal penWidth)
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < pageCount; ++i)
    {
        pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.beginNewPage(QRectF(0, 0, 1224, 792));
        painter->setPen(QPen(Qt::black, penWidth));
        painter->drawRect(QRectF(150, 150, 300, 200));

        // Painter coordinates go down, the page space goes up
        const QPointF end = getLineEnd();
        painter->drawLine(QPointF(100.0, 792.0 - 400.0), QPointF(end.x(), 792.0 - end.y()));
        contentBuilder.end(painter);
    }
    return builder.build();
}

pdf::PDFDocument PageTransformTest::addLabels(const pdf::PDFDocument& document, const QStringList& labels)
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

pdf::PDFObject PageTransformTest::createMeasure()
{
    auto createFormat = [](pdf::PDFObjectFactory& factory, const char* key, const QString& unit, pdf::PDFReal conversion)
    {
        factory.beginDictionaryItem(key);
        factory.beginArray();
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << pdf::WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << unit;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << conversion;
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endArray();
        factory.endDictionaryItem();
    };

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
    createFormat(factory, "X", "ft", 10.0 / 72.0);
    createFormat(factory, "D", "ft", 1.0);
    createFormat(factory, "A", "sq ft", 1.0);
    factory.endDictionary();
    return factory.takeObject();
}

pdf::PDFDocument PageTransformTest::addMarkups(const pdf::PDFDocument& document)
{
    pdf::PDFDocumentBuilder builder(&document);
    const pdf::PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
    builder.createAnnotationSquare(page, QRectF(200, 300, 100, 50), 2.0, Qt::yellow, Qt::red, "Estimator", "Cloud", "Area");
    builder.createAnnotationLine(page, QRectF(100, 100, 300, 20), QPointF(100, 110), QPointF(400, 110), 1.0, Qt::black, Qt::black, "Estimator", "Trench", "Length", pdf::AnnotationLineEnding::None, pdf::AnnotationLineEnding::None);
    const pdf::PDFObjectReference text = builder.createAnnotationText(page, QRectF(600, 500, 24, 24), pdf::TextAnnotationIcon::Comment, "Estimator", "Comment", "Check", false);
    builder.createAnnotationPopup(page, text, QRectF(630, 400, 200, 100), false);

    // Text of the drawing written by AutoCAD as an invisible annotation
    const pdf::PDFObjectReference shx = builder.createAnnotationSquare(page, QRectF(210, 450, 40, 10), 0.0, Qt::transparent, Qt::transparent, "AutoCAD SHX Text", "SHX", "LT-1");
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("T");
    factory << QString("AutoCAD SHX Text");
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(shx, factory.takeObject());

    const pdf::PDFObject measure = createMeasure();
    pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(100, 100, 400, 300), "Site Plan", measure, false));
    pdf::PDFViewport::addViewport(&builder, page, pdf::PDFViewport::createViewport(QRectF(800, 500, 200, 150), "Detail 3", measure, false));
    return builder.build();
}

QRectF PageTransformTest::getAnnotationRect(const pdf::PDFDocument* document, pdf::PDFObjectReference annotation)
{
    const pdf::PDFDictionary* dictionary = document->getDictionaryFromObject(pdf::PDFObject::createReference(annotation));
    pdf::PDFDocumentDataLoaderDecorator loader(document);
    return dictionary ? loader.readRectangle(dictionary->get("Rect"), QRectF()) : QRectF();
}

QImage PageTransformTest::renderPage(const pdf::PDFDocument& document, pdf::PDFInteger pageIndex, qreal scale)
{
    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
    fontCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(&document), &optionalContentActivity));
    iccProfileCache.setDocument(pdf::PDFModifiedDocument(const_cast<pdf::PDFDocument*>(&document), &optionalContentActivity));
    pdf::PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(&document);
    pdf::PDFCMSPointer cms = cmsManager.getCurrentCMS();
    pdf::PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, pdf::PDFRenderer::getDefaultFeatures(), pdf::PDFMeshQualitySettings());

    const pdf::PDFPage* page = document.getCatalog()->getPage(pageIndex);
    const QSize size = (page->getRotatedMediaBox().size() * scale).toSize();
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    renderer.render(&painter, QRectF(QPointF(0, 0), size), pageIndex);
    painter.end();
    return image;
}

std::pair<int, int> PageTransformTest::getInkRows(const QImage& image, int column, QRect excluded)
{
    int top = -1;
    int bottom = -1;
    for (int y = 0; y < image.height(); ++y)
    {
        if (excluded.contains(column, y))
        {
            continue;
        }
        if (qGray(image.pixel(column, y)) < 128)
        {
            if (top < 0)
            {
                top = y;
            }
            bottom = y;
        }
    }
    return std::make_pair(top, bottom);
}

pdf::PDFDocument PageTransformTest::writeAndRead(const QTemporaryDir& directory, const QString& name, const pdf::PDFDocument& document)
{
    const QString fileName = directory.filePath(name);
    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        qWarning() << "Cannot write" << fileName;
    }

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument result = reader.readFromFile(fileName);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        qWarning() << "Cannot read" << fileName << reader.getErrorMessage();
    }
    return result;
}

void PageTransformTest::handleNextModalWidget(std::function<void(QWidget*)> function)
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

void PageTransformTest::initTestCase()
{
    QVERIFY(m_directory.isValid());
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Page Transform Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.filePath("settings"));
    QSettings().clear();
}

void PageTransformTest::cleanupTestCase()
{
    m_window.reset();
    QSettings().clear();
}

void PageTransformTest::levelAngle()
{
    QCOMPARE(pdf::PDFPageTransform::getLevelAngle(QPointF(0, 0), QPointF(100, 0)), 0.0);
    QVERIFY(qAbs(pdf::PDFPageTransform::getLevelAngle(QPointF(0, 0), QPointF(100, 10)) + qRadiansToDegrees(std::atan(0.1))) < 1e-9);
    QVERIFY(qAbs(pdf::PDFPageTransform::getLevelAngle(QPointF(0, 0), QPointF(-100, 10)) - qRadiansToDegrees(std::atan(0.1))) < 1e-9);

    // A nearly vertical line becomes vertical, not horizontal
    QVERIFY(qAbs(pdf::PDFPageTransform::getLevelAngle(QPointF(0, 0), QPointF(10, 100)) - qRadiansToDegrees(std::atan(0.1))) < 1e-9);
    QVERIFY(qAbs(pdf::PDFPageTransform::getLevelAngle(QPointF(0, 0), QPointF(-10, -100)) - qRadiansToDegrees(std::atan(0.1))) < 1e-9);

    // The matrix turns the direction of the line to the horizontal direction
    const pdf::PDFDocument document = createDocument();
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    const QTransform matrix = pdf::PDFPageTransform::getLevelMatrix(page, pdf::PDFPageTransform::getLevelAngle(QPointF(100, 400), getLineEnd()));
    const QPointF first = matrix.map(QPointF(100, 400));
    const QPointF second = matrix.map(getLineEnd());
    QVERIFY(qAbs(first.y() - second.y()) < 1e-6);
    QVERIFY(qAbs(QLineF(first, second).length() - 1000.0) < 1e-6);

    // Center of the crop box stays in place
    const QPointF center = matrix.map(QPointF(612, 396));
    QVERIFY(qAbs(center.x() - 612.0) < 1e-6 && qAbs(center.y() - 396.0) < 1e-6);
}

void PageTransformTest::levelDrawing()
{
    const pdf::PDFDocument document = createDocument();
    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::level(&document, 0, QPointF(100, 400), getLineEnd());
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QVERIFY(qAbs(result.angle + SLANT) < 1e-6);
    QVERIFY(result.flags.testFlag(pdf::PDFModifiedDocument::PageContents));
    QVERIFY(!result.flags.testFlag(pdf::PDFModifiedDocument::Reset));

    // Before: the line climbs by 70 points over 1000 points. After: the drawn line
    // is horizontal (the same rows at both of its ends).
    const QImage before = renderPage(document, 0, 1.0);
    const QImage after = renderPage(*result.document, 0, 1.0);
    const QTransform matrix = pdf::PDFPageTransform::getLevelMatrix(document.getCatalog()->getPage(0), result.angle);
    const QPointF start = matrix.map(QPointF(100, 400));
    const QPointF end = matrix.map(getLineEnd());
    const int left = qRound(start.x()) + 40;
    const int right = qRound(end.x()) - 40;

    // The frame of the drawing is left out of the columns
    const QRect frame(140, 792 - 360, 330, 230);
    const std::pair<int, int> beforeLeft = getInkRows(before, left, frame);
    const std::pair<int, int> beforeRight = getInkRows(before, right, frame);
    QVERIFY(beforeLeft.first - beforeRight.first > 50);

    const std::pair<int, int> afterLeft = getInkRows(after, left, frame);
    const std::pair<int, int> afterRight = getInkRows(after, right, frame);
    QVERIFY(afterLeft.first >= 0 && afterRight.first >= 0);
    QVERIFY2(qAbs(afterLeft.first - afterRight.first) <= 1, qPrintable(QString("%1 %2").arg(afterLeft.first).arg(afterRight.first)));
    QVERIFY(qAbs(afterLeft.first - qRound(792.0 - start.y())) <= 2);

    // The original content streams are kept, the matrix is in an own stream
    const std::vector<pdf::PDFObjectReference> references = pdf::PDFOCRTextLayerWriter::getPageContentReferences(result.document.data(), 0);
    const std::vector<pdf::PDFObjectReference> oldReferences = pdf::PDFOCRTextLayerWriter::getPageContentReferences(&document, 0);
    QCOMPARE(references.size(), oldReferences.size() + 2);
    QCOMPARE(references[1], oldReferences[0]);
    QString errorMessage;
    QVERIFY2(pdf::PDFOCRTextLayerWriter::validatePageContent(result.document.data(), 0, &errorMessage), qPrintable(errorMessage));
}

void PageTransformTest::levelMovesMarkupsAndViewports()
{
    const pdf::PDFDocument document = addMarkups(createDocument());
    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    const std::vector<pdf::PDFObjectReference> annotations = page->getAnnotations();
    QCOMPARE(annotations.size(), size_t(5));

    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::level(&document, 0, QPointF(100, 400), getLineEnd());
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const QTransform matrix = pdf::PDFPageTransform::getLevelMatrix(page, result.angle);

    // Square, line, text and the SHX text are moved; the popup of the text goes with it
    QCOMPARE(result.movedMarkupCount, 4);
    QCOMPARE(result.viewportCount, 2);
    for (const pdf::PDFObjectReference& annotation : annotations)
    {
        const QPointF oldCenter = getAnnotationRect(&document, annotation).center();
        const QPointF newCenter = getAnnotationRect(result.document.data(), annotation).center();
        const QPointF expectedCenter = matrix.map(oldCenter);
        QVERIFY2(QLineF(newCenter, expectedCenter).length() < 0.5, qPrintable(QString("%1 %2 / %3 %4").arg(newCenter.x()).arg(newCenter.y()).arg(expectedCenter.x()).arg(expectedCenter.y())));
    }

    // The measured line keeps its length (rotation keeps the distances)
    pdf::PDFAnnotationPtr line = pdf::PDFAnnotation::parse(&result.document->getStorage(), annotations[1]);
    const pdf::PDFLineAnnotation* lineAnnotation = dynamic_cast<const pdf::PDFLineAnnotation*>(line.data());
    QVERIFY(lineAnnotation);
    QVERIFY(qAbs(lineAnnotation->getLine().length() - 300.0) < 1e-3);
    // QLineF::angle is counterclockwise for the y axis going down
    QVERIFY(qAbs(lineAnnotation->getLine().angle() - std::fmod(360.0 - result.angle, 360.0)) < 1e-3);

    // Viewports cover their transformed boxes, the measure stays
    const pdf::PDFPage* newPage = result.document->getCatalog()->getPage(0);
    const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&result.document->getStorage(), newPage->getViewports(&result.document->getStorage()));
    QCOMPARE(viewports.size(), size_t(2));
    const QRectF expected = matrix.mapRect(QRectF(100, 100, 400, 300));
    QVERIFY(qAbs(viewports[0].getBoundingBox().left() - expected.left()) < 1e-3);
    QVERIFY(qAbs(viewports[0].getBoundingBox().bottom() - expected.bottom()) < 1e-3);
    QVERIFY(viewports[0].getMeasure().isValid());
    QCOMPARE(viewports[0].getMeasure().getScaleRatio(), QString("1 in = 10 ft"));
}

void PageTransformTest::viewportsOfRotatedSheet()
{
    // Sheet 1728 x 2592 rotated by 270 degrees, Bluebeam writes the viewports in the
    // displayed orientation (2592 x 1728)
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 1728, 2592));
    builder.setPageRotation(pageReference, pdf::PageRotation::Rotate270);
    pdf::PDFViewport::addViewport(&builder, pageReference, pdf::PDFViewport::createViewport(QRectF(QPointF(100, 200), QPointF(2400, 400)), "Strip", createMeasure(), false));
    const pdf::PDFDocument document = builder.build();

    auto getViewports = [](const pdf::PDFDocument& viewportDocument, size_t pageIndex)
    {
        return pdf::PDFViewport::parseViewports(&viewportDocument.getStorage(), viewportDocument.getCatalog()->getPage(pageIndex));
    };

    // The strip in the user space of the page
    const QRectF strip(QPointF(200, 192), QPointF(400, 2492));
    QCOMPARE(getViewports(document, 0).size(), size_t(1));
    QCOMPARE(getViewports(document, 0).front().getBoundingBox(), strip);

    // Flip on the screen: the strip moves with the drawing and stays on the page
    for (const pdf::PDFPageTransform::Flip flip : { pdf::PDFPageTransform::Flip::Horizontal, pdf::PDFPageTransform::Flip::Vertical })
    {
        const pdf::PDFPageTransform::Result flipped = pdf::PDFPageTransform::flip(&document, 0, flip);
        QVERIFY2(flipped.isSuccess(), qPrintable(flipped.errorMessage));
        const QRectF expected = pdf::PDFPageTransform::getFlipMatrix(document.getCatalog()->getPage(0), flip).mapRect(strip);
        const std::vector<pdf::PDFViewport> viewports = getViewports(*flipped.document, 0);
        QCOMPARE(viewports.size(), size_t(1));
        QCOMPARE(viewports.front().getBoundingBox(), expected);
        QVERIFY(viewports.front().getMeasure().isValid());
    }

    // The leveled strip reaches out of the page by a bit, it still covers its place
    const pdf::PDFPageTransform::Result leveled = pdf::PDFPageTransform::level(&document, 0, QPointF(300, 300), QPointF(330, 2300));
    QVERIFY2(leveled.isSuccess(), qPrintable(leveled.errorMessage));
    const QPointF center = pdf::PDFPageTransform::getLevelMatrix(document.getCatalog()->getPage(0), leveled.angle).map(strip.center());
    const std::vector<pdf::PDFViewport> leveledViewports = getViewports(*leveled.document, 0);
    QCOMPARE(leveledViewports.size(), size_t(1));
    QVERIFY(leveledViewports.front().getBoundingBox().contains(center));

    // An area of the strip, which is out of the raw box, keeps the scale on the new page
    const pdf::PDFPageTransform::Result cropped = pdf::PDFPageTransform::cropAsNewPage(&document, 0, QRectF(150, 1000, 300, 200), QString());
    QVERIFY2(cropped.isSuccess(), qPrintable(cropped.errorMessage));
    QCOMPARE(cropped.viewportCount, 1);
    const std::vector<pdf::PDFViewport> croppedViewports = getViewports(*cropped.document, 1);
    QCOMPARE(croppedViewports.size(), size_t(1));
    QVERIFY(croppedViewports.front().getBoundingBox().contains(QPointF(300, 1100)));

    // An area out of the strip has no scale
    const pdf::PDFPageTransform::Result other = pdf::PDFPageTransform::cropAsNewPage(&document, 0, QRectF(1000, 250, 300, 100), QString());
    QVERIFY2(other.isSuccess(), qPrintable(other.errorMessage));
    QCOMPARE(other.viewportCount, 0);
}

void PageTransformTest::levelRefused()
{
    const pdf::PDFDocument document = createDocument();
    QVERIFY(!pdf::PDFPageTransform::level(&document, 0, QPointF(100, 100), QPointF(100.2, 100)).isSuccess());
    QVERIFY(!pdf::PDFPageTransform::level(&document, 0, QPointF(100, 100), QPointF(400, 100)).isSuccess());
    QVERIFY(!pdf::PDFPageTransform::level(&document, 3, QPointF(100, 100), QPointF(400, 120)).isSuccess());
    QVERIFY(!pdf::PDFPageTransform::level(nullptr, 0, QPointF(100, 100), QPointF(400, 120)).isSuccess());
}

void PageTransformTest::unbalancedContent()
{
    // The content leaves "q", "BT" and marked content open, the next stream closes
    // more "Q" than it opens: the wrapper must keep the matrix over all streams
    pdf::PDFDocument document = createDocument();
    pdf::PDFDocumentBuilder builder(&document);
    const pdf::PDFObjectReference pageReference = document.getCatalog()->getPage(0)->getPageReference();
    std::vector<pdf::PDFObjectReference> references = pdf::PDFOCRTextLayerWriter::getPageContentReferences(&document, 0);

    auto addStream = [&builder](const QByteArray& data)
    {
        pdf::PDFDictionaryBuilder dictionary;
        dictionary.addEntry(pdf::PDFInplaceOrMemoryString("Length"), pdf::PDFObject::createInteger(data.size()));
        return builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(dictionary), QByteArray(data))));
    };
    references.insert(references.begin(), addStream("Q\n"));
    references.push_back(addStream("q /OC BMC 0 0 m 10 10 l S BT\n"));

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Contents");
    factory.beginArray();
    for (const pdf::PDFObjectReference& reference : references)
    {
        factory << reference;
    }
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(pageReference, factory.takeObject());
    document = builder.build();

    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::flip(&document, 0, pdf::PDFPageTransform::Flip::Horizontal);
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));

    QByteArray content;
    for (const pdf::PDFObjectReference& reference : pdf::PDFOCRTextLayerWriter::getPageContentReferences(result.document.data(), 0))
    {
        content += result.document->getDecodedStream(result.document->getObjectByReference(reference).getStream());
        content += '\n';
    }
    const pdf::PDFOCRTextLayerWriter::ContentBalance balance = pdf::PDFOCRTextLayerWriter::computeContentBalance(content);
    QVERIFY(balance.isBalanced());
    QVERIFY2(content.startsWith("q -1 0 0 1 1224 0 cm\nq\n\nQ\n"), qPrintable(QString::fromLatin1(content.left(60)).replace(QChar(10), QChar(124))));
}

void PageTransformTest::flip()
{
    const pdf::PDFDocument document = addMarkups(createDocument());
    const pdf::PDFObjectReference square = document.getCatalog()->getPage(0)->getAnnotations().front();

    const pdf::PDFPageTransform::Result horizontal = pdf::PDFPageTransform::flip(&document, 0, pdf::PDFPageTransform::Flip::Horizontal);
    QVERIFY2(horizontal.isSuccess(), qPrintable(horizontal.errorMessage));
    const QRectF horizontalRect = getAnnotationRect(horizontal.document.data(), square);
    QVERIFY(qAbs(horizontalRect.left() - (1224.0 - 300.0)) < 0.5 && qAbs(horizontalRect.right() - (1224.0 - 200.0)) < 0.5);
    QVERIFY(qAbs(horizontalRect.top() - 300.0) < 0.5 && qAbs(horizontalRect.bottom() - 350.0) < 0.5);

    // The drawing is mirrored: the frame at the left side is drawn at the right side
    const QImage image = renderPage(*horizontal.document, 0, 1.0);
    QVERIFY(qGray(image.pixel(1224 - 150, 250)) < 128);
    QVERIFY(qGray(image.pixel(150, 250)) > 200);

    const pdf::PDFPageTransform::Result vertical = pdf::PDFPageTransform::flip(&document, 0, pdf::PDFPageTransform::Flip::Vertical);
    QVERIFY2(vertical.isSuccess(), qPrintable(vertical.errorMessage));
    const QRectF verticalRect = getAnnotationRect(vertical.document.data(), square);
    QVERIFY(qAbs(verticalRect.top() - (792.0 - 350.0)) < 0.5 && qAbs(verticalRect.bottom() - (792.0 - 300.0)) < 0.5);

    // Flip twice = the original position
    const pdf::PDFPageTransform::Result twice = pdf::PDFPageTransform::flip(horizontal.document.data(), 0, pdf::PDFPageTransform::Flip::Horizontal);
    QVERIFY(twice.isSuccess());
    const QRectF twiceRect = getAnnotationRect(twice.document.data(), square);
    QVERIFY(qAbs(twiceRect.left() - 200.0) < 0.5 && qAbs(twiceRect.right() - 300.0) < 0.5);
}

void PageTransformTest::flipRotatedPage()
{
    // On a page rotated by 90 degrees the left and the right of the displayed page
    // are the bottom and the top of the page space
    pdf::PDFDocument document = createDocument();
    pdf::PDFDocumentBuilder builder(&document);
    builder.setPageRotation(document.getCatalog()->getPage(0)->getPageReference(), pdf::PageRotation::Rotate90);
    document = builder.build();

    const QTransform matrix = pdf::PDFPageTransform::getFlipMatrix(document.getCatalog()->getPage(0), pdf::PDFPageTransform::Flip::Horizontal);
    const QPointF point = matrix.map(QPointF(100, 100));
    QVERIFY(qAbs(point.x() - 100.0) < 1e-9);
    QVERIFY(qAbs(point.y() - (792.0 - 100.0)) < 1e-9);
}

void PageTransformTest::cropAsNewPage()
{
    const pdf::PDFDocument document = addLabels(addMarkups(createDocument(2)), { "E-101", "E-102" });
    const QRectF area(120, 330, 400, 340);
    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::cropAsNewPage(&document, 0, area, QString());
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    QCOMPARE(result.pageIndex, pdf::PDFInteger(1));
    QVERIFY(result.flags.testFlag(pdf::PDFModifiedDocument::PreserveUndoRedo));

    const pdf::PDFDocument* cropped = result.document.data();
    QCOMPARE(cropped->getCatalog()->getPageCount(), size_t(3));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(cropped, 0), QString("E-101"));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(cropped, 1), QString("E-101 - Detail"));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(cropped, 2), QString("E-102"));

    // The new page shows the area: its boxes are the area, the content is shared
    const pdf::PDFPage* page = cropped->getCatalog()->getPage(0);
    const pdf::PDFPage* newPage = cropped->getCatalog()->getPage(1);
    QCOMPARE(newPage->getMediaBox(), area);
    QCOMPARE(newPage->getCropBox(), area);
    QCOMPARE(pdf::PDFOCRTextLayerWriter::getPageContentReferences(cropped, 1), pdf::PDFOCRTextLayerWriter::getPageContentReferences(cropped, 0));

    // The viewport over the area keeps the scale, the other one is left out; only
    // the drawing annotation is copied, the markups stay on the sheet
    const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&cropped->getStorage(), newPage->getViewports(&cropped->getStorage()));
    QCOMPARE(result.viewportCount, 1);
    QCOMPARE(viewports.size(), size_t(1));
    QCOMPARE(viewports.front().getName(), QString("Site Plan"));
    QCOMPARE(newPage->getAnnotations().size(), size_t(1));
    QCOMPARE(page->getAnnotations().size(), size_t(5));
    const pdf::PDFDictionary* shx = cropped->getDictionaryFromObject(pdf::PDFObject::createReference(newPage->getAnnotations().front()));
    QVERIFY(shx);
    QCOMPARE(shx->get("P"), pdf::PDFObject::createReference(newPage->getPageReference()));

    // Pixels of the new page are the pixels of the area of the sheet
    const QImage sheet = renderPage(*cropped, 0, 1.0);
    const QImage detail = renderPage(*cropped, 1, 1.0);
    QCOMPARE(detail.size(), QSize(400, 340));
    const QImage region = sheet.copy(QRect(120, 792 - 670, 400, 340));
    int different = 0;
    int ink = 0;
    for (int y = 0; y < detail.height(); ++y)
    {
        for (int x = 0; x < detail.width(); ++x)
        {
            const int a = qGray(detail.pixel(x, y));
            const int b = qGray(region.pixel(x, y));
            different += qAbs(a - b) > 64 ? 1 : 0;
            ink += a < 128 ? 1 : 0;
        }
    }
    QVERIFY(ink > 500);
    QVERIFY2(different < 50, qPrintable(QString::number(different)));

    // Given name
    const pdf::PDFPageTransform::Result named = pdf::PDFPageTransform::cropAsNewPage(&document, 1, QRectF(0, 0, 2000, 300), "E-102 Enlarged Plan");
    QVERIFY2(named.isSuccess(), qPrintable(named.errorMessage));
    QCOMPARE(named.pageIndex, pdf::PDFInteger(2));
    QCOMPARE(named.document->getCatalog()->getPage(2)->getMediaBox(), QRectF(0, 0, 1224, 300));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(named.document.data(), 2), QString("E-102 Enlarged Plan"));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(named.document.data(), 1), QString("E-102"));
}

void PageTransformTest::cropPageLabels()
{
    // Document without page labels: the pages keep their numbers
    const pdf::PDFDocument document = createDocument(3);
    const pdf::PDFPageTransform::Result result = pdf::PDFPageTransform::cropAsNewPage(&document, 1, QRectF(100, 100, 300, 300), "Detail A");
    QVERIFY2(result.isSuccess(), qPrintable(result.errorMessage));
    const QStringList expected = { "1", "2", "Detail A", "3" };
    for (int i = 0; i < expected.size(); ++i)
    {
        QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(result.document.data(), i), expected[i]);
    }

    // Numbered range with a prefix continues after the new page
    pdf::PDFDocument numbered = createDocument(4);
    pdf::PDFDocumentBuilder builder(&numbered);
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("PageLabels");
    factory.beginDictionary();
    factory.beginDictionaryItem("Nums");
    factory.beginArray();
    factory << pdf::PDFInteger(0);
    factory.beginDictionary();
    factory.beginDictionaryItem("S");
    factory << pdf::WrapName("D");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << QString("L-");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("St");
    factory << pdf::PDFInteger(100);
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    numbered = builder.build();

    const pdf::PDFPageTransform::Result numberedResult = pdf::PDFPageTransform::cropAsNewPage(&numbered, 1, QRectF(100, 100, 300, 300), QString());
    QVERIFY2(numberedResult.isSuccess(), qPrintable(numberedResult.errorMessage));
    const QStringList numberedExpected = { "L-100", "L-101", "L-101 - Detail", "L-102", "L-103" };
    for (int i = 0; i < numberedExpected.size(); ++i)
    {
        QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(numberedResult.document.data(), i), numberedExpected[i]);
    }

    // Crop of the last page
    const pdf::PDFPageTransform::Result last = pdf::PDFPageTransform::cropAsNewPage(&numbered, 3, QRectF(100, 100, 300, 300), "Last Detail");
    QVERIFY(last.isSuccess());
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(last.document.data(), 3), QString("L-103"));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(last.document.data(), 4), QString("Last Detail"));
}

void PageTransformTest::cropRefused()
{
    const pdf::PDFDocument document = createDocument();
    QVERIFY(!pdf::PDFPageTransform::cropAsNewPage(&document, 0, QRectF(2000, 2000, 100, 100), QString()).isSuccess());
    QVERIFY(!pdf::PDFPageTransform::cropAsNewPage(&document, 0, QRectF(100, 100, 0.5, 100), QString()).isSuccess());
    QVERIFY(!pdf::PDFPageTransform::cropAsNewPage(&document, 5, QRectF(100, 100, 100, 100), QString()).isSuccess());
}

void PageTransformTest::writeAndRead()
{
    const pdf::PDFDocument document = addLabels(addMarkups(createDocument(2)), { "E-101", "E-102" });
    const pdf::PDFPageTransform::Result leveled = pdf::PDFPageTransform::level(&document, 0, QPointF(100, 400), getLineEnd());
    QVERIFY(leveled.isSuccess());
    const pdf::PDFPageTransform::Result cropped = pdf::PDFPageTransform::cropAsNewPage(leveled.document.data(), 0, QRectF(120, 120, 400, 260), "Detail");
    QVERIFY(cropped.isSuccess());

    const pdf::PDFDocument read = writeAndRead(m_directory, "page-transform.pdf", *cropped.document);
    QCOMPARE(read.getCatalog()->getPageCount(), size_t(3));
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(&read, 1), QString("Detail"));
    QCOMPARE(read.getCatalog()->getPage(1)->getMediaBox(), QRectF(120, 120, 400, 260));
    QCOMPARE(read.getCatalog()->getPage(0)->getAnnotations().size(), size_t(5));

    // The written sheet is drawn as the leveled sheet
    const QImage expected = renderPage(*cropped.document, 0, 0.5);
    const QImage actual = renderPage(read, 0, 0.5);
    QCOMPARE(actual, expected);
}

void PageTransformTest::toolsInEditor()
{
    const pdf::PDFDocument document = addLabels(createDocument(), { "E-101" });
    pdf::PDFDocumentWriter writer(nullptr);
    const QString fileName = m_directory.filePath("tools.pdf");
    QVERIFY(writer.write(fileName, &document, false));

    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

    QAction* levelAction = m_window->findChild<QAction*>("actionLevelPage");
    QAction* cropAction = m_window->findChild<QAction*>("actionCropAsNewPage");
    QAction* flipAction = m_window->findChild<QAction*>("actionFlipPageHorizontally");
    QVERIFY(levelAction && cropAction && flipAction && m_window->findChild<QAction*>("actionFlipPageVertically"));
    QVERIFY(!levelAction->icon().isNull());

    // The tools are in the group Drawing of the tab Pages
    pdfviewer::PDFRibbonGroup* group = m_window->getRibbon()->getPage("pages")->findGroup("drawing");
    QVERIFY(group);
    int buttons = 0;
    for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        buttons += (button->getAction() == levelAction || button->getAction() == cropAction || button->getAction() == flipAction) ? 1 : 0;
    }
    QCOMPARE(buttons, 3);

    pdfviewer::PDFProgramController* controller = m_window->getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(levelAction->isEnabled() && flipAction->isEnabled(), 10000);

    pdf::PDFWidget* widget = controller->getPdfWidget();
    QTRY_VERIFY_WITH_TIMEOUT(!widget->getDrawWidgetProxy()->getSnapshot().items.empty() &&
                             widget->getDrawWidgetProxy()->getSnapshot().items.front().compiledPage != nullptr, 10000);

    auto device = [widget](QPointF pagePoint)
    {
        const pdf::PDFWidgetSnapshot snapshot = widget->getDrawWidgetProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
        return item ? item->pageToDeviceMatrix.map(pagePoint).toPoint() : QPoint();
    };
    auto click = [widget, &device](QPointF pagePoint)
    {
        QWidget* target = widget->getDrawWidget()->getWidget();
        const QPoint position = device(pagePoint);
        QMouseEvent move(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &move);
        QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &release);
    };

    // Level: two clicks on the ends of the slanted line (snapped to them)
    const pdf::PDFDocument* before = controller->getDocument();
    levelAction->trigger();
    QVERIFY(levelAction->isChecked());
    click(QPointF(100, 400));
    click(getLineEnd());
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != before, 10000);
    QVERIFY(!levelAction->isChecked());
    const std::vector<pdf::PDFObjectReference> references = pdf::PDFOCRTextLayerWriter::getPageContentReferences(controller->getDocument(), 0);
    QCOMPARE(references.size(), size_t(3));
    const QByteArray wrapper = controller->getDocument()->getDecodedStream(controller->getDocument()->getObjectByReference(references.front()).getStream());
    const QTransform matrix = pdf::PDFPageTransform::getLevelMatrix(document.getCatalog()->getPage(0), -SLANT);
    QVERIFY2(wrapper.startsWith("q " + pdf::PDFDocumentBuilder::formatPDFReal(matrix.m11()).left(5)), wrapper.constData());

    // Undo returns the drawing
    QAction* undoAction = m_window->findChild<QAction*>("actionUndo");
    QVERIFY(undoAction);
    QTRY_VERIFY_WITH_TIMEOUT(undoAction->isEnabled(), 10000);
    undoAction->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(pdf::PDFOCRTextLayerWriter::getPageContentReferences(controller->getDocument(), 0).size(), size_t(1), 10000);

    // Crop as New Page: a rectangle by two clicks, the name is asked
    QTRY_VERIFY_WITH_TIMEOUT(!widget->getDrawWidgetProxy()->getSnapshot().items.empty() &&
                             widget->getDrawWidgetProxy()->getSnapshot().items.front().compiledPage != nullptr, 10000);
    cropAction->trigger();
    QVERIFY(cropAction->isChecked());
    bool dialogHandled = false;
    handleNextModalWidget([&](QWidget* modal)
    {
        QInputDialog* dialog = qobject_cast<QInputDialog*>(modal);
        if (!dialog)
        {
            modal->close();
            return;
        }
        dialogHandled = dialog->textValue() == QLatin1String("E-101 - Detail");
        dialog->setTextValue("Enlarged Plan");
        dialog->accept();
    });
    click(QPointF(130, 130));
    click(QPointF(530, 390));
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument()->getCatalog()->getPageCount() == 2, 10000);
    QVERIFY(dialogHandled);
    QCOMPARE(pdf::PDFOCRPagePreparer::getPageLabel(controller->getDocument(), 1), QString("Enlarged Plan"));
    const QRectF box = controller->getDocument()->getCatalog()->getPage(1)->getMediaBox();
    QVERIFY2(qAbs(box.width() - 400.0) < 15.0 && qAbs(box.height() - 260.0) < 15.0, qPrintable(QString("%1 x %2").arg(box.width()).arg(box.height())));
}

void PageTransformTest::workingArea()
{
    pdf::PDFDocument document = createDocument(3);
    pdf::PDFCMSManager cms(nullptr);
    pdf::PDFWidget widget(&cms, pdf::RendererEngine::QPainter, nullptr);
    pdf::PDFDrawWidgetProxy* proxy = widget.getDrawWidgetProxy();
    widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});

    pdf::PDFWorkingArea area(proxy, nullptr);
    QSignalSpy changedSpy(&area, &pdf::PDFWorkingArea::areasChanged);
    QVERIFY(!area.hasAnyArea());
    QVERIFY(area.getArea(0).isEmpty());
    QVERIFY(!area.zoomToArea(0));

    // Own area of a page (normalized)
    area.setArea(1, QRectF(QPointF(500, 400), QPointF(100, 100)));
    QCOMPARE(area.getArea(1), QRectF(100, 100, 400, 300));
    QVERIFY(area.hasOwnArea(1));
    QVERIFY(!area.hasOwnArea(0));
    QVERIFY(area.getArea(0).isEmpty());
    QVERIFY(area.hasAnyArea());
    QCOMPARE(changedSpy.count(), 1);

    // Invalid pages are ignored
    area.setArea(7, QRectF(0, 0, 10, 10));
    area.setArea(-1, QRectF(0, 0, 10, 10));
    QCOMPARE(changedSpy.count(), 1);

    // Area of all pages, own areas kept or replaced
    area.setAreaOfAllPages(0, QRectF(10, 20, 30, 40), false);
    QCOMPARE(area.getArea(0), QRectF(10, 20, 30, 40));
    QCOMPARE(area.getArea(2), QRectF(10, 20, 30, 40));
    QCOMPARE(area.getArea(1), QRectF(100, 100, 400, 300));

    // A page shown whole while the other pages keep the area of all pages
    area.clearArea(2);
    QVERIFY(area.getArea(2).isEmpty());
    QCOMPARE(area.getArea(0), QRectF(10, 20, 30, 40));
    area.setArea(2, QRectF(1, 2, 3, 4));
    QCOMPARE(area.getArea(2), QRectF(1, 2, 3, 4));
    area.setArea(2, QRectF());
    QCOMPARE(area.getArea(2), QRectF(10, 20, 30, 40));

    area.setAreaOfAllPages(0, QRectF(50, 60, 70, 80), true);
    QCOMPARE(area.getArea(1), QRectF(50, 60, 70, 80));
    QVERIFY(!area.hasOwnArea(1));

    // Areas follow the page objects, when the pages are moved
    area.clear();
    QVERIFY(!area.hasAnyArea());
    area.setArea(0, QRectF(100, 100, 200, 200));
    std::vector<pdf::PDFObjectReference> pages;
    for (size_t i = 0; i < document.getCatalog()->getPageCount(); ++i)
    {
        pages.push_back(document.getCatalog()->getPage(i)->getPageReference());
    }
    std::rotate(pages.begin(), pages.begin() + 1, pages.end());
    pdf::PDFDocumentBuilder builder(&document);
    builder.setPages(pages);
    pdf::PDFDocument moved = builder.build();
    widget.setDocument(pdf::PDFModifiedDocument(&moved, nullptr), {});
    QVERIFY(area.getArea(0).isEmpty());
    QCOMPARE(area.getArea(2), QRectF(100, 100, 200, 200));
    widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});
    QCOMPARE(area.getArea(0), QRectF(100, 100, 200, 200));

    // Area of all pages, which lies outside of a smaller sheet, does not dim the sheet as a whole
    auto isDrawn = [&area](const QRectF& rect)
    {
        area.setAreaOfAllPages(0, rect, true);
        QImage image(200, 200, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::red);
        QPainter painter(&image);
        pdf::PDFTextLayoutGetter layoutGetter(nullptr, 0);
        QList<pdf::PDFRenderError> errors;
        area.drawPage(&painter, 0, nullptr, layoutGetter, QTransform::fromScale(0.1, 0.1), pdf::PDFColorConvertor(), errors);
        painter.end();
        return image.pixelColor(5, 5) != QColor(Qt::red);
    };
    QVERIFY(isDrawn(QRectF(100, 100, 200, 200)));
    QVERIFY(!isDrawn(QRectF(5000, 5000, 200, 200)));

    // Modes
    QCOMPARE(area.getMode(), pdf::PDFWorkingArea::Mode::Dim);
    area.setMode(pdf::PDFWorkingArea::Mode::Hide);
    QCOMPARE(area.getMode(), pdf::PDFWorkingArea::Mode::Hide);
    QVERIFY(area.getDrawPriority() > 0);
}

void PageTransformTest::workingAreaOnAllPages()
{
    // Sheets of one set: landscape, stored portrait and shown landscape (/Rotate 90), another origin and size
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 600, 400));
    const pdf::PDFObjectReference rotatedPage = builder.appendPage(QRectF(0, 0, 400, 600));
    builder.setPageRotation(rotatedPage, pdf::PageRotation::Rotate90);
    builder.appendPage(QRectF(50, 50, 300, 200));
    pdf::PDFDocument document = builder.build();

    pdf::PDFCMSManager cms(nullptr);
    pdf::PDFWidget widget(&cms, pdf::RendererEngine::QPainter, nullptr);
    pdf::PDFDrawWidgetProxy* proxy = widget.getDrawWidgetProxy();
    widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});

    pdf::PDFWorkingArea area(proxy, nullptr);
    area.setArea(0, QRectF(100, 100, 300, 200));
    area.setAreaOfAllPages(0, area.getArea(0), true);
    QCOMPARE(area.getArea(0), QRectF(100, 100, 300, 200));
    QVERIFY(!area.hasOwnArea(0));

    // The same part of the displayed sheet on every sheet
    const QRectF displayed(0, 0, 600, 400);
    auto getDisplayedArea = [&](pdf::PDFInteger pageIndex)
    {
        const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(document.getCatalog()->getPage(size_t(pageIndex)), displayed);
        return matrix.mapRect(area.getArea(pageIndex));
    };
    auto isSame = [](const QRectF& a, const QRectF& b)
    {
        return qAbs(a.left() - b.left()) < 1e-6 && qAbs(a.top() - b.top()) < 1e-6 && qAbs(a.right() - b.right()) < 1e-6 && qAbs(a.bottom() - b.bottom()) < 1e-6;
    };
    const QRectF expected = getDisplayedArea(0);
    QVERIFY(isSame(expected, QRectF(100, 100, 300, 200)));
    for (pdf::PDFInteger pageIndex : { 1, 2 })
    {
        const QRectF actual = getDisplayedArea(pageIndex);
        QVERIFY2(isSame(actual, expected), qPrintable(QString("page %1: %2 %3 %4 %5").arg(pageIndex).arg(actual.left()).arg(actual.top()).arg(actual.right()).arg(actual.bottom())));
    }
    QVERIFY(isSame(area.getArea(1), QRectF(100, 100, 200, 300)));
    QVERIFY(isSame(area.getArea(2), QRectF(100, 100, 150, 100)));

    // An area, which misses its page, does not hide the page: nothing is drawn over it
    area.clear();
    area.setMode(pdf::PDFWorkingArea::Mode::Hide);
    auto getCoveredPixels = [&](pdf::PDFInteger pageIndex)
    {
        QImage image(60, 40, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        pdf::PDFTextLayoutGetter layoutGetter(nullptr, pageIndex);
        QList<pdf::PDFRenderError> errors;
        const QTransform matrix = pdf::PDFRenderer::createPagePointToDevicePointMatrix(document.getCatalog()->getPage(size_t(pageIndex)), QRectF(0, 0, 60, 40));
        area.drawPage(&painter, pageIndex, nullptr, layoutGetter, matrix, pdf::PDFColorConvertor(), errors);
        painter.end();
        int covered = 0;
        for (int y = 0; y < image.height(); ++y)
        {
            for (int x = 0; x < image.width(); ++x)
            {
                covered += qAlpha(image.pixel(x, y)) > 200 ? 1 : 0;
            }
        }
        return covered;
    };
    area.setArea(0, QRectF(100, 100, 300, 200));
    const int covered = getCoveredPixels(0);
    QVERIFY2(covered > 60 * 40 / 2 && covered < 60 * 40, qPrintable(QString::number(covered)));
    area.setArea(2, QRectF(700, 700, 100, 100));
    QCOMPARE(getCoveredPixels(2), 0);

    // Areas of removed pages are not areas of the document (Clear Area has nothing to clear),
    // they are back with their pages (undo)
    area.clear();
    area.setArea(0, QRectF(100, 100, 300, 200));
    QVERIFY(area.hasAnyArea());
    pdf::PDFDocumentBuilder removeBuilder(&document);
    removeBuilder.setPages({ document.getCatalog()->getPage(1)->getPageReference(), document.getCatalog()->getPage(2)->getPageReference() });
    pdf::PDFDocument removed = removeBuilder.build();
    widget.setDocument(pdf::PDFModifiedDocument(&removed, nullptr), {});
    QVERIFY(!area.hasAnyArea());
    widget.setDocument(pdf::PDFModifiedDocument(&document, nullptr), {});
    QVERIFY(area.hasAnyArea());
    QCOMPARE(area.getArea(0), QRectF(100, 100, 300, 200));
}

void PageTransformTest::workingAreaInEditor()
{
    // Thick lines stay dark when the panels of the editor leave a small view (Windows)
    const pdf::PDFDocument document = createDocument(2, 8.0);
    pdf::PDFDocumentWriter writer(nullptr);
    const QString fileName = m_directory.filePath("working area.pdf");
    QVERIFY(writer.write(fileName, &document, false));

    m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
    m_window->resize(1400, 900);
    m_window->show();
    QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));

    QAction* areaAction = m_window->findChild<QAction*>("actionWorkingArea");
    QAction* allPagesAction = m_window->findChild<QAction*>("actionWorkingAreaAllPages");
    QAction* clearAction = m_window->findChild<QAction*>("actionClearWorkingArea");
    QAction* hideAction = m_window->findChild<QAction*>("actionHideOutsideWorkingArea");
    QVERIFY(areaAction && allPagesAction && clearAction && hideAction);
    QVERIFY(!areaAction->icon().isNull() && !allPagesAction->icon().isNull() && !clearAction->icon().isNull() && !hideAction->icon().isNull());

    // The commands are in the group Working Area of the tab Pages
    pdfviewer::PDFRibbonGroup* group = m_window->getRibbon()->getPage("pages")->findGroup("workingArea");
    QVERIFY(group);
    int buttons = 0;
    for (pdfviewer::PDFRibbonButton* button : group->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        QAction* action = button->getAction();
        buttons += (action == areaAction || action == allPagesAction || action == clearAction || action == hideAction) ? 1 : 0;
    }
    QCOMPARE(buttons, 4);

    pdfviewer::PDFProgramController* controller = m_window->getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(areaAction->isEnabled(), 10000);
    QVERIFY(!allPagesAction->isEnabled());
    QVERIFY(!clearAction->isEnabled());

    pdf::PDFWidget* widget = controller->getPdfWidget();
    pdf::PDFWorkingArea* workingArea = controller->getWorkingArea();
    QVERIFY(workingArea);
    QTRY_VERIFY_WITH_TIMEOUT(!widget->getDrawWidgetProxy()->getSnapshot().items.empty() &&
                             widget->getDrawWidgetProxy()->getSnapshot().items.front().compiledPage != nullptr, 10000);

    auto device = [widget](QPointF pagePoint)
    {
        const pdf::PDFWidgetSnapshot snapshot = widget->getDrawWidgetProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
        return item ? item->pageToDeviceMatrix.map(pagePoint).toPoint() : QPoint();
    };
    auto click = [widget, &device](QPointF pagePoint)
    {
        QWidget* target = widget->getDrawWidget()->getWidget();
        const QPoint position = device(pagePoint);
        QMouseEvent move(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &move);
        QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(target, &release);
    };

    // Dark pixels of the page outside of the working area and the gray level of a blank place outside of it
    const QRectF areaRect(600, 100, 400, 250);
    auto measure = [widget](const QRectF& pageArea, QPointF blankPoint, int* darkPixels, int* blankGray)
    {
        const pdf::PDFWidgetSnapshot snapshot = widget->getDrawWidgetProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
        if (!item || !item->compiledPage)
        {
            return false;
        }
        const QImage image = widget->getDrawWidget()->getWidget()->grab().toImage().convertToFormat(QImage::Format_RGB32);
        const QRect pageRect = item->pageToDeviceMatrix.mapRect(QRectF(0, 0, 1224, 792)).toAlignedRect().intersected(image.rect());
        const QRect areaDevice = item->pageToDeviceMatrix.mapRect(pageArea).toAlignedRect().adjusted(-3, -3, 3, 3);
        *darkPixels = 0;
        for (int y = pageRect.top(); y <= pageRect.bottom(); ++y)
        {
            for (int x = pageRect.left(); x <= pageRect.right(); ++x)
            {
                if (!areaDevice.contains(x, y) && qGray(image.pixel(x, y)) < 100)
                {
                    ++*darkPixels;
                }
            }
        }
        const QPoint blank = item->pageToDeviceMatrix.map(blankPoint).toPoint();
        if (!image.rect().contains(blank))
        {
            return false;
        }
        *blankGray = qGray(image.pixel(blank));
        return true;
    };

    int darkPixels = 0;
    int blankGray = 0;
    // The whole page in the view (the zoom of the opened document depends on the settings and
    // on the size of the ribbon), the page is drawn asynchronously (raster cache), wait for its content
    widget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    QTRY_VERIFY2_WITH_TIMEOUT(measure(areaRect, QPointF(560, 225), &darkPixels, &blankGray) && darkPixels > 100,
                              qPrintable(QString("dark pixels %1, zoom %2").arg(darkPixels).arg(widget->getDrawWidgetProxy()->getZoom())), 10000);
    QVERIFY2(darkPixels > 100, qPrintable(QString::number(darkPixels)));
    QVERIFY(blankGray > 245);

    // Two clicks pick the area, the view zooms to it
    const pdf::PDFReal zoomBefore = widget->getDrawWidgetProxy()->getZoom();
    areaAction->trigger();
    QVERIFY(areaAction->isChecked());

    // Two clicks at one place are no area (the whole sheet would be hidden), the tool waits for a rectangle
    click(areaRect.topLeft());
    click(areaRect.topLeft());
    QTest::qWait(100);
    QVERIFY(!workingArea->hasAnyArea());
    QVERIFY(areaAction->isChecked());
    QCOMPARE(widget->getDrawWidgetProxy()->getZoom(), zoomBefore);
    click(areaRect.topLeft());
    click(areaRect.bottomRight());
    QTRY_VERIFY_WITH_TIMEOUT(workingArea->hasAnyArea(), 10000);
    QVERIFY(!areaAction->isChecked());
    const QRectF picked = workingArea->getArea(0);
    QVERIFY2(qAbs(picked.left() - 600) < 5 && qAbs(picked.right() - 1000) < 5 && qAbs(picked.top() - 100) < 5 && qAbs(picked.bottom() - 350) < 5,
             qPrintable(QString("%1 %2 %3 %4").arg(picked.left()).arg(picked.top()).arg(picked.right()).arg(picked.bottom())));
    QVERIFY(widget->getDrawWidgetProxy()->getZoom() > zoomBefore * 1.5);
    QVERIFY(workingArea->getArea(1).isEmpty());
    QVERIFY(allPagesAction->isEnabled());
    QVERIFY(clearAction->isEnabled());

    // The whole page in the view: the drawing outside of the area is dimmed
    widget->getDrawWidgetProxy()->performOperation(pdf::PDFDrawWidgetProxy::ZoomFit);
    QTRY_VERIFY_WITH_TIMEOUT(measure(picked, QPointF(560, 225), &darkPixels, &blankGray) && darkPixels == 0 && blankGray < 235 && blankGray > 150, 10000);

    // Hidden: the paper is drawn over the drawing
    hideAction->setChecked(true);
    QCOMPARE(workingArea->getMode(), pdf::PDFWorkingArea::Mode::Hide);
    QTRY_VERIFY_WITH_TIMEOUT(measure(picked, QPointF(560, 225), &darkPixels, &blankGray) && darkPixels == 0 && blankGray > 245, 10000);
    hideAction->setChecked(false);

    // On all pages
    allPagesAction->trigger();
    QCOMPARE(workingArea->getArea(1), picked);

    // Clear shows the whole sheets
    clearAction->trigger();
    QVERIFY(!workingArea->hasAnyArea());
    QVERIFY(!clearAction->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(measure(picked, QPointF(560, 225), &darkPixels, &blankGray) && darkPixels > 100 && blankGray > 245, 10000);

    // A newly opened document starts without the areas
    workingArea->setArea(0, picked);
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(!workingArea->hasAnyArea(), 10000);
}

void PageTransformTest::realDocument()
{
    // PDF4QT_PAGE_TRANSFORM_TEST_FILE = a plan set: the first sheet is turned by 1.5
    // degrees by Level, the middle of the turned sheet is cropped as a new page.
    // PDF4QT_PAGE_TRANSFORM_TEST_OUTPUT = written document, PNG images of both pages next to it.
    const QString fileName = qEnvironmentVariable("PDF4QT_PAGE_TRANSFORM_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_PAGE_TRANSFORM_TEST_FILE is not set");
    }

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const pdf::PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK, qPrintable(reader.getErrorMessage()));

    const pdf::PDFPage* page = document.getCatalog()->getPage(0);
    const QRectF box = page->getCropBox();
    const QPointF first = box.center() - QPointF(box.width() / 4.0, 0.0);
    const QPointF second = first + QPointF(box.width() / 2.0, box.width() / 2.0 * std::tan(qDegreesToRadians(-1.5)));

    QElapsedTimer timer;
    timer.start();
    const pdf::PDFPageTransform::Result leveled = pdf::PDFPageTransform::level(&document, 0, first, second);
    QVERIFY2(leveled.isSuccess(), qPrintable(leveled.errorMessage));
    const qint64 levelTime = timer.restart();

    const QRectF area(box.center() - QPointF(box.width() / 6.0, box.height() / 6.0), QSizeF(box.width() / 3.0, box.height() / 3.0));
    const pdf::PDFPageTransform::Result cropped = pdf::PDFPageTransform::cropAsNewPage(leveled.document.data(), 0, area, QString());
    QVERIFY2(cropped.isSuccess(), qPrintable(cropped.errorMessage));
    const qint64 cropTime = timer.restart();

    qInfo().noquote() << QString("Pages %1, angle %2, markups moved %3, viewports %4 / %5, level %6 ms, crop %7 ms, new page '%8'")
                         .arg(cropped.document->getCatalog()->getPageCount()).arg(leveled.angle).arg(leveled.movedMarkupCount)
                         .arg(leveled.viewportCount).arg(cropped.viewportCount).arg(levelTime).arg(cropTime)
                         .arg(pdf::PDFOCRPagePreparer::getPageLabel(cropped.document.data(), 1));

    const QString output = qEnvironmentVariable("PDF4QT_PAGE_TRANSFORM_TEST_OUTPUT");
    if (!output.isEmpty())
    {
        pdf::PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(output, cropped.document.data(), false));
        for (pdf::PDFInteger pageIndex : { pdf::PDFInteger(0), pdf::PDFInteger(1) })
        {
            const pdf::PDFPage* outputPage = cropped.document->getCatalog()->getPage(pageIndex);
            const qreal scale = 1600.0 / qMax(outputPage->getRotatedMediaBox().width(), outputPage->getRotatedMediaBox().height());
            renderPage(*cropped.document, pageIndex, scale).save(output + QString("-page%1.png").arg(pageIndex + 1));
        }
    }
}

QTEST_MAIN(PageTransformTest)
#include "tst_pagetransformtest.moc"
