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

#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfannotation.h"
#include "pdfdynamicfill.h"
#include "pdfribbon.h"
#include "pdfconstants.h"

#include <QtTest>
#include <QPainter>
#include <QTemporaryDir>
#include <QMessageBox>
#include <QStatusBar>
#include <QAbstractButton>
#include <QTimer>

#include <memory>

/// Dynamic Fill tool of the Dimensions plugin in a real editor window
class DynamicFillToolTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void test_ribbon_button();
    void test_lot_with_building();
    void test_two_rooms_one_measurement();
    void test_small_island_reported();
    void test_subtract_and_undo();
    void test_boundary_line();
    void test_open_area_creates_nothing();
    void screenshot();

private:
    pdfviewer::PDFProgramController* controller() const { return m_window->getProgramController(); }
    pdf::PDFWidget* widget() const { return m_window->findChild<pdf::PDFWidget*>(); }
    QAction* action() const;

    QPoint device(QPointF pagePoint) const;
    void click(QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void key(int key);

    /// Opens the document and activates the tool
    void openDocument();

    /// Returns the polygon annotations of the first page
    std::vector<QSharedPointer<pdf::PDFPolygonalGeometryAnnotation>> polygons() const;

    static pdf::PDFReal area(const pdf::PDFPolygonalGeometryAnnotation* annotation);

    QTemporaryDir m_directory;
    QString m_fileName;
    std::unique_ptr<pdfviewer::PDFEditorMainWindow> m_window;
};

void DynamicFillToolTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Page 600 x 500 in the coordinates of the page (y goes up), stroked lines:
    // lot 100..500 x 100..400 with a building 250..350 x 200..280, two rooms
    // 100..200 / 200..300 x 20..80 separated by a wall line (a small island
    // 120..132 x 40..52 in the left one), and a lot 300..580 x 420..480, which
    // is open on the right side
    const QByteArray content =
        "1 w 0 G\n"
        "100 100 m 500 100 l S 500 100 m 500 400 l S 500 400 m 100 400 l S 100 400 m 100 100 l S\n"
        "250 200 100 80 re S\n"
        "100 20 200 60 re S 200 20 m 200 80 l S\n"
        "120 40 12 12 re S\n"
        "300 420 m 580 420 l S 300 480 m 580 480 l S 300 420 m 300 480 l S\n";

    pdf::PDFDocumentBuilder builder;
    pdf::PDFDictionaryBuilder contentDictionary;
    contentDictionary.addEntry(pdf::PDFInplaceOrMemoryString(pdf::PDF_STREAM_DICT_LENGTH), pdf::PDFObject::createInteger(content.size()));
    const pdf::PDFObjectReference contentReference = builder.addObject(pdf::PDFObject::createStream(pdf::PDFStream(std::move(contentDictionary), QByteArray(content))));
    const pdf::PDFObjectReference pageReference = builder.appendPage(QRectF(0, 0, 600, 500));
    pdf::PDFDictionaryBuilder pageUpdate;
    pageUpdate.addEntry(pdf::PDFInplaceOrMemoryString("Contents"), pdf::PDFObject::createReference(contentReference));
    builder.mergeTo(pageReference, pdf::PDFObject::createDictionary(std::move(pageUpdate)));
    pdf::PDFDocument document = builder.build();

    m_fileName = m_directory.filePath("plan.pdf");
    pdf::PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(m_fileName, &document, false));
}

void DynamicFillToolTest::cleanupTestCase()
{
    m_window.reset();
}

void DynamicFillToolTest::init()
{
    if (!m_window)
    {
        QSettings().clear();
        m_window = std::make_unique<pdfviewer::PDFEditorMainWindow>();
        m_window->resize(1400, 1000);
        m_window->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_window.get()));
    }

    openDocument();
}

void DynamicFillToolTest::openDocument()
{
    // Each test starts with the original document, the changes of the previous
    // test are not saved (the question is answered by No)
    QTimer answerTimer;
    answerTimer.setInterval(50);
    connect(&answerTimer, &QTimer::timeout, this, []()
    {
        if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
        {
            if (QAbstractButton* button = messageBox->button(QMessageBox::Discard))
            {
                button->click();
            }
            else
            {
                messageBox->reject();
            }
        }
    });
    answerTimer.start();
    controller()->openDocument(m_fileName);
    answerTimer.stop();
    QTRY_VERIFY_WITH_TIMEOUT(controller()->getDocument() != nullptr, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(polygons().empty(), 10000);

    QVERIFY(action());
    QVERIFY(action()->isEnabled());
    if (!action()->isChecked())
    {
        action()->trigger();
    }
    QVERIFY(action()->isChecked());

    // The tool needs the compiled page
    QTRY_VERIFY_WITH_TIMEOUT(!widget()->getDrawWidgetProxy()->getSnapshot().items.empty() &&
                             widget()->getDrawWidgetProxy()->getSnapshot().items.front().compiledPage != nullptr, 10000);
}

QAction* DynamicFillToolTest::action() const
{
    // Actions of the plugins belong to the plugins, they are found by the buttons of the ribbon
    for (pdfviewer::PDFRibbonButton* button : m_window->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() && button->getAction()->objectName() == QLatin1String("dimensiontool_DynamicFillAction"))
        {
            return button->getAction();
        }
    }

    return nullptr;
}

