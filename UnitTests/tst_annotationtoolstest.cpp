#include "pdfadvancedtools.h"
#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfprogress.h"
#include "pdfwidgetannotation.h"

#include <QtTest>
#include <QActionGroup>
#include <QDialog>
#include <QTextEdit>
#include <QTimer>
#include <QSettings>
#include <QTemporaryDir>
#include <array>

class AnnotationToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void deletionRespectsFlags_data();
    void deletionRespectsFlags();
    void activationDoesNotIndexDocument();
    void rectangleAndFreehandHaveStandardTypes();
    void textBoxPlacedByClick();

private:
    QTemporaryDir m_settingsDirectory;
};

void AnnotationToolsTest::initTestCase()
{
    QVERIFY(m_settingsDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("AnnotationTools");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDirectory.path());
}

struct AnnotationFixture
{
    pdf::PDFDocument document;
    pdf::PDFCMSManager cms{nullptr};
    pdf::PDFProgress progress{nullptr};
    pdf::PDFWidget widget{&cms, pdf::RendererEngine::QPainter, nullptr};
    pdf::PDFWidgetAnnotationManager annotations{widget.getDrawWidgetProxy(), nullptr};
    std::array<QAction, 10> actions;
    pdf::PDFToolManager tools{widget.getDrawWidgetProxy(),
        { &actions[0], &actions[1], &actions[2], &actions[3], &actions[4], &actions[5],
          &actions[6], &actions[7], &actions[8], &actions[9] }, nullptr, &widget};

    explicit AnnotationFixture(pdf::PDFDocument doc) : document(std::move(doc))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        pdf::PDFModifiedDocument modified(&document, nullptr);
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
    }

    ~AnnotationFixture()
    {
        tools.setDocument(pdf::PDFModifiedDocument());
        annotations.setDocument(pdf::PDFModifiedDocument());
        widget.setDocument(pdf::PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
    }
};

void AnnotationToolsTest::deletionRespectsFlags_data()
{
    QTest::addColumn<int>("flags");
    QTest::addColumn<bool>("deletable");
    QTest::newRow("editable") << 0 << true;
    QTest::newRow("locked") << int(pdf::PDFAnnotation::Locked) << false;
    QTest::newRow("read-only") << int(pdf::PDFAnnotation::ReadOnly) << false;
    QTest::newRow("hidden") << int(pdf::PDFAnnotation::Hidden) << false;
    QTest::newRow("no-view") << int(pdf::PDFAnnotation::NoView) << false;
}

