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

#include "pdfrevisionoverlay.h"
#include "pdfrevisionoverlaywidget.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"

#include <QtTest>
#include <QTimer>
#include <QAction>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QSlider>
#include <QSpinBox>
#include <QToolBar>
#include <QSettings>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QStandardPaths>
#include <QRandomGenerator>

#include <functional>
#include <memory>

/// Tests of the live overlay of another revision in the page view (PDFRevisionOverlay,
/// PDFRevisionOverlayWidget and the ribbon action Markup > Revisions > Overlay Revision)
class RevisionOverlayTest : public QObject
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

    // Core
    void pageLabels();
    void findOldPage();
    void inkAndTintedImages();
    void imageResolution();
    void automaticAlignment();
    void automaticAlignmentOfRotatedPage();
    void overlayOfShiftedRevision();
    void cornerAndCenterAlignment();
    void invalidPages();
    void cancellation();

    // Widget and the editor
    void widgetStates();
    void widgetSettingsRemembered();
    void ribbonAction();

    // Real documents
    void realDocument();

private:
    using DrawFunction = std::function<void(QPainter*)>;

    struct PageDescription
    {
        QSizeF size;
        DrawFunction draw;
        QString label;
        pdf::PageRotation rotation = pdf::PageRotation::None;
    };

    static pdf::PDFDocument createDocument(const std::vector<PageDescription>& pages);
    static void drawPlan(QPainter* painter, QPointF offset);
    static pdf::PDFDocument readDocument(const QString& fileName);
    static QString writeDocument(const QTemporaryDir& directory, const QString& name, const pdf::PDFDocument& document);
    static void handleNextModalWidget(std::function<void(QWidget*)> function);

    /// Composes the overlay the same way as the view: the new page is tinted by the screen
    /// composition, the old page tinted and aligned is multiplied over it
    static QImage composeOverlay(const pdf::PDFDocument* oldDocument,
                                 const pdf::PDFDocument* newDocument,
                                 const pdf::PDFRevisionOverlay& overlay,
                                 const pdf::PDFRevisionOverlay::Alignment& alignment,
                                 pdf::PDFReal resolution);

    static bool isOldColor(QRgb pixel) { return qRed(pixel) > 150 && qGreen(pixel) < 100 && qBlue(pixel) < 100; }
    static bool isNewColor(QRgb pixel) { return qGreen(pixel) > 100 && qRed(pixel) < 70 && qBlue(pixel) < 100; }
    static int countPixels(const QImage& image, const std::function<bool(QRgb)>& predicate);

    QTemporaryDir m_directory;
};

pdf::PDFDocument RevisionOverlayTest::createDocument(const std::vector<PageDescription>& pages)
{
    pdf::PDFDocumentBuilder builder;
    bool hasLabels = false;
    for (const PageDescription& page : pages)
    {
        pdf::PDFPageContentStreamBuilder contentBuilder(&builder);
        QPainter* painter = contentBuilder.beginNewPage(QRectF(QPointF(0, 0), page.size));
        if (page.draw)
        {
            page.draw(painter);
        }
        contentBuilder.end(painter);

        if (page.rotation != pdf::PageRotation::None)
        {
            builder.setPageRotation(builder.getPages().back(), page.rotation);
        }

        hasLabels = hasLabels || !page.label.isEmpty();
    }

    if (hasLabels)
    {
        // Each page has its own label (prefix only), as the sheet numbers of a plan set
        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("PageLabels");
        factory.beginDictionary();
        factory.beginDictionaryItem("Nums");
        factory.beginArray();
        for (size_t i = 0; i < pages.size(); ++i)
        {
            factory << pdf::PDFInteger(i);
            factory.beginDictionary();
            factory.beginDictionaryItem("P");
            factory << pages[i].label;
            factory.endDictionaryItem();
            factory.endDictionary();
        }
        factory.endArray();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(builder.getCatalogReference(), factory.takeObject());
    }

    return builder.build();
}

void RevisionOverlayTest::drawPlan(QPainter* painter, QPointF offset)
{
    painter->save();
    painter->translate(offset);
    painter->setPen(QPen(Qt::black, 2));
    painter->drawRect(QRectF(40, 40, 520, 700));
    QRandomGenerator generator(7);
    for (int i = 0; i < 60; ++i)
    {
        const QPointF p1(60 + generator.bounded(480), 60 + generator.bounded(660));
        const QPointF p2 = p1 + QPointF(generator.bounded(-60, 60), generator.bounded(-60, 60));
        painter->drawLine(p1, p2);
    }
    painter->restore();
}

pdf::PDFDocument RevisionOverlayTest::readDocument(const QString& fileName)
{
    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    pdf::PDFDocument document = reader.readFromFile(fileName);
    if (reader.getReadingResult() != pdf::PDFDocumentReader::Result::OK)
    {
        qWarning() << "Cannot read" << fileName << reader.getErrorMessage();
    }
    return document;
}