QPoint DynamicFillToolTest::device(QPointF pagePoint) const
{
    const pdf::PDFWidgetSnapshot snapshot = widget()->getDrawWidgetProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
    return item ? item->pageToDeviceMatrix.map(pagePoint).toPoint() : QPoint();
}

void DynamicFillToolTest::click(QPointF pagePoint, Qt::KeyboardModifiers modifiers)
{
    QWidget* target = widget()->getDrawWidget()->getWidget();
    const QPoint position = device(pagePoint);

    QMouseEvent move(QEvent::MouseMove, position, target->mapToGlobal(position), Qt::NoButton, Qt::NoButton, modifiers);
    QCoreApplication::sendEvent(target, &move);
    QMouseEvent press(QEvent::MouseButtonPress, position, target->mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, modifiers);
    QCoreApplication::sendEvent(target, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, position, target->mapToGlobal(position), Qt::LeftButton, Qt::NoButton, modifiers);
    QCoreApplication::sendEvent(target, &release);
}

void DynamicFillToolTest::key(int key)
{
    QWidget* target = widget()->getDrawWidget()->getWidget();
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(target, &release);
}

std::vector<QSharedPointer<pdf::PDFPolygonalGeometryAnnotation>> DynamicFillToolTest::polygons() const
{
    std::vector<QSharedPointer<pdf::PDFPolygonalGeometryAnnotation>> result;
    const pdf::PDFDocument* document = controller()->getDocument();
    if (!document)
    {
        return result;
    }

    const pdf::PDFPage* page = document->getCatalog()->getPage(0);
    for (const pdf::PDFObjectReference reference : page->getAnnotations())
    {
        pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&document->getStorage(), reference);
        if (auto polygon = annotation.dynamicCast<pdf::PDFPolygonalGeometryAnnotation>())
        {
            if (polygon->getType() == pdf::AnnotationType::Polygon)
            {
                result.push_back(polygon);
            }
        }
    }

    return result;
}

pdf::PDFReal DynamicFillToolTest::area(const pdf::PDFPolygonalGeometryAnnotation* annotation)
{
    const std::vector<QPointF>& vertices = annotation->getVertices();
    pdf::PDFReal result = qAbs(pdf::PDFDynamicFillRegion::getSignedArea(QPolygonF(vertices.cbegin(), vertices.cend())));
    for (const std::vector<QPointF>& cutout : annotation->getCutouts())
    {
        result -= qAbs(pdf::PDFDynamicFillRegion::getSignedArea(QPolygonF(cutout.cbegin(), cutout.cend())));
    }
    return result;
}

void DynamicFillToolTest::test_ribbon_button()
{
    QVERIFY(!action()->icon().isNull());

    pdfviewer::PDFRibbonPage* measurePage = m_window->getRibbon()->getPage("measure");
    QVERIFY(measurePage);
    pdfviewer::PDFRibbonGroup* measureGroup = measurePage->findGroup("measure");
    QVERIFY(measureGroup);

    bool isInGroup = false;
    for (pdfviewer::PDFRibbonButton* button : measureGroup->findChildren<pdfviewer::PDFRibbonButton*>())
    {
        isInGroup = isInGroup || button->getAction() == action();
    }
    QVERIFY(isInGroup);
}

void DynamicFillToolTest::test_lot_with_building()
{
    click(QPointF(150, 350));
    QVERIFY(polygons().empty());
    key(Qt::Key_Return);

    QTRY_COMPARE_WITH_TIMEOUT(polygons().size(), size_t(1), 5000);
    auto polygon = polygons().front();
    QCOMPARE(polygon->getCutouts().size(), size_t(1));
    QVERIFY2(qAbs(area(polygon.data()) - (120000.0 - 8000.0)) < 0.5, qPrintable(QString::number(area(polygon.data()))));
    QVERIFY(polygon->getContents().startsWith(QStringLiteral("A = ")));
}

void DynamicFillToolTest::test_two_rooms_one_measurement()
{
    const pdf::PDFReal y = 50.0;
    click(QPointF(150, y));
    click(QPointF(250, y));
    key(Qt::Key_Enter);

    QTRY_COMPARE_WITH_TIMEOUT(polygons().size(), size_t(1), 5000);
    auto polygon = polygons().front();
    QVERIFY(polygon->getCutouts().empty());
    QVERIFY2(qAbs(area(polygon.data()) - 12000.0) < 0.5, qPrintable(QString::number(area(polygon.data()))));
}