void AnnotationToolsTest::deletionRespectsFlags()
{
    QFETCH(int, flags);
    QFETCH(bool, deletable);
    pdf::PDFDocumentBuilder builder;
    const auto page = builder.appendPage(QRectF(0, 0, 200, 200));
    const auto annotation = builder.createAnnotationHighlight(page, QRectF(50, 50, 40, 20), Qt::yellow);
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("F");
    factory << pdf::PDFInteger(flags);
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(annotation, factory.takeObject());
    AnnotationFixture fixture(builder.build());

    auto* proxy = fixture.widget.getDrawWidgetProxy();
    const auto snapshot = proxy->getSnapshot();
    QVERIFY(!snapshot.items.empty());
    const QPoint position = snapshot.items.front().pageToDeviceMatrix.map(QPointF(70, 60)).toPoint();
    QCOMPARE(proxy->getPageUnderPoint(position, nullptr), pdf::PDFInteger(0));
    QSignalSpy toolChanges(&fixture.tools, &pdf::PDFToolManager::documentModified);
    QAction action;
    pdf::PDFDeleteAnnotationTool tool(proxy, &fixture.tools, &action, nullptr);
    tool.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    tool.setActive(true);
    QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    tool.mousePressEvent(&fixture.widget, &press);
    tool.mouseReleaseEvent(&fixture.widget, &release);
    tool.setActive(false);
    QCOMPARE(toolChanges.count(), deletable ? 1 : 0);

    // The Delete shortcut must enforce the same restrictions as the eraser.
    auto& pageAnnotations = fixture.annotations.getPageAnnotations(0);
    QVERIFY(!pageAnnotations.annotations.empty());
    pageAnnotations.annotations.front().isHovered = true;
    QSignalSpy keyChanges(&fixture.annotations, &pdf::PDFWidgetAnnotationManager::documentModified);
    QKeyEvent key(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    fixture.annotations.keyPressEvent(&fixture.widget, &key);
    QCOMPARE(keyChanges.count(), deletable ? 1 : 0);
}

void AnnotationToolsTest::activationDoesNotIndexDocument()
{
    pdf::PDFDocumentBuilder builder;
    for (int i = 0; i < 20; ++i)
    {
        builder.appendPage(QRectF(0, 0, 200, 200));
    }
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();
    QSignalSpy indexing(&fixture.progress, &pdf::PDFProgress::progressStarted);
    QActionGroup group(nullptr);
    pdf::PDFCreateHighlightTextTool highlight(proxy, &fixture.tools, &group, nullptr);
    highlight.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    highlight.setActive(true);
    highlight.setActive(false);
    QCOMPARE(indexing.count(), 0);

    QAction action;
    pdf::PDFCreateRedactTextTool redact(proxy, &fixture.tools, &action, nullptr);
    redact.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    redact.setActive(true);
    redact.setActive(false);
    QCOMPARE(indexing.count(), 0);
}

void AnnotationToolsTest::rectangleAndFreehandHaveStandardTypes()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 200, 200));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();
    pdf::PDFDocumentPointer modifiedDocument;
    QObject::connect(&fixture.tools, &pdf::PDFToolManager::documentModified, &fixture.tools, [&modifiedDocument](pdf::PDFModifiedDocument document)
    {
        modifiedDocument = document;
    });

    const QTransform pageToDevice = proxy->getSnapshot().items.front().pageToDeviceMatrix;
    auto sendMouse = [&fixture, &pageToDevice](pdf::PDFWidgetTool& tool, QEvent::Type type, QPointF pagePoint, Qt::MouseButtons buttons)
    {
        const QPoint position = pageToDevice.map(pagePoint).toPoint();
        const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, position, position, button, buttons, Qt::NoModifier);
        switch (type)
        {
            case QEvent::MouseButtonPress:
                tool.mousePressEvent(&fixture.widget, &event);
                break;
            case QEvent::MouseButtonRelease:
                tool.mouseReleaseEvent(&fixture.widget, &event);
                break;
            default:
                tool.mouseMoveEvent(&fixture.widget, &event);
                break;
        }
    };
    auto getSubtype = [&modifiedDocument]() -> QByteArray
    {
        if (!modifiedDocument)
        {
            return QByteArray();
        }
        const pdf::PDFPage* page = modifiedDocument->getCatalog()->getPage(0);
        if (page->getAnnotations().empty())
        {
            return QByteArray();
        }
        const pdf::PDFDictionary* dictionary = modifiedDocument->getDictionaryFromObject(modifiedDocument->getObjectByReference(page->getAnnotations().back()));
        return dictionary ? modifiedDocument->getObject(dictionary->get("Subtype")).getString() : QByteArray();
    };

    // A rectangle is a square annotation (other programs list it as a rectangle, not as a polygon)
    QAction rectangleAction;
    pdf::PDFCreateLineTypeTool rectangle(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::Rectangle, &rectangleAction, nullptr);
    rectangle.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    rectangle.setActive(true);
    sendMouse(rectangle, QEvent::MouseMove, QPointF(40, 40), Qt::NoButton);
    sendMouse(rectangle, QEvent::MouseButtonPress, QPointF(40, 40), Qt::LeftButton);
    sendMouse(rectangle, QEvent::MouseMove, QPointF(120, 100), Qt::LeftButton);
    sendMouse(rectangle, QEvent::MouseButtonRelease, QPointF(120, 100), Qt::NoButton);
    QCOMPARE(getSubtype(), QByteArray("Square"));
    rectangle.setActive(false);

    // A cloud is still a polygon with the cloudy border
    modifiedDocument.reset();
    QAction cloudAction;
    pdf::PDFCreateLineTypeTool cloud(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::CloudRectangle, &cloudAction, nullptr);
    cloud.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    cloud.setActive(true);
    sendMouse(cloud, QEvent::MouseMove, QPointF(40, 40), Qt::NoButton);
    sendMouse(cloud, QEvent::MouseButtonPress, QPointF(40, 40), Qt::LeftButton);
    sendMouse(cloud, QEvent::MouseMove, QPointF(120, 100), Qt::LeftButton);
    sendMouse(cloud, QEvent::MouseButtonRelease, QPointF(120, 100), Qt::NoButton);
    QCOMPARE(getSubtype(), QByteArray("Polygon"));
    cloud.setActive(false);

    // A freehand drawing is an ink annotation
    modifiedDocument.reset();
    QAction freehandAction;
    pdf::PDFCreateFreehandCurveTool freehand(proxy, &fixture.tools, &freehandAction, nullptr);
    freehand.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    freehand.setActive(true);
    sendMouse(freehand, QEvent::MouseButtonPress, QPointF(40, 40), Qt::LeftButton);
    sendMouse(freehand, QEvent::MouseMove, QPointF(60, 70), Qt::LeftButton);
    sendMouse(freehand, QEvent::MouseMove, QPointF(90, 80), Qt::LeftButton);
    sendMouse(freehand, QEvent::MouseButtonRelease, QPointF(120, 60), Qt::NoButton);
    QCOMPARE(getSubtype(), QByteArray("Ink"));
    freehand.setActive(false);
}