QString RevisionOverlayTest::writeDocument(const QTemporaryDir& directory, const QString& name, const pdf::PDFDocument& document)
{
    const QString fileName = directory.filePath(name);
    pdf::PDFDocumentWriter writer(nullptr);
    if (!writer.write(fileName, &document, false))
    {
        qWarning() << "Cannot write" << fileName;
    }
    return fileName;
}

void RevisionOverlayTest::handleNextModalWidget(std::function<void(QWidget*)> function)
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

QImage RevisionOverlayTest::composeOverlay(const pdf::PDFDocument* oldDocument,
                                           const pdf::PDFDocument* newDocument,
                                           const pdf::PDFRevisionOverlay& overlay,
                                           const pdf::PDFRevisionOverlay::Alignment& alignment,
                                           pdf::PDFReal resolution)
{
    pdf::PDFVisualCompareSettings settings;
    settings.resolution = resolution;
    pdf::PDFVisualCompare compare(oldDocument, newDocument, settings);
    QImage result = compare.renderPage(newDocument, alignment.newPageIndex, 1.0, nullptr).convertToFormat(QImage::Format_RGB32);

    QTransform imageToOldPage;
    const QImage oldImage = overlay.renderOldPage(alignment.oldPageIndex, resolution, &imageToOldPage, nullptr);
    const QImage tinted = pdf::PDFRevisionOverlay::createTintedImage(pdf::PDFRevisionOverlay::createInkImage(oldImage), overlay.getSettings().oldColor, false);

    QPainter painter(&result);
    painter.setCompositionMode(QPainter::CompositionMode_Screen);
    painter.fillRect(result.rect(), overlay.getSettings().newColor);
    painter.setCompositionMode(QPainter::CompositionMode_Multiply);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setTransform(imageToOldPage * alignment.oldPageToNewPage * pdf::PDFRevisionOverlay::getPageToImageMatrix(newDocument, alignment.newPageIndex, result.size()));
    painter.drawImage(QPointF(0, 0), tinted);
    painter.end();
    return result;
}

int RevisionOverlayTest::countPixels(const QImage& image, const std::function<bool(QRgb)>& predicate)
{
    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    int count = 0;
    for (int y = 0; y < rgb.height(); ++y)
    {
        const QRgb* line = reinterpret_cast<const QRgb*>(rgb.constScanLine(y));
        for (int x = 0; x < rgb.width(); ++x)
        {
            count += predicate(line[x]) ? 1 : 0;
        }
    }
    return count;
}

void RevisionOverlayTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the application are not touched by the test
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Revision Overlay Test");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.filePath("settings"));
    QSettings().clear();
}

void RevisionOverlayTest::cleanupTestCase()
{
    QSettings().clear();
}

void RevisionOverlayTest::pageLabels()
{
    const QSizeF letter(612, 792);
    const pdf::PDFDocument labelled = createDocument({ { letter, {}, "A1.0" }, { letter, {}, "E1.1" }, { letter, {}, "E1.2" } });
    QCOMPARE(pdf::PDFRevisionOverlay::getPageLabels(&labelled), std::vector<QString>({ "A1.0", "E1.1", "E1.2" }));

    const pdf::PDFDocument plain = createDocument({ { letter, {} }, { letter, {} } });
    QCOMPARE(pdf::PDFRevisionOverlay::getPageLabels(&plain), std::vector<QString>({ QString(), QString() }));
    QVERIFY(pdf::PDFRevisionOverlay::getPageLabels(nullptr).empty());
}

void RevisionOverlayTest::findOldPage()
{
    const std::vector<QString> oldLabels = { "E1.1", "E1.2", "E1.3" };
    const std::vector<QString> newLabels = { "E0.1", "e 1.2", "E1.1", "E9.9" };

    // A new sheet, which is not in the old set, is paired with the page of the same number
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage(oldLabels, newLabels, 0), pdf::PDFInteger(0));
    // Labels are compared without the case and the spaces
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage(oldLabels, newLabels, 1), pdf::PDFInteger(1));
    // Sheets reordered in the new set
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage(oldLabels, newLabels, 2), pdf::PDFInteger(0));
    // Neither the label, nor the page
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage(oldLabels, newLabels, 3), pdf::PDFInteger(-1));
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage(oldLabels, newLabels, 4), pdf::PDFInteger(-1));
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage(oldLabels, newLabels, -1), pdf::PDFInteger(-1));

    // Ambiguous labels are paired by the order
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage({ "X", "Y", "X" }, { "Y", "X" }, 1), pdf::PDFInteger(1));
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage({ "X", "Y", "X" }, { "Y", "X" }, 0), pdf::PDFInteger(1));

    // Documents without labels are paired by the order
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage({ QString(), QString() }, { QString(), QString(), QString() }, 1), pdf::PDFInteger(1));
    QCOMPARE(pdf::PDFRevisionOverlay::findOldPage({ QString(), QString() }, { QString(), QString(), QString() }, 2), pdf::PDFInteger(-1));
}