void DynamicFillToolTest::test_small_island_reported()
{
    // The island of 144 square points in the left room is too small for a cutout,
    // the tool says so (it is a part of the measured area)
    click(QPointF(150, 50));
    const QString message = m_window->statusBar()->currentMessage();
    QVERIFY2(message.contains("1 small island(s) not cut out (A = "), qPrintable(message));

    // The right room has no island
    click(QPointF(250, 50), Qt::ControlModifier);
    click(QPointF(250, 50));
    QVERIFY2(!m_window->statusBar()->currentMessage().contains("small island"), qPrintable(m_window->statusBar()->currentMessage()));

    key(Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(polygons().size(), size_t(1), 5000);
    QVERIFY(polygons().front()->getCutouts().empty());
    QVERIFY2(qAbs(area(polygons().front().data()) - 12000.0) < 0.5, qPrintable(QString::number(area(polygons().front().data()))));
}

void DynamicFillToolTest::test_subtract_and_undo()
{
    const pdf::PDFReal y = 50.0;
    click(QPointF(150, y));
    click(QPointF(250, y));
    click(QPointF(250, y), Qt::ControlModifier);   // removes the right room
    click(QPointF(150, 350));                      // adds the lot
    key(Qt::Key_Backspace);                        // undoes the lot
    key(Qt::Key_Return);

    QTRY_COMPARE_WITH_TIMEOUT(polygons().size(), size_t(1), 5000);
    QVERIFY2(qAbs(area(polygons().front().data()) - 6000.0) < 0.5, qPrintable(QString::number(area(polygons().front().data()))));
}

void DynamicFillToolTest::test_boundary_line()
{
    // The lot at the top of the page is open on the right side, a boundary
    // line drawn at x = 500 closes it
    click(QPointF(400, 450));
    key(Qt::Key_Return);
    QTest::qWait(100);
    QVERIFY(polygons().empty());

    click(QPointF(500, 410), Qt::ShiftModifier);
    click(QPointF(500, 490), Qt::ShiftModifier);
    click(QPointF(400, 450));
    key(Qt::Key_Return);

    QTRY_COMPARE_WITH_TIMEOUT(polygons().size(), size_t(1), 5000);
    // The boundary line lies at the pixels of the clicks
    QVERIFY2(qAbs(area(polygons().front().data()) - 200.0 * 60.0) < 60.0, qPrintable(QString::number(area(polygons().front().data()))));
}

void DynamicFillToolTest::test_open_area_creates_nothing()
{
    // Outside of all the shapes the area reaches the border of the page
    click(QPointF(20, 250));
    key(Qt::Key_Return);
    QTest::qWait(100);
    QVERIFY(polygons().empty());

    // Escape removes the areas found so far
    click(QPointF(150, 350));
    key(Qt::Key_Escape);
    key(Qt::Key_Return);
    QTest::qWait(100);
    QVERIFY(polygons().empty());
}

void DynamicFillToolTest::screenshot()
{
    // PDF4QT_DYNAMIC_FILL_SCREENSHOT_FILE = file, PDF4QT_DYNAMIC_FILL_SCREENSHOT_POINTS =
    // "x,y;x,y" (page coordinates of the first page), PDF4QT_DYNAMIC_FILL_SCREENSHOT = image
    const QString fileName = qEnvironmentVariable("PDF4QT_DYNAMIC_FILL_SCREENSHOT_FILE");
    const QString imageFileName = qEnvironmentVariable("PDF4QT_DYNAMIC_FILL_SCREENSHOT");
    if (fileName.isEmpty() || imageFileName.isEmpty())
    {
        QSKIP("PDF4QT_DYNAMIC_FILL_SCREENSHOT_FILE and PDF4QT_DYNAMIC_FILL_SCREENSHOT are not set");
    }

    const QString previousFileName = m_fileName;
    m_fileName = fileName;
    openDocument();
    m_fileName = previousFileName;
    QTest::qWait(2000);

    for (const QString& pointText : qEnvironmentVariable("PDF4QT_DYNAMIC_FILL_SCREENSHOT_POINTS").split(';', Qt::SkipEmptyParts))
    {
        const QStringList coordinates = pointText.split(',');
        if (coordinates.size() == 2)
        {
            click(QPointF(coordinates[0].toDouble(), coordinates[1].toDouble()));
        }
    }

    QTest::qWait(1000);
    QVERIFY(m_window->grab().save(imageFileName));
}

QTEST_MAIN(DynamicFillToolTest)

#include "tst_dynamicfilltooltest.moc"