void AnnotationToolsTest::textBoxPlacedByClick()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();
    pdf::PDFDocumentPointer modifiedDocument;
    QObject::connect(&fixture.tools, &pdf::PDFToolManager::documentModified, &fixture.tools, [&modifiedDocument](pdf::PDFModifiedDocument document)
    {
        modifiedDocument = document;
    });

    const QTransform pageToDevice = proxy->getSnapshot().items.front().pageToDeviceMatrix;
    QAction textBoxAction;
    pdf::PDFCreateFreeTextTool textBox(proxy, &fixture.tools, &textBoxAction, nullptr);
    textBox.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
    textBox.setActive(true);

    // The dialog of the text is answered, when it is shown
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &timer, [&timer]()
    {
        QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (QTextEdit* textEdit = dialog ? dialog->findChild<QTextEdit*>() : nullptr)
        {
            timer.stop();
            textEdit->setPlainText("Check pole base");
            dialog->accept();
        }
    });
    timer.start(10);

    // One click (no drag, no second click) places the text box at the clicked point,
    // as the tooltip of the command says
    const QPoint position = pageToDevice.map(QPointF(100, 300)).toPoint();
    QMouseEvent move(QEvent::MouseMove, position, position, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QMouseEvent press(QEvent::MouseButtonPress, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, position, position, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    textBox.mouseMoveEvent(&fixture.widget, &move);
    textBox.mousePressEvent(&fixture.widget, &press);
    textBox.mouseReleaseEvent(&fixture.widget, &release);

    QVERIFY(modifiedDocument);
    const pdf::PDFPage* page = modifiedDocument->getCatalog()->getPage(0);
    QCOMPARE(page->getAnnotations().size(), size_t(1));
    const pdf::PDFDictionary* dictionary = modifiedDocument->getDictionaryFromObject(modifiedDocument->getObjectByReference(page->getAnnotations().front()));
    QVERIFY(dictionary);
    QCOMPARE(modifiedDocument->getObject(dictionary->get("Subtype")).getString(), QByteArray("FreeText"));

    // Clicked point is the top left corner of the box
    pdf::PDFDocumentDataLoaderDecorator loader(modifiedDocument.data());
    const QRectF rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
    QVERIFY2(qAbs(rectangle.left() - 100.0) < 2.0 && qAbs(rectangle.bottom() - 300.0) < 2.0, qPrintable(QString("%1 %2 %3 %4").arg(rectangle.left()).arg(rectangle.top()).arg(rectangle.right()).arg(rectangle.bottom())));
    QVERIFY(rectangle.width() > 20.0 && rectangle.height() > 5.0);
    textBox.setActive(false);
}

QTEST_MAIN(AnnotationToolsTest)

#include "tst_annotationtoolstest.moc"