void RevisionOverlayTest::inkAndTintedImages()
{
    QImage image(4, 1, QImage::Format_RGB32);
    image.setPixel(0, 0, qRgb(255, 255, 255));
    image.setPixel(1, 0, qRgb(0, 0, 0));
    image.setPixel(2, 0, qRgb(128, 128, 128));
    image.setPixel(3, 0, qRgb(0, 0, 255));

    const QImage ink = pdf::PDFRevisionOverlay::createInkImage(image);
    QCOMPARE(ink.format(), QImage::Format_Grayscale8);
    QCOMPARE(int(ink.constScanLine(0)[0]), 0);
    QCOMPARE(int(ink.constScanLine(0)[1]), 255);
    QCOMPARE(int(ink.constScanLine(0)[2]), 127);
    QVERIFY(ink.constScanLine(0)[3] > 200);

    const QColor red(230, 20, 20);
    const QImage light = pdf::PDFRevisionOverlay::createTintedImage(ink, red, false);
    QCOMPARE(light.pixel(0, 0), qRgb(255, 255, 255));
    QCOMPARE(light.pixel(1, 0), red.rgb());
    QCOMPARE(qRed(light.pixel(2, 0)), 243);

    const QImage dark = pdf::PDFRevisionOverlay::createTintedImage(ink, red, true);
    QCOMPARE(dark.pixel(0, 0), qRgb(0, 0, 0));
    QCOMPARE(dark.pixel(1, 0), red.rgb());

    QVERIFY(pdf::PDFRevisionOverlay::createInkImage(QImage()).isNull());
    QVERIFY(pdf::PDFRevisionOverlay::createTintedImage(QImage(), red, false).isNull());
}

void RevisionOverlayTest::imageResolution()
{
    const QSizeF letter(612, 792);
    const QSizeF archD(2592, 1728);
    constexpr qint64 limit = pdfviewer::PDFRevisionOverlayWidget::MAXIMAL_IMAGE_PIXELS;

    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(20.0, letter, limit), 25.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(40.0, letter, limit), 50.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(80.0, letter, limit), 100.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(100.0, letter, limit), 100.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(110.0, letter, limit), 150.0);
    // Resolution slightly above a level (by less than 5 %) is drawn from the image of the level
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(103.0, letter, limit), 100.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(160.0, letter, limit), 200.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(500.0, QSizeF(288, 288), limit), 600.0);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(5000.0, QSizeF(288, 288), limit), 600.0);

    // A large sheet is limited by the pixel count (36 x 24 inches)
    const pdf::PDFReal archDResolution = pdf::PDFRevisionOverlay::getImageResolution(5000.0, archD, limit);
    QCOMPARE(archDResolution, std::floor(std::sqrt(limit / (36.0 * 24.0))));
    QVERIFY(36.0 * archDResolution * 24.0 * archDResolution <= limit);
    QCOMPARE(pdf::PDFRevisionOverlay::getImageResolution(100.0, archD, limit), 100.0);
}

void RevisionOverlayTest::automaticAlignment()
{
    const QSizeF letter(612, 792);

    // The new revision is moved by 0.2 inch right and 0.1 inch down (in the painter, whose y axis goes down)
    const pdf::PDFDocument oldDocument = createDocument({ { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); } } });
    const pdf::PDFDocument newDocument = createDocument({ { letter, [](QPainter* painter) { drawPlan(painter, QPointF(14.4, 7.2)); } } });

    pdf::PDFRevisionOverlay overlay(&oldDocument, &newDocument, pdf::PDFRevisionOverlaySettings());
    const pdf::PDFRevisionOverlay::Alignment alignment = overlay.align(0, 0);
    QVERIFY2(alignment.isValid(), qPrintable(alignment.errorMessage));
    QVERIFY(!alignment.oldImage.isNull());
    QCOMPARE(alignment.oldImage.width(), qRound(612 * 100.0 / 72.0));

    // Shift of the visible page in millimeters, one pixel at 100 ppi is 0.254 mm
    QVERIFY2(qAbs(alignment.shiftMM.x() - 5.08) <= 0.3, qPrintable(QString::number(alignment.shiftMM.x())));
    QVERIFY2(qAbs(alignment.shiftMM.y() - 2.54) <= 0.3, qPrintable(QString::number(alignment.shiftMM.y())));

    // In the user space of the page (y axis goes up) it is a translation
    QVERIFY(alignment.oldPageToNewPage.isAffine());
    QVERIFY(qAbs(alignment.oldPageToNewPage.m11() - 1.0) < 1e-6);
    QVERIFY(qAbs(alignment.oldPageToNewPage.m22() - 1.0) < 1e-6);
    QVERIFY2(qAbs(alignment.oldPageToNewPage.dx() - 14.4) <= 1.0, qPrintable(QString::number(alignment.oldPageToNewPage.dx())));
    QVERIFY2(qAbs(alignment.oldPageToNewPage.dy() + 7.2) <= 1.0, qPrintable(QString::number(alignment.oldPageToNewPage.dy())));

    // Image of the old page maps to the old page
    const QPointF corner = alignment.oldImageToOldPage.map(QPointF(0, 0));
    QVERIFY(qAbs(corner.x()) < 1.0);
    QVERIFY(qAbs(corner.y() - 792.0) < 1.0);
}

void RevisionOverlayTest::automaticAlignmentOfRotatedPage()
{
    // Sheet rotated by 90 degrees (landscape drawing in a portrait media box), the shift
    // is reported in the coordinates of the visible page
    const QSizeF letter(612, 792);
    const pdf::PDFDocument oldDocument = createDocument({ { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); }, QString(), pdf::PageRotation::Rotate90 } });
    const pdf::PDFDocument newDocument = createDocument({ { letter, [](QPainter* painter) { drawPlan(painter, QPointF(14.4, 0)); }, QString(), pdf::PageRotation::Rotate90 } });

    pdf::PDFRevisionOverlay overlay(&oldDocument, &newDocument, pdf::PDFRevisionOverlaySettings());
    const pdf::PDFRevisionOverlay::Alignment alignment = overlay.align(0, 0);
    QVERIFY2(alignment.isValid(), qPrintable(alignment.errorMessage));
    QCOMPARE(alignment.oldImage.width(), qRound(792 * 100.0 / 72.0));

    // Translation along x of the media box is the vertical shift of the rotated page
    QVERIFY2(qAbs(alignment.shiftMM.x()) <= 0.3, qPrintable(QString::number(alignment.shiftMM.x())));
    QVERIFY2(qAbs(qAbs(alignment.shiftMM.y()) - 5.08) <= 0.3, qPrintable(QString::number(alignment.shiftMM.y())));
    QVERIFY2(qAbs(alignment.oldPageToNewPage.dx() - 14.4) <= 1.0, qPrintable(QString::number(alignment.oldPageToNewPage.dx())));
    QVERIFY2(qAbs(alignment.oldPageToNewPage.dy()) <= 1.0, qPrintable(QString::number(alignment.oldPageToNewPage.dy())));

    // The overlay of the aligned drawing has no color, except the moved frame
    const QImage composed = composeOverlay(&oldDocument, &newDocument, overlay, alignment, 100.0);
    QVERIFY2(countPixels(composed, isOldColor) < 40, qPrintable(QString::number(countPixels(composed, isOldColor))));
    QVERIFY2(countPixels(composed, isNewColor) < 40, qPrintable(QString::number(countPixels(composed, isNewColor))));
}

void RevisionOverlayTest::overlayOfShiftedRevision()
{
    const QSizeF letter(612, 792);

    // Old revision: plan with a removed fixture (square at 100, 100), new revision:
    // the same plan moved by 0.3 inch with an added fixture (square at 400, 500)
    const QPointF shift(21.6, -14.4);
    const pdf::PDFDocument oldDocument = createDocument({ { letter, [](QPainter* painter)
    {
        drawPlan(painter, QPointF(0, 0));
        painter->fillRect(QRectF(100, 100, 30, 30), Qt::black);
    } } });
    const pdf::PDFDocument newDocument = createDocument({ { letter, [shift](QPainter* painter)
    {
        drawPlan(painter, shift);
        painter->fillRect(QRectF(QPointF(400, 500) + shift, QSizeF(30, 30)), Qt::black);
    } } });

    pdf::PDFRevisionOverlay overlay(&oldDocument, &newDocument, pdf::PDFRevisionOverlaySettings());
    const pdf::PDFRevisionOverlay::Alignment alignment = overlay.align(0, 0);
    QVERIFY2(alignment.isValid(), qPrintable(alignment.errorMessage));

    // At 100 ppi a fixture has about 42 x 42 pixels, the lines of the plan are dark
    const QImage composed = composeOverlay(&oldDocument, &newDocument, overlay, alignment, 100.0);
    const int oldPixels = countPixels(composed, isOldColor);
    const int newPixels = countPixels(composed, isNewColor);
    QVERIFY2(oldPixels > 1400 && oldPixels < 2100, qPrintable(QString::number(oldPixels)));
    QVERIFY2(newPixels > 1400 && newPixels < 2100, qPrintable(QString::number(newPixels)));

    // The removed fixture is red at its old place, the added one green at its new place
    const QTransform newPageToImage = pdf::PDFRevisionOverlay::getPageToImageMatrix(&newDocument, 0, composed.size());
    const QTransform painterToPage = QTransform(1, 0, 0, -1, 0, 792);
    const QPointF removedCenter = newPageToImage.map(alignment.oldPageToNewPage.map(painterToPage.map(QPointF(115, 115))));
    const QPointF addedCenter = newPageToImage.map(painterToPage.map(QPointF(415, 515) + shift));
    QVERIFY(isOldColor(composed.pixel(removedCenter.toPoint())));
    QVERIFY(isNewColor(composed.pixel(addedCenter.toPoint())));

    // At a higher resolution the image of the old page is larger and still aligned
    const QImage composedLarge = composeOverlay(&oldDocument, &newDocument, overlay, alignment, 200.0);
    QCOMPARE(composedLarge.width(), qRound(612 * 200.0 / 72.0));
    const int oldPixelsLarge = countPixels(composedLarge, isOldColor);
    QVERIFY2(oldPixelsLarge > 4 * 1400 && oldPixelsLarge < 4 * 2100, qPrintable(QString::number(oldPixelsLarge)));
}

void RevisionOverlayTest::cornerAndCenterAlignment()
{
    const pdf::PDFDocument oldDocument = createDocument({ { QSizeF(504, 720), [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); } } });
    const pdf::PDFDocument newDocument = createDocument({ { QSizeF(612, 792), [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); } } });

    pdf::PDFRevisionOverlaySettings settings;
    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageOrigin;
    pdf::PDFRevisionOverlay cornerOverlay(&oldDocument, &newDocument, settings);
    const pdf::PDFRevisionOverlay::Alignment corner = cornerOverlay.align(0, 0);
    QVERIFY(corner.isValid());
    QCOMPARE(corner.shiftMM, QPointF(0, 0));

    // Top left corners of the visible pages: the media boxes differ in the height by 72 points
    QVERIFY(qAbs(corner.oldPageToNewPage.dx()) < 1.0);
    QVERIFY(qAbs(corner.oldPageToNewPage.dy() - 72.0) < 1.0);

    settings.alignment = pdf::PDFVisualCompareSettings::Alignment::PageCenter;
    pdf::PDFRevisionOverlay centerOverlay(&oldDocument, &newDocument, settings);
    const pdf::PDFRevisionOverlay::Alignment center = centerOverlay.align(0, 0);
    QVERIFY(center.isValid());
    QVERIFY(qAbs(center.shiftMM.x() - 54.0 / 72.0 * 25.4) < 0.3);
    QVERIFY(qAbs(center.shiftMM.y() - 36.0 / 72.0 * 25.4) < 0.3);
    QVERIFY(qAbs(center.oldPageToNewPage.dx() - 54.0) < 1.0);
    QVERIFY(qAbs(center.oldPageToNewPage.dy() - 36.0) < 1.0);
}

void RevisionOverlayTest::invalidPages()
{
    const QSizeF letter(612, 792);
    const pdf::PDFDocument oldDocument = createDocument({ { letter, {} } });
    const pdf::PDFDocument newDocument = createDocument({ { letter, {} }, { letter, {} } });

    pdf::PDFRevisionOverlay overlay(&oldDocument, &newDocument, pdf::PDFRevisionOverlaySettings());
    QVERIFY(!overlay.align(-1, 0).isValid());
    QVERIFY(!overlay.align(1, 0).errorMessage.isEmpty());
    QVERIFY(!overlay.align(0, 2).errorMessage.isEmpty());

    // Blank pages are aligned without a shift
    const pdf::PDFRevisionOverlay::Alignment blank = overlay.align(0, 1);
    QVERIFY(blank.isValid());
    QCOMPARE(blank.shiftMM, QPointF(0, 0));

    QString errorMessage;
    QTransform imageToPage;
    QVERIFY(overlay.renderOldPage(5, 100.0, &imageToPage, &errorMessage).isNull());
    QVERIFY(!errorMessage.isEmpty());

    errorMessage.clear();
    const QImage image = overlay.renderOldPage(0, 50.0, &imageToPage, &errorMessage);
    QVERIFY(errorMessage.isEmpty());
    QCOMPARE(image.size(), QSize(qRound(612 * 50.0 / 72.0), qRound(792 * 50.0 / 72.0)));
    QVERIFY((imageToPage.map(QPointF(image.width(), 0)) - QPointF(612, 792)).manhattanLength() < 1.0);
}

void RevisionOverlayTest::cancellation()
{
    const QSizeF letter(612, 792);
    const pdf::PDFDocument document = createDocument({ { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); } } });

    pdf::PDFRevisionOverlay overlay(&document, &document, pdf::PDFRevisionOverlaySettings());
    QVERIFY(!overlay.isCancelled());
    overlay.cancel();
    QVERIFY(overlay.isCancelled());
    QVERIFY(!overlay.align(0, 0).isValid());

    QString errorMessage;
    QVERIFY(overlay.renderOldPage(0, 100.0, nullptr, &errorMessage).isNull());
    QVERIFY(!errorMessage.isEmpty());
}

void RevisionOverlayTest::widgetStates()
{
    QSettings().clear();

    const QSizeF letter(612, 792);
    pdf::PDFDocumentPointer oldDocument(new pdf::PDFDocument(createDocument({
        { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); }, "E1.1" },
        { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); }, "E1.2" } })));
    pdf::PDFDocumentPointer newDocument(new pdf::PDFDocument(createDocument({
        { letter, [](QPainter* painter) { drawPlan(painter, QPointF(7.2, 0)); }, "E1.2" },
        { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); }, "E2.0" },
        { letter, [](QPainter* painter) { drawPlan(painter, QPointF(0, 0)); }, "E3.0" } })));

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1200, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    pdf::PDFWidget* pdfWidget = window.getProgramController()->getPdfWidget();
    pdfviewer::PDFRevisionOverlayWidget widget(pdfWidget, nullptr);
    widget.setDocument(pdf::PDFModifiedDocument(newDocument, nullptr));
    QCOMPARE(widget.getStatusText(), QString("Open the old revision"));

    widget.setOldDocument(oldDocument, "plan-rev1.pdf");
    QVERIFY(widget.hasOldDocument());

    // Pairing: E1.2 by its label, E2.0 by its page number, E3.0 has no old page
    QCOMPARE(widget.getPageState(0).oldPageIndex, pdf::PDFInteger(1));
    QCOMPARE(widget.getPageState(1).oldPageIndex, pdf::PDFInteger(1));
    QCOMPARE(widget.getPageState(2).oldPageIndex, pdf::PDFInteger(-1));

    widget.requestPage(0);
    QVERIFY(widget.getPageState(0).pending);
    QTRY_VERIFY_WITH_TIMEOUT(widget.getPageState(0).aligned, 10000);
    QVERIFY(qAbs(widget.getPageState(0).shiftMM.x() - 2.54) < 0.3);
    QCOMPARE(widget.getPageState(0).resolution, 100.0);

    // Change of the annotations keeps the alignment, change of the content aligns again
    widget.setDocument(pdf::PDFModifiedDocument(newDocument, nullptr, pdf::PDFModifiedDocument::Annotation));
    QVERIFY(widget.getPageState(0).aligned);
    widget.setDocument(pdf::PDFModifiedDocument(newDocument, nullptr, pdf::PDFModifiedDocument::PageContents));
    QVERIFY(!widget.getPageState(0).aligned);

    // Old page chosen by the user
    widget.setOldPage(0, 0);
    QCOMPARE(widget.getPageState(0).oldPageIndex, pdf::PDFInteger(0));
    widget.requestPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(widget.getPageState(0).aligned, 10000);
    widget.setOldPage(0, -1);
    QCOMPARE(widget.getPageState(0).oldPageIndex, pdf::PDFInteger(1));

    // Alignment by the corners
    widget.requestPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(widget.getPageState(0).aligned, 10000);
    widget.setAlignment(pdf::PDFVisualCompareSettings::Alignment::PageOrigin);
    QVERIFY(!widget.getPageState(0).aligned);
    widget.requestPage(0);
    QTRY_VERIFY_WITH_TIMEOUT(widget.getPageState(0).aligned, 10000);
    QCOMPARE(widget.getPageState(0).shiftMM, QPointF(0, 0));

    // Removal of the document stops the overlay
    widget.setDocument(pdf::PDFModifiedDocument());
    QCOMPARE(widget.getPageState(0).oldPageIndex, pdf::PDFInteger(-1));

    // The window is closed while all its objects exist
    window.close();
}

void RevisionOverlayTest::widgetSettingsRemembered()
{
    QSettings().clear();

    pdfviewer::PDFEditorMainWindow window;
    pdf::PDFWidget* pdfWidget = window.getProgramController()->getPdfWidget();

    {
        pdfviewer::PDFRevisionOverlayWidget widget(pdfWidget, nullptr);
        QCOMPARE(widget.getOpacity(), 1.0);
        QVERIFY(widget.isNewRevisionColored());
        QCOMPARE(widget.getAlignment(), pdf::PDFVisualCompareSettings::Alignment::Automatic);

        widget.findChild<QSlider*>("revisionOverlayOpacitySlider")->setValue(40);
        QCOMPARE(widget.getOpacity(), 0.4);
        widget.setOldColor(QColor(0, 0, 255));
        widget.setNewRevisionColored(false);
        widget.setAlignment(pdf::PDFVisualCompareSettings::Alignment::PageCenter);
    }

    pdfviewer::PDFRevisionOverlayWidget widget(pdfWidget, nullptr);
    QCOMPARE(widget.getOpacity(), 0.4);
    QCOMPARE(widget.getOldColor(), QColor(0, 0, 255));
    QCOMPARE(widget.getNewColor(), pdf::PDFRevisionOverlaySettings().newColor);
    QVERIFY(!widget.isNewRevisionColored());
    QCOMPARE(widget.getAlignment(), pdf::PDFVisualCompareSettings::Alignment::PageCenter);
    QCOMPARE(widget.findChild<QSlider*>("revisionOverlayOpacitySlider")->value(), 40);
    QSettings().clear();
    window.close();
}

void RevisionOverlayTest::ribbonAction()
{
    QSettings().clear();

    const QSizeF letter(612, 792);
    const QString oldFileName = writeDocument(m_directory, "sheet-rev1.pdf", createDocument({ { letter, [](QPainter* painter)
    {
        drawPlan(painter, QPointF(0, 0));
    } } }));
    const QString newFileName = writeDocument(m_directory, "sheet-rev2.pdf", createDocument({ { letter, [](QPainter* painter)
    {
        drawPlan(painter, QPointF(10.8, 7.2));
        painter->fillRect(QRectF(300, 300, 60, 60), Qt::black);
    } } }));

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 1000);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // The action is in the group Compare of the tab Comment, it needs a document
    QAction* action = window.findChild<QAction*>("actionOverlayRevision");
    QVERIFY(action);
    QCOMPARE(action, window.getRevisionOverlayAction());
    QVERIFY(action->isCheckable());
    QVERIFY(!action->isEnabled());
    QVERIFY(!action->icon().isNull());

    pdfviewer::PDFRibbonGroup* compareGroup = window.getRibbon()->getPage("comment")->findGroup("compare");
    QVERIFY(compareGroup);
    bool isInGroup = false;
    for (pdfviewer::PDFRibbonButton* button : compareGroup->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        isInGroup = isInGroup || button->getAction() == action;
    }
    QVERIFY(isInGroup);

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(newFileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);
    QVERIFY(action->isEnabled());

    pdf::PDFWidget* pdfWidget = controller->getPdfWidget();
    QTest::qWait(200);
    const QImage before = pdfWidget->grab().toImage();
    QCOMPARE(countPixels(before, isNewColor), 0);

    // The user cancels the choice of the file: the overlay stays off
    handleNextModalWidget([](QWidget* widget)
    {
        if (QDialog* dialog = qobject_cast<QDialog*>(widget))
        {
            dialog->reject();
        }
    });
    action->trigger();
    QVERIFY(!action->isChecked());
    QVERIFY(window.getRevisionOverlayWidget());
    QVERIFY(!window.getRevisionOverlayWidget()->isOverlayActive());

    // The user chooses the old revision
    handleNextModalWidget([oldFileName](QWidget* widget)
    {
        QFileDialog* dialog = qobject_cast<QFileDialog*>(widget);
        if (!dialog)
        {
            widget->close();
            return;
        }
        // The name is typed, the model of the dialog loads the directories asynchronously
        dialog->setDirectory(QFileInfo(oldFileName).absolutePath());
        if (QLineEdit* fileNameEdit = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit")))
        {
            fileNameEdit->setText(QFileInfo(oldFileName).fileName());
        }
        else
        {
            dialog->selectFile(oldFileName);
        }
        static_cast<QDialog*>(dialog)->accept();
    });
    action->trigger();
    QVERIFY(action->isChecked());

    pdfviewer::PDFRevisionOverlayWidget* overlayWidget = window.getRevisionOverlayWidget();
    QVERIFY(overlayWidget->isOverlayActive());
    QCOMPARE(QFileInfo(overlayWidget->getOldFileName()).fileName(), QString("sheet-rev1.pdf"));
    QVERIFY(window.findChild<QToolBar*>("revisionOverlayToolBar")->isVisible());

    // The view draws the page, the page is aligned in the background
    QTRY_VERIFY_WITH_TIMEOUT(overlayWidget->getPageState(0).aligned, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(!overlayWidget->getPageState(0).pending, 10000);
    QVERIFY(qAbs(overlayWidget->getPageState(0).shiftMM.x() - 3.81) < 0.3);
    QVERIFY(qAbs(overlayWidget->getPageState(0).shiftMM.y() - 2.54) < 0.3);
    QVERIFY(overlayWidget->findChild<QLabel*>("revisionOverlayStatusLabel")->text().contains("shifted"));

    // The added square is green, the moved drawing is dark (both revisions)
    QTest::qWait(200);
    const QImage overlaid = pdfWidget->grab().toImage();
    const int newPixels = countPixels(overlaid, isNewColor);
    const int oldPixels = countPixels(overlaid, isOldColor);
    QVERIFY2(newPixels > 1000, qPrintable(QString::number(newPixels)));
    QVERIFY2(oldPixels < newPixels / 4, qPrintable(QString("%1 %2").arg(oldPixels).arg(newPixels)));

    // Opacity zero shows only the current revision in its color
    overlayWidget->setOpacity(0.0);
    QTest::qWait(100);
    QVERIFY(countPixels(pdfWidget->grab().toImage(), isNewColor) > newPixels);
    overlayWidget->setOpacity(1.0);

    // Quick toggle: off and on again without choosing the file
    action->trigger();
    QVERIFY(!action->isChecked());
    QVERIFY(!overlayWidget->isOverlayActive());
    QVERIFY(!window.findChild<QToolBar*>("revisionOverlayToolBar")->isVisible());
    QTest::qWait(100);
    QCOMPARE(countPixels(pdfWidget->grab().toImage(), isNewColor), 0);

    action->trigger();
    QVERIFY(action->isChecked());
    QVERIFY(overlayWidget->isOverlayActive());

    // Close button of the bar turns the overlay off
    overlayWidget->findChild<QToolButton*>("revisionOverlayCloseButton")->click();
    QVERIFY(!action->isChecked());
    QVERIFY(!overlayWidget->isOverlayActive());

    controller->closeDocument();
    QVERIFY(!action->isEnabled());
    window.close();
}

void RevisionOverlayTest::realDocument()
{
    const QString oldFileName = qEnvironmentVariable("PDF4QT_REVISION_OVERLAY_TEST_OLD");
    const QString newFileName = qEnvironmentVariable("PDF4QT_REVISION_OVERLAY_TEST_NEW");
    if (oldFileName.isEmpty() || newFileName.isEmpty())
    {
        QSKIP("Set PDF4QT_REVISION_OVERLAY_TEST_OLD and PDF4QT_REVISION_OVERLAY_TEST_NEW to the PDF files of two revisions.");
    }

    QSettings().clear();
    pdfviewer::PDFEditorMainWindow window;
    window.resize(1600, 1000);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(newFileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 60000);

    QElapsedTimer timer;
    timer.start();
    handleNextModalWidget([oldFileName](QWidget* widget)
    {
        QFileDialog* dialog = qobject_cast<QFileDialog*>(widget);
        if (!dialog)
        {
            widget->close();
            return;
        }
        dialog->setDirectory(QFileInfo(oldFileName).absolutePath());
        if (QLineEdit* fileNameEdit = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit")))
        {
            fileNameEdit->setText(QFileInfo(oldFileName).fileName());
        }
        else
        {
            dialog->selectFile(oldFileName);
        }
        static_cast<QDialog*>(dialog)->accept();
    });
    window.getRevisionOverlayAction()->trigger();
    QVERIFY(window.getRevisionOverlayAction()->isChecked());
    const qint64 openTime = timer.elapsed();

    const QString pageText = qEnvironmentVariable("PDF4QT_REVISION_OVERLAY_TEST_PAGE");
    const pdf::PDFInteger pageIndex = pageText.isEmpty() ? 0 : pageText.toInt() - 1;
    controller->getPdfWidget()->getDrawWidgetProxy()->goToPage(pageIndex);
    const QString zoomText = qEnvironmentVariable("PDF4QT_REVISION_OVERLAY_TEST_ZOOM");
    if (!zoomText.isEmpty())
    {
        pdf::PDFDrawWidgetProxy* proxy = controller->getPdfWidget()->getDrawWidgetProxy();
        proxy->zoom(zoomText.toDouble() / 100.0, QPointF(controller->getPdfWidget()->width() * 0.4, controller->getPdfWidget()->height() * 0.4));
    }

    pdfviewer::PDFRevisionOverlayWidget* overlayWidget = window.getRevisionOverlayWidget();
    timer.restart();
    QTRY_VERIFY_WITH_TIMEOUT(overlayWidget->getPageState(pageIndex).aligned || !overlayWidget->getPageState(pageIndex).errorMessage.isEmpty(), 120000);
    const qint64 alignTime = timer.elapsed();
    QTRY_VERIFY_WITH_TIMEOUT(!overlayWidget->getPageState(pageIndex).pending, 120000);
    const qint64 renderTime = timer.elapsed();

    const pdfviewer::PDFRevisionOverlayWidget::PageState state = overlayWidget->getPageState(pageIndex);
    qInfo() << "Opened in" << openTime << "ms, aligned in" << alignTime << "ms, rendered in" << renderTime << "ms";
    qInfo() << "Old page" << state.oldPageIndex + 1 << "shift" << state.shiftMM << "mm, resolution" << state.resolution << "ppi" << state.errorMessage;
    qInfo() << overlayWidget->getStatusText();

    const QString screenshot = qEnvironmentVariable("PDF4QT_REVISION_OVERLAY_TEST_SCREENSHOT");
    if (!screenshot.isEmpty())
    {
        QTest::qWait(500);
        QVERIFY(window.grab().save(screenshot));
    }

    window.close();
}

QTEST_MAIN(RevisionOverlayTest)
#include "tst_revisionoverlaytest.moc"
