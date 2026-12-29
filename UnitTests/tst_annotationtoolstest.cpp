#include "pdfadvancedtools.h"
#include "pdfannotation.h"
#include "pdfannotationstyle.h"
#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfprogress.h"
#include "pdfwidgetannotation.h"

#include <QtTest>
#include <QActionGroup>
#include <QCheckBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QToolButton>
#include <QSettings>
#include <QTemporaryDir>
#include <array>
#include <vector>

class AnnotationToolsTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void deletionRespectsFlags_data();
    void deletionRespectsFlags();
    void activationDoesNotIndexDocument();
    void rectangleAndFreehandHaveStandardTypes();
    void textBoxPreviewAndTyping();
    void textBoxDraggedWidthAndStyle();
    void textBoxOnRotatedPage();
    void linesByClicksAndDrag();
    void keepDrawingOption();
    void polylinesAndPolygons();
    void squaresAndCircles();
    void freehandStrokes();
    void middleButtonLeftToTheView();
    void deleteToolRemovesOneMarkup();
    void smallCornersAreKept();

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

/// Drives a drawing tool by mouse and key events at places of the first page
/// and keeps the document written by the tool (the tool gets it, as the tools
/// of the editor do)
struct ToolDriver
{
    AnnotationFixture& fixture;
    pdf::PDFWidgetTool& tool;
    QTransform pageToDevice;
    pdf::PDFDocumentPointer document;
    int modificationCount = 0;
    QMetaObject::Connection connection;

    explicit ToolDriver(AnnotationFixture& toolFixture, pdf::PDFWidgetTool& drivenTool) :
        fixture(toolFixture),
        tool(drivenTool)
    {
        pageToDevice = fixture.widget.getDrawWidgetProxy()->getSnapshot().items.front().pageToDeviceMatrix;
        connection = QObject::connect(&fixture.tools, &pdf::PDFToolManager::documentModified, &fixture.tools, [this](pdf::PDFModifiedDocument modified)
        {
            document = modified;
            ++modificationCount;
            tool.setDocument(pdf::PDFModifiedDocument(document, nullptr, modified.getFlags()));
        });
        tool.setDocument(pdf::PDFModifiedDocument(&fixture.document, nullptr));
        tool.setActive(true);
    }

    ~ToolDriver()
    {
        tool.setActive(false);
        QObject::disconnect(connection);
        tool.setDocument(pdf::PDFModifiedDocument());
    }

    QPoint toDevice(QPointF pagePoint) const { return pageToDevice.map(pagePoint).toPoint(); }

    void move(QPointF pagePoint, Qt::MouseButtons buttons = Qt::NoButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint position = toDevice(pagePoint);
        QMouseEvent event(QEvent::MouseMove, position, position, Qt::NoButton, buttons, modifiers);
        tool.mouseMoveEvent(&fixture.widget, &event);
    }

    bool press(QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier, Qt::MouseButton button = Qt::LeftButton)
    {
        move(pagePoint, Qt::NoButton, modifiers);
        const QPoint position = toDevice(pagePoint);
        QMouseEvent event(QEvent::MouseButtonPress, position, position, button, button, modifiers);
        tool.mousePressEvent(&fixture.widget, &event);
        return event.isAccepted();
    }

    void release(QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier, Qt::MouseButton button = Qt::LeftButton)
    {
        const QPoint position = toDevice(pagePoint);
        QMouseEvent event(QEvent::MouseButtonRelease, position, position, button, Qt::NoButton, modifiers);
        tool.mouseReleaseEvent(&fixture.widget, &event);
    }

    void click(QPointF pagePoint, Qt::KeyboardModifiers modifiers = Qt::NoModifier, Qt::MouseButton button = Qt::LeftButton)
    {
        press(pagePoint, modifiers, button);
        release(pagePoint, modifiers, button);
    }

    /// Two quick clicks at one place, as Qt delivers them
    void doubleClick(QPointF pagePoint)
    {
        click(pagePoint);
        const QPoint position = toDevice(pagePoint);
        QMouseEvent event(QEvent::MouseButtonDblClick, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        tool.mouseDoubleClickEvent(&fixture.widget, &event);
        release(pagePoint);
    }

    void drag(QPointF from, QPointF to, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        press(from, modifiers);
        move((from + to) * 0.5, Qt::LeftButton, modifiers);
        move(to, Qt::LeftButton, modifiers);
        release(to, modifiers);
    }

    void key(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QKeyEvent event(QEvent::KeyPress, key, modifiers);
        tool.keyPressEvent(&fixture.widget, &event);
    }

    size_t annotationCount() const
    {
        return document ? document->getCatalog()->getPage(0)->getAnnotations().size() : 0;
    }

    /// Dictionary of the last annotation of the first page
    const pdf::PDFDictionary* lastAnnotation() const
    {
        if (annotationCount() == 0)
        {
            return nullptr;
        }

        return document->getDictionaryFromObject(document->getObjectByReference(document->getCatalog()->getPage(0)->getAnnotations().back()));
    }

    QByteArray lastSubtype() const
    {
        const pdf::PDFDictionary* dictionary = lastAnnotation();
        return dictionary ? document->getObject(dictionary->get("Subtype")).getString() : QByteArray();
    }

    std::vector<pdf::PDFReal> lastNumbers(const char* key) const
    {
        const pdf::PDFDictionary* dictionary = lastAnnotation();
        if (!dictionary)
        {
            return std::vector<pdf::PDFReal>();
        }

        pdf::PDFDocumentDataLoaderDecorator loader(document.data());
        return loader.readNumberArrayFromDictionary(dictionary, key);
    }

    QRectF lastRectangle() const
    {
        const pdf::PDFDictionary* dictionary = lastAnnotation();
        if (!dictionary)
        {
            return QRectF();
        }

        pdf::PDFDocumentDataLoaderDecorator loader(document.data());
        return loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
    }

    /// Draws the preview of the tool on a white image of the size of the widget
    QImage drawPreview() const
    {
        QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);

        QPainter painter(&image);
        QList<pdf::PDFRenderError> errors;
        pdf::PDFTextLayoutGetter layoutGetter(nullptr, 0);
        tool.drawPage(&painter, 0, nullptr, layoutGetter, pageToDevice, pdf::PDFColorConvertor(), errors);
        painter.end();

        return image;
    }

    /// Is something drawn at the place of the page (within a pixel)?
    bool isDrawnAt(const QImage& image, QPointF pagePoint) const
    {
        const QPoint position = toDevice(pagePoint);
        for (int x = position.x() - 1; x <= position.x() + 1; ++x)
        {
            for (int y = position.y() - 1; y <= position.y() + 1; ++y)
            {
                if (image.valid(x, y) && qGray(image.pixel(x, y)) < 200)
                {
                    return true;
                }
            }
        }

        return false;
    }
};

void AnnotationToolsTest::textBoxPreviewAndTyping()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction textBoxAction;
    pdf::PDFCreateFreeTextTool textBox(proxy, &fixture.tools, &textBoxAction, nullptr);
    ToolDriver driver(fixture, textBox);

    // Nothing is shown, until the mouse is over the page
    pdf::PDFInteger previewPageIndex = -1;
    QVERIFY(!textBox.getPreviewRectangle(&previewPageIndex).isValid());

    // The outline of the text box follows the cursor, its top left corner is at the cursor
    driver.move(QPointF(100, 300));
    const QRectF cursorPreview = textBox.getPreviewRectangle(&previewPageIndex).normalized();
    QVERIFY(cursorPreview.isValid());
    QCOMPARE(previewPageIndex, pdf::PDFInteger(0));
    QVERIFY2(qAbs(cursorPreview.left() - 100.0) < 1.0 && qAbs(cursorPreview.bottom() - 300.0) < 1.0,
             qPrintable(QString("%1 %2 %3 %4").arg(cursorPreview.left()).arg(cursorPreview.top()).arg(cursorPreview.right()).arg(cursorPreview.bottom())));
    QVERIFY(cursorPreview.width() > 15.0 && cursorPreview.height() > 10.0);

    // ... and it is drawn (all four sides of the box and the sample text inside)
    QImage image = driver.drawPreview();
    QVERIFY(driver.isDrawnAt(image, QPointF(cursorPreview.left(), cursorPreview.center().y())));
    QVERIFY(driver.isDrawnAt(image, QPointF(cursorPreview.right(), cursorPreview.center().y())));
    QVERIFY(driver.isDrawnAt(image, QPointF(cursorPreview.center().x(), cursorPreview.top())));
    QVERIFY(driver.isDrawnAt(image, QPointF(cursorPreview.center().x(), cursorPreview.bottom())));
    QVERIFY(!driver.isDrawnAt(image, QPointF(cursorPreview.right() + 20.0, cursorPreview.center().y())));

    driver.move(QPointF(150, 250));
    const QRectF movedPreview = textBox.getPreviewRectangle(nullptr).normalized();
    QVERIFY(qAbs(movedPreview.left() - 150.0) < 1.0 && qAbs(movedPreview.bottom() - 250.0) < 1.0);

    // One click places the box, where its outline was shown, and the text is typed
    // in place: no dialog, nothing is written yet
    driver.click(QPointF(100, 300));
    QVERIFY(textBox.getEditor());
    QVERIFY(textBox.getStyleBar());
    QVERIFY(!QApplication::activeModalWidget());
    QCOMPARE(driver.modificationCount, 0);
    QVERIFY(!textBox.getPreviewRectangle(nullptr).isValid());

    const QRectF emptyBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(qAbs(emptyBox.left() - cursorPreview.left()) < 0.01 && qAbs(emptyBox.bottom() - cursorPreview.bottom()) < 0.01);
    QVERIFY(qAbs(emptyBox.width() - cursorPreview.width()) < 0.01 && qAbs(emptyBox.height() - cursorPreview.height()) < 0.01);

    // The outline of the box being typed is drawn and grows with its text
    image = driver.drawPreview();
    QVERIFY(driver.isDrawnAt(image, QPointF(emptyBox.left(), emptyBox.center().y())));

    textBox.getEditor()->setPlainText("Check pole base");
    const QRectF typedBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(typedBox.width() > emptyBox.width() + 20.0);
    QVERIFY(qAbs(typedBox.left() - 100.0) < 1.0 && qAbs(typedBox.bottom() - 300.0) < 1.0);
    image = driver.drawPreview();
    QVERIFY(driver.isDrawnAt(image, QPointF(typedBox.right(), typedBox.center().y())));

    textBox.getEditor()->setPlainText("Check pole base\nand the conduit");
    const QRectF twoLineBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(twoLineBox.height() > typedBox.height() + 5.0);
    QVERIFY(qAbs(twoLineBox.bottom() - 300.0) < 1.0);

    // Ctrl + Enter writes the text box exactly as it was shown
    {
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Return, Qt::ControlModifier);
        QApplication::sendEvent(textBox.getEditor(), &event);
    }
    QVERIFY(!textBox.getEditor());
    QVERIFY(!textBox.getStyleBar());
    QCOMPARE(driver.modificationCount, 1);
    QCOMPARE(driver.annotationCount(), size_t(1));
    QCOMPARE(driver.lastSubtype(), QByteArray("FreeText"));

    const QRectF writtenBox = driver.lastRectangle();
    QVERIFY(qAbs(writtenBox.left() - twoLineBox.left()) < 0.01 && qAbs(writtenBox.bottom() - twoLineBox.bottom()) < 0.01);
    QVERIFY(qAbs(writtenBox.width() - twoLineBox.width()) < 0.01 && qAbs(writtenBox.height() - twoLineBox.height()) < 0.01);

    {
        pdf::PDFDocumentDataLoaderDecorator loader(driver.document.data());
        const pdf::PDFDictionary* dictionary = driver.lastAnnotation();
        QCOMPARE(loader.readTextStringFromDictionary(dictionary, "Contents", QString()), QString("Check pole base\nand the conduit"));
        QCOMPARE(loader.readNumberFromDictionary(dictionary, pdf::PDFFreeTextAnnotation::TEXT_MARGIN_KEY, 0.0), pdf::PDFCreateFreeTextTool::TEXT_MARGIN);

        // The border of the written box is a line of the width 1 as the outline shown
        // while typing (the paint engine of the appearance stream made a hairline of it)
        const pdf::PDFDictionary* appearance = driver.document->getDictionaryFromObject(dictionary->get("AP"));
        QVERIFY(appearance);
        const pdf::PDFObject normalAppearance = driver.document->getObject(appearance->get("N"));
        QVERIFY(normalAppearance.isStream());
        const QByteArray content = driver.document->getDecodedStream(normalAppearance.getStream());
        QVERIFY2(content.contains("1 w "), content.constData());
    }

    // The tool stops after the text box (unless the user keeps drawing)
    QVERIFY(!textBox.isActive());

    // Escape drops the text box being typed and keeps the tool
    textBox.setActive(true);
    driver.click(QPointF(100, 200));
    QVERIFY(textBox.getEditor());
    textBox.getEditor()->setPlainText("Not wanted");
    {
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(textBox.getEditor(), &event);
    }
    QVERIFY(!textBox.getEditor());
    QVERIFY(textBox.isActive());
    QCOMPARE(driver.modificationCount, 1);

    // Escape of the tool manager does the same
    driver.click(QPointF(100, 200));
    QVERIFY(textBox.getEditor());
    QVERIFY(textBox.cancelPendingInput());
    QVERIFY(!textBox.getEditor());
    QVERIFY(textBox.isActive());
    QVERIFY(!textBox.cancelPendingInput());

    // A box without a text is not written
    driver.click(QPointF(100, 200));
    QVERIFY(textBox.getEditor());
    textBox.getEditor()->setPlainText("  \n");
    textBox.commitText();
    QVERIFY(!textBox.getEditor());
    QVERIFY(textBox.isActive());
    QCOMPARE(driver.modificationCount, 1);

    // The text is written, when the tool is switched off
    driver.click(QPointF(100, 200));
    QVERIFY(textBox.getEditor());
    textBox.getEditor()->setPlainText("Written on leave");
    textBox.setActive(false);
    QVERIFY(!textBox.getEditor());
    QCOMPARE(driver.modificationCount, 2);
    QCOMPARE(driver.annotationCount(), size_t(2));

    // Two quick clicks are clicks of the tool, not a double click of the markup below
    textBox.setActive(true);
    driver.doubleClick(QPointF(100, 100));
    QVERIFY(textBox.getEditor());
    textBox.cancelText();
    QVERIFY(!textBox.getEditor());
}

void AnnotationToolsTest::textBoxDraggedWidthAndStyle()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction textBoxAction;
    pdf::PDFCreateFreeTextTool textBox(proxy, &fixture.tools, &textBoxAction, nullptr);
    ToolDriver driver(fixture, textBox);

    // The outline is shown, while the width of the box is being dragged
    driver.press(QPointF(100, 300));
    driver.move(QPointF(180, 280), Qt::LeftButton);
    driver.move(QPointF(260, 250), Qt::LeftButton);
    const QRectF draggedPreview = textBox.getPreviewRectangle(nullptr).normalized();
    QVERIFY(draggedPreview.isValid());
    QVERIFY2(qAbs(draggedPreview.left() - 100.0) < 1.0 && qAbs(draggedPreview.bottom() - 300.0) < 1.0 && qAbs(draggedPreview.width() - 160.0) < 1.5,
             qPrintable(QString("%1 %2 %3 %4").arg(draggedPreview.left()).arg(draggedPreview.top()).arg(draggedPreview.right()).arg(draggedPreview.bottom())));
    QImage image = driver.drawPreview();
    QVERIFY(driver.isDrawnAt(image, QPointF(draggedPreview.right(), draggedPreview.center().y())));
    QVERIFY(driver.isDrawnAt(image, QPointF(draggedPreview.center().x(), draggedPreview.top())));

    driver.release(QPointF(260, 250));
    QVERIFY(textBox.getEditor());
    const QRectF emptyBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(qAbs(emptyBox.width() - draggedPreview.width()) < 0.01 && qAbs(emptyBox.height() - draggedPreview.height()) < 0.01);
    QVERIFY(qAbs(emptyBox.height() - 50.0) < 1.5);

    // A short text keeps the dragged box
    textBox.getEditor()->setPlainText("Verify the depth");
    const QRectF shortBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(qAbs(shortBox.width() - emptyBox.width()) < 0.01 && qAbs(shortBox.height() - emptyBox.height()) < 0.01);

    // The text is wrapped in the dragged width, the box grows down for the lines, which do not fit
    textBox.getEditor()->setPlainText("Verify the depth of the pole base with the structural engineer before the concrete is ordered, "
                                      "and the size of the anchor bolts with the supplier of the poles, the template is delivered with them. "
                                      "The conduit stubs up in the center of the base.");
    const QRectF typedBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(qAbs(typedBox.width() - emptyBox.width()) < 0.01);
    QVERIFY2(typedBox.height() > emptyBox.height() + 10.0, qPrintable(QString("%1 %2").arg(typedBox.height()).arg(emptyBox.height())));
    QVERIFY(qAbs(typedBox.left() - 100.0) < 1.0 && qAbs(typedBox.bottom() - 300.0) < 1.0);

    // The style chosen in the bar above the box is used and remembered
    QSpinBox* sizeBox = textBox.getStyleBar()->findChild<QSpinBox*>("pdfTextBoxSize");
    QToolButton* centerButton = textBox.getStyleBar()->findChild<QToolButton*>("pdfTextBoxAlignCenter");
    QCheckBox* keepBox = textBox.getStyleBar()->findChild<QCheckBox*>("pdfTextBoxKeep");
    QVERIFY(sizeBox && centerButton && keepBox);
    QVERIFY(textBox.getStyleBar()->findChild<QWidget*>("pdfTextBoxFont"));
    QVERIFY(textBox.getStyleBar()->findChild<QWidget*>("pdfTextBoxColor"));
    QVERIFY(!keepBox->isChecked());

    sizeBox->setValue(16);
    centerButton->click();
    QCOMPARE(textBox.getStyle().fontSize, pdf::PDFReal(16));
    QVERIFY(textBox.getStyle().textAlignment.testFlag(Qt::AlignHCenter));
    const QRectF largeBox = textBox.getTextBoxRectangle().normalized();
    QVERIFY(largeBox.height() > typedBox.height() + 10.0);
    QVERIFY(qAbs(largeBox.width() - typedBox.width()) < 0.01);

    // Keep drawing: the tool stays for the next text box
    keepBox->click();
    QVERIFY(pdf::PDFAnnotationStyleSettings::isToolKeptActive());

    textBox.commitText();
    QCOMPARE(driver.modificationCount, 1);
    QCOMPARE(driver.lastSubtype(), QByteArray("FreeText"));
    QVERIFY(textBox.isActive());
    const QRectF writtenBox = driver.lastRectangle();
    QVERIFY(qAbs(writtenBox.width() - largeBox.width()) < 0.01 && qAbs(writtenBox.height() - largeBox.height()) < 0.01);
    {
        pdf::PDFDocumentDataLoaderDecorator loader(driver.document.data());
        const pdf::PDFDictionary* dictionary = driver.lastAnnotation();
        QVERIFY(loader.readStringFromDictionary(dictionary, "DA").contains("16"));
        QCOMPARE(loader.readIntegerFromDictionary(dictionary, "Q", 0), pdf::PDFInteger(1));
    }

    // A click on the page writes the text being typed and starts the next box there
    driver.click(QPointF(100, 150));
    QVERIFY(textBox.getEditor());
    textBox.getEditor()->setPlainText("Second");
    driver.click(QPointF(250, 150));
    QCOMPARE(driver.modificationCount, 2);
    QCOMPARE(driver.annotationCount(), size_t(2));
    QVERIFY(textBox.getEditor());
    QVERIFY(textBox.getEditor()->toPlainText().isEmpty());
    QVERIFY(qAbs(textBox.getTextBoxRectangle().normalized().left() - 250.0) < 1.0);
    textBox.cancelText();

    // Another text box tool (the next start of the editor) has the same style
    pdf::PDFCreateFreeTextTool nextTextBox(proxy, &fixture.tools, &textBoxAction, nullptr);
    QCOMPARE(nextTextBox.getStyle().fontSize, pdf::PDFReal(16));
    QVERIFY(nextTextBox.getStyle().textAlignment.testFlag(Qt::AlignHCenter));

    pdf::PDFAnnotationStyleSettings::setToolKeptActive(false);
    textBox.setStyle(pdf::PDFFreeTextStyle());
}

void AnnotationToolsTest::textBoxOnRotatedPage()
{
    pdf::PDFDocumentBuilder builder;
    const pdf::PDFObjectReference page = builder.appendPage(QRectF(0, 0, 400, 300));
    builder.setPageRotation(page, pdf::PageRotation::Rotate90);
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction textBoxAction;
    pdf::PDFCreateFreeTextTool textBox(proxy, &fixture.tools, &textBoxAction, nullptr);
    ToolDriver driver(fixture, textBox);

    // The clicked point is the top left corner of the box on the screen
    const QPointF clickedPoint(200, 150);
    driver.move(clickedPoint);
    const QRectF preview = textBox.getPreviewRectangle(nullptr).normalized();
    QVERIFY(preview.isValid());

    const QRectF previewOnScreen = driver.pageToDevice.mapRect(preview);
    const QPointF clickedOnScreen = driver.pageToDevice.map(clickedPoint);
    QVERIFY2(qAbs(previewOnScreen.left() - clickedOnScreen.x()) < 1.5 && qAbs(previewOnScreen.top() - clickedOnScreen.y()) < 1.5,
             qPrintable(QString("%1 %2 / %3 %4").arg(previewOnScreen.left()).arg(previewOnScreen.top()).arg(clickedOnScreen.x()).arg(clickedOnScreen.y())));

    // The box is wider than high on the screen (the text is upright)
    QVERIFY(previewOnScreen.width() > previewOnScreen.height());

    driver.click(clickedPoint);
    QVERIFY(textBox.getEditor());
    textBox.getEditor()->setPlainText("Upright text of a rotated sheet");
    const QRectF typedBox = textBox.getTextBoxRectangle().normalized();
    const QRectF typedOnScreen = driver.pageToDevice.mapRect(typedBox);
    QVERIFY(qAbs(typedOnScreen.left() - clickedOnScreen.x()) < 1.5 && qAbs(typedOnScreen.top() - clickedOnScreen.y()) < 1.5);
    QVERIFY(typedOnScreen.width() > 3.0 * typedOnScreen.height());

    textBox.commitText();
    QCOMPARE(driver.modificationCount, 1);
    const QRectF writtenBox = driver.lastRectangle();
    QVERIFY(qAbs(writtenBox.left() - typedBox.left()) < 0.01 && qAbs(writtenBox.top() - typedBox.top()) < 0.01);
    QVERIFY(qAbs(writtenBox.width() - typedBox.width()) < 0.01 && qAbs(writtenBox.height() - typedBox.height()) < 0.01);
}

void AnnotationToolsTest::linesByClicksAndDrag()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction lineAction;
    pdf::PDFCreateLineTypeTool line(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::Line, &lineAction, nullptr);
    ToolDriver driver(fixture, line);

    // Two clicks
    driver.click(QPointF(100, 100));
    QCOMPARE(driver.modificationCount, 0);
    driver.click(QPointF(200, 150));
    QCOMPARE(driver.modificationCount, 1);
    QCOMPARE(driver.lastSubtype(), QByteArray("Line"));
    std::vector<pdf::PDFReal> points = driver.lastNumbers("L");
    QCOMPARE(points.size(), size_t(4));
    QVERIFY(qAbs(points[0] - 100.0) < 1.0 && qAbs(points[1] - 100.0) < 1.0 && qAbs(points[2] - 200.0) < 1.0 && qAbs(points[3] - 150.0) < 1.0);

    // The tool stops after the line, the line is left selected for adjusting
    QVERIFY(!line.isActive());

    // A drag
    line.setActive(true);
    driver.drag(QPointF(100, 200), QPointF(220, 260));
    QCOMPARE(driver.modificationCount, 2);
    points = driver.lastNumbers("L");
    QCOMPARE(points.size(), size_t(4));
    QVERIFY(qAbs(points[0] - 100.0) < 1.0 && qAbs(points[1] - 200.0) < 1.0 && qAbs(points[2] - 220.0) < 1.0 && qAbs(points[3] - 260.0) < 1.0);

    // Shift keeps the line horizontal (steps of 45 degrees)
    line.setActive(true);
    driver.click(QPointF(100, 300));
    driver.click(QPointF(220, 312), Qt::ShiftModifier);
    QCOMPARE(driver.modificationCount, 3);
    points = driver.lastNumbers("L");
    QCOMPARE(points.size(), size_t(4));
    QVERIFY2(qAbs(points[1] - points[3]) < 0.01 && qAbs(points[2] - 220.0) < 1.0, qPrintable(QString("%1 %2 %3 %4").arg(points[0]).arg(points[1]).arg(points[2]).arg(points[3])));

    // ... also when the line is dragged, and the angle of 45 degrees
    line.setActive(true);
    driver.drag(QPointF(300, 100), QPointF(350, 158), Qt::ShiftModifier);
    QCOMPARE(driver.modificationCount, 4);
    points = driver.lastNumbers("L");
    QCOMPARE(points.size(), size_t(4));
    QVERIFY2(qAbs((points[2] - points[0]) - (points[3] - points[1])) < 0.01 && points[2] > points[0] + 40.0, qPrintable(QString("%1 %2 %3 %4").arg(points[0]).arg(points[1]).arg(points[2]).arg(points[3])));

    // Two clicks at one place are not a line, the first point stays
    line.setActive(true);
    driver.doubleClick(QPointF(50, 50));
    QCOMPARE(driver.modificationCount, 4);
    QVERIFY(line.isActive());
    driver.click(QPointF(90, 50));
    QCOMPARE(driver.modificationCount, 5);
    points = driver.lastNumbers("L");
    QVERIFY(qAbs(points[0] - 50.0) < 1.0 && qAbs(points[2] - 90.0) < 1.0);

    // Escape drops the line being drawn and keeps the tool, the next Escape is for the tool
    line.setActive(true);
    driver.click(QPointF(50, 350));
    QVERIFY(line.cancelPendingInput());
    QVERIFY(line.isActive());
    QVERIFY(!line.cancelPendingInput());
    driver.click(QPointF(300, 350));
    QCOMPARE(driver.modificationCount, 5);
    driver.click(QPointF(350, 350));
    QCOMPARE(driver.modificationCount, 6);
    points = driver.lastNumbers("L");
    QVERIFY(qAbs(points[0] - 300.0) < 1.0 && qAbs(points[2] - 350.0) < 1.0);

    // The preview of the line being drawn follows the cursor
    line.setActive(true);
    driver.click(QPointF(100, 380));
    driver.move(QPointF(200, 380));
    const QImage image = driver.drawPreview();
    QVERIFY(driver.isDrawnAt(image, QPointF(150, 380)));
    QVERIFY(!driver.isDrawnAt(image, QPointF(250, 380)));
    line.setActive(false);

    // An arrow has its head at the second point
    QAction arrowAction;
    pdf::PDFCreateLineTypeTool arrow(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::Arrow, &arrowAction, nullptr);
    ToolDriver arrowDriver(fixture, arrow);
    arrowDriver.drag(QPointF(100, 100), QPointF(200, 100));
    QCOMPARE(arrowDriver.modificationCount, 1);
    QCOMPARE(arrowDriver.lastSubtype(), QByteArray("Line"));
    {
        pdf::PDFDocumentDataLoaderDecorator loader(arrowDriver.document.data());
        const std::vector<QByteArray> endings = loader.readNameArrayFromDictionary(arrowDriver.lastAnnotation(), "LE");
        QCOMPARE(endings.size(), size_t(2));
        QCOMPARE(endings[0], QByteArray("None"));
        QVERIFY(endings[1].contains("Arrow"));
    }
}

void AnnotationToolsTest::keepDrawingOption()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QVERIFY(!pdf::PDFAnnotationStyleSettings::isToolKeptActive());
    pdf::PDFAnnotationStyleSettings::setToolKeptActive(true);
    QVERIFY(pdf::PDFAnnotationStyleSettings::isToolKeptActive());

    // The tool stays and the next click starts the next line
    QAction lineAction;
    pdf::PDFCreateLineTypeTool line(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::Line, &lineAction, nullptr);
    ToolDriver driver(fixture, line);
    driver.click(QPointF(100, 100));
    driver.click(QPointF(200, 100));
    QCOMPARE(driver.modificationCount, 1);
    QVERIFY(line.isActive());
    driver.click(QPointF(100, 200));
    QCOMPARE(driver.modificationCount, 1);
    driver.click(QPointF(200, 200));
    QCOMPARE(driver.modificationCount, 2);
    QCOMPARE(driver.annotationCount(), size_t(2));
    QVERIFY(line.isActive());

    std::vector<pdf::PDFReal> points = driver.lastNumbers("L");
    QCOMPARE(points.size(), size_t(4));
    QVERIFY(qAbs(points[1] - 200.0) < 1.0 && qAbs(points[3] - 200.0) < 1.0);

    pdf::PDFAnnotationStyleSettings::setToolKeptActive(false);
    driver.click(QPointF(100, 300));
    driver.click(QPointF(200, 300));
    QCOMPARE(driver.modificationCount, 3);
    QVERIFY(!line.isActive());
}

void AnnotationToolsTest::polylinesAndPolygons()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction polylineAction;
    pdf::PDFCreateLineTypeTool polyline(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::PolyLine, &polylineAction, nullptr);
    {
        ToolDriver driver(fixture, polyline);
        QSignalSpy messages(&polyline, &pdf::PDFWidgetTool::messageDisplayRequest);

        // Enter with one point does not finish (and does not lose the point)
        driver.click(QPointF(50, 50));
        driver.key(Qt::Key_Return);
        QCOMPARE(driver.modificationCount, 0);
        QVERIFY(polyline.isActive());
        QCOMPARE(messages.count(), 1);

        // A polyline of two points is a line of two points
        driver.click(QPointF(150, 50));
        driver.key(Qt::Key_Return);
        QCOMPARE(driver.modificationCount, 1);
        QCOMPARE(driver.lastSubtype(), QByteArray("PolyLine"));
        std::vector<pdf::PDFReal> vertices = driver.lastNumbers("Vertices");
        QCOMPARE(vertices.size(), size_t(4));
        QVERIFY(qAbs(vertices[0] - 50.0) < 1.0 && qAbs(vertices[2] - 150.0) < 1.0);
        QVERIFY(!polyline.isActive());

        // A double click finishes at the clicked point, which is taken once
        polyline.setActive(true);
        driver.click(QPointF(50, 100));
        driver.click(QPointF(150, 100));
        driver.doubleClick(QPointF(150, 180));
        QCOMPARE(driver.modificationCount, 2);
        vertices = driver.lastNumbers("Vertices");
        QCOMPARE(vertices.size(), size_t(6));
        QVERIFY(qAbs(vertices[4] - 150.0) < 1.0 && qAbs(vertices[5] - 180.0) < 1.0);

        // Backspace removes the last point, the right button finishes
        polyline.setActive(true);
        driver.click(QPointF(50, 200));
        driver.click(QPointF(150, 200));
        driver.click(QPointF(300, 390));
        driver.key(Qt::Key_Backspace);
        driver.click(QPointF(150, 260));
        driver.move(QPointF(250, 300));
        driver.click(QPointF(250, 300), Qt::NoModifier, Qt::RightButton);
        QCOMPARE(driver.modificationCount, 3);
        vertices = driver.lastNumbers("Vertices");
        QCOMPARE(vertices.size(), size_t(6));
        QVERIFY(qAbs(vertices[4] - 150.0) < 1.0 && qAbs(vertices[5] - 260.0) < 1.0);

        // Shift locks the angle of each segment
        polyline.setActive(true);
        driver.click(QPointF(50, 300));
        driver.click(QPointF(150, 309), Qt::ShiftModifier);
        driver.click(QPointF(158, 380), Qt::ShiftModifier);
        driver.key(Qt::Key_Enter);
        QCOMPARE(driver.modificationCount, 4);
        vertices = driver.lastNumbers("Vertices");
        QCOMPARE(vertices.size(), size_t(6));
        QVERIFY2(qAbs(vertices[1] - vertices[3]) < 0.01 && qAbs(vertices[2] - vertices[4]) < 0.01,
                 qPrintable(QString("%1 %2 %3 %4 %5 %6").arg(vertices[0]).arg(vertices[1]).arg(vertices[2]).arg(vertices[3]).arg(vertices[4]).arg(vertices[5])));

        // Escape drops the points and keeps the tool; the right button without enough points too
        polyline.setActive(true);
        driver.click(QPointF(300, 50));
        driver.click(QPointF(350, 50));
        QVERIFY(polyline.cancelPendingInput());
        QVERIFY(polyline.isActive());
        QVERIFY(!polyline.cancelPendingInput());
        driver.key(Qt::Key_Return);
        QCOMPARE(driver.modificationCount, 4);
        driver.click(QPointF(300, 80));
        driver.click(QPointF(300, 80), Qt::NoModifier, Qt::RightButton);
        driver.key(Qt::Key_Return);
        QCOMPARE(driver.modificationCount, 4);
        QVERIFY(polyline.isActive());
    }

    QAction polygonAction;
    pdf::PDFCreateLineTypeTool polygon(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::Polygon, &polygonAction, nullptr);
    {
        ToolDriver driver(fixture, polygon);

        // Two corners are no polygon
        driver.click(QPointF(50, 50));
        driver.click(QPointF(150, 50));
        driver.key(Qt::Key_Return);
        QCOMPARE(driver.modificationCount, 0);
        QVERIFY(polygon.isActive());

        // A corner clicked twice is taken once, a click on the first corner closes
        // the shape without a point added twice
        driver.click(QPointF(150, 150));
        driver.click(QPointF(150, 150));
        driver.click(QPointF(50, 150));
        driver.click(QPointF(50, 50));
        driver.key(Qt::Key_Return);
        QCOMPARE(driver.modificationCount, 1);
        QCOMPARE(driver.lastSubtype(), QByteArray("Polygon"));

        // Four corners and the first one again (the vertices of a polygon are written closed)
        const std::vector<pdf::PDFReal> vertices = driver.lastNumbers("Vertices");
        QCOMPARE(vertices.size(), size_t(10));
        QVERIFY(qAbs(vertices[4] - 150.0) < 1.0 && qAbs(vertices[5] - 150.0) < 1.0 && qAbs(vertices[6] - 50.0) < 1.0 && qAbs(vertices[7] - 150.0) < 1.0);
        QVERIFY(qAbs(vertices[8] - vertices[0]) < 0.01 && qAbs(vertices[9] - vertices[1]) < 0.01);
        QVERIFY(!polygon.isActive());

        // The preview shows the shape with the cursor as the next corner
        polygon.setActive(true);
        driver.click(QPointF(200, 200));
        driver.click(QPointF(300, 200));
        driver.move(QPointF(300, 300));
        const QImage image = driver.drawPreview();
        QVERIFY(driver.isDrawnAt(image, QPointF(250, 200)));
        QVERIFY(driver.isDrawnAt(image, QPointF(300, 250)));
    }

    QAction cloudAction;
    pdf::PDFCreateLineTypeTool cloud(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::CloudPolygon, &cloudAction, nullptr);
    {
        ToolDriver driver(fixture, cloud);
        driver.click(QPointF(200, 200));
        driver.click(QPointF(300, 200));
        driver.doubleClick(QPointF(250, 300));
        QCOMPARE(driver.modificationCount, 1);
        QCOMPARE(driver.lastSubtype(), QByteArray("Polygon"));
        QCOMPARE(driver.lastNumbers("Vertices").size(), size_t(8));
        QVERIFY(driver.lastAnnotation()->hasKey("BE"));
    }
}

void AnnotationToolsTest::squaresAndCircles()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction rectangleAction;
    pdf::PDFCreateLineTypeTool rectangle(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::Rectangle, &rectangleAction, nullptr);
    {
        ToolDriver driver(fixture, rectangle);

        // A click without a drag and a second click at the same place draw nothing,
        // the first corner stays and the next click is the opposite corner
        driver.doubleClick(QPointF(100, 100));
        QCOMPARE(driver.modificationCount, 0);
        QVERIFY(rectangle.isActive());
        driver.click(QPointF(180, 150));
        QCOMPARE(driver.modificationCount, 1);
        QCOMPARE(driver.lastSubtype(), QByteArray("Square"));
        QRectF box = driver.lastRectangle();
        QVERIFY2(qAbs(box.width() - 80.0) < 4.0 && qAbs(box.height() - 50.0) < 4.0, qPrintable(QString("%1 x %2").arg(box.width()).arg(box.height())));

        // Shift draws a square of the longer side
        rectangle.setActive(true);
        driver.drag(QPointF(200, 200), QPointF(300, 240), Qt::ShiftModifier);
        QCOMPARE(driver.modificationCount, 2);
        box = driver.lastRectangle();
        QVERIFY2(qAbs(box.width() - box.height()) < 0.01 && qAbs(box.width() - 100.0) < 4.0, qPrintable(QString("%1 x %2").arg(box.width()).arg(box.height())));
        QVERIFY(qAbs(box.center().x() - 250.0) < 1.5 && qAbs(box.center().y() - 250.0) < 1.5);
    }

    QAction ellipseAction;
    pdf::PDFCreateEllipseTool ellipse(proxy, &fixture.tools, &ellipseAction, nullptr);
    {
        ToolDriver driver(fixture, ellipse);

        // Two clicks at one place draw nothing
        driver.doubleClick(QPointF(100, 300));
        QCOMPARE(driver.modificationCount, 0);
        QVERIFY(ellipse.isActive());

        // Escape drops the picked corner and keeps the tool
        QVERIFY(ellipse.cancelPendingInput());
        QVERIFY(!ellipse.cancelPendingInput());
        QVERIFY(ellipse.isActive());

        driver.drag(QPointF(100, 300), QPointF(220, 350));
        QCOMPARE(driver.modificationCount, 1);
        QCOMPARE(driver.lastSubtype(), QByteArray("Circle"));
        QRectF box = driver.lastRectangle();
        QVERIFY2(qAbs(box.width() - 120.0) < 4.0 && qAbs(box.height() - 50.0) < 4.0, qPrintable(QString("%1 x %2").arg(box.width()).arg(box.height())));
        QVERIFY(!ellipse.isActive());

        // Shift draws a circle, the preview shows it
        ellipse.setActive(true);
        driver.press(QPointF(250, 50), Qt::ShiftModifier);
        driver.move(QPointF(350, 80), Qt::LeftButton, Qt::ShiftModifier);
        const QImage image = driver.drawPreview();
        QVERIFY(driver.isDrawnAt(image, QPointF(300, 150)));
        QVERIFY(!driver.isDrawnAt(image, QPointF(300, 80)));
        driver.release(QPointF(350, 80), Qt::ShiftModifier);
        QCOMPARE(driver.modificationCount, 2);
        box = driver.lastRectangle();
        QVERIFY2(qAbs(box.width() - box.height()) < 0.01 && qAbs(box.width() - 100.0) < 4.0, qPrintable(QString("%1 x %2").arg(box.width()).arg(box.height())));
    }
}

void AnnotationToolsTest::freehandStrokes()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction freehandAction;
    pdf::PDFCreateFreehandCurveTool freehand(proxy, &fixture.tools, &freehandAction, nullptr);
    ToolDriver driver(fixture, freehand);

    auto drawStroke = [&driver](QPointF start)
    {
        driver.press(start);
        driver.move(start + QPointF(20, 30), Qt::LeftButton);
        driver.move(start + QPointF(50, 40), Qt::LeftButton);
        driver.release(start + QPointF(80, 20));
    };
    auto getStrokeCount = [&driver]() -> size_t
    {
        const pdf::PDFDictionary* dictionary = driver.lastAnnotation();
        const pdf::PDFObject inkList = dictionary ? driver.document->getObject(dictionary->get("InkList")) : pdf::PDFObject();
        return inkList.isArray() ? inkList.getArray()->getCount() : 0;
    };

    // A click without a move draws nothing
    driver.click(QPointF(40, 40));
    QCOMPARE(driver.modificationCount, 0);

    // The tool stays after a stroke, so more strokes can be drawn
    drawStroke(QPointF(40, 40));
    QCOMPARE(driver.modificationCount, 1);
    QCOMPARE(driver.lastSubtype(), QByteArray("Ink"));
    QCOMPARE(getStrokeCount(), size_t(1));
    QVERIFY(freehand.isActive());
    const QRectF firstBox = driver.lastRectangle();

    // A stroke drawn right after belongs to the same drawing (one markup, one row of the list)
    drawStroke(QPointF(40, 140));
    QCOMPARE(driver.modificationCount, 2);
    QCOMPARE(driver.annotationCount(), size_t(1));
    QCOMPARE(getStrokeCount(), size_t(2));
    QVERIFY(driver.lastRectangle().height() > firstBox.height() + 50.0);
    QVERIFY(driver.lastAnnotation()->hasKey("AP"));

    // The second press of two quick clicks starts a stroke too
    {
        const QPointF start(40, 240);
        driver.click(start);
        const QPoint position = driver.toDevice(start);
        QMouseEvent event(QEvent::MouseButtonDblClick, position, position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        freehand.mouseDoubleClickEvent(&fixture.widget, &event);
        driver.move(start + QPointF(30, 10), Qt::LeftButton);
        driver.release(start + QPointF(60, 0));
    }
    QCOMPARE(driver.modificationCount, 3);
    QCOMPARE(driver.annotationCount(), size_t(1));
    QCOMPARE(getStrokeCount(), size_t(3));

    // Escape drops the stroke being drawn and keeps the tool
    driver.press(QPointF(200, 40));
    driver.move(QPointF(240, 60), Qt::LeftButton);
    QVERIFY(freehand.cancelPendingInput());
    QVERIFY(!freehand.cancelPendingInput());
    driver.release(QPointF(260, 60));
    QCOMPARE(driver.modificationCount, 3);
    QVERIFY(freehand.isActive());

    // The middle button is left to the view (the sheet is dragged by it)
    QVERIFY(!driver.press(QPointF(200, 40), Qt::NoModifier, Qt::MiddleButton));
    QCOMPARE(driver.modificationCount, 3);

    // A stroke of another style is another markup
    freehand.setPenWidth(freehand.getPenWidth() + 3.0);
    drawStroke(QPointF(200, 140));
    QCOMPARE(driver.modificationCount, 4);
    QCOMPARE(driver.annotationCount(), size_t(2));
    QCOMPARE(getStrokeCount(), size_t(1));

    // ... and a stroke drawn after the tool was started again too
    freehand.setActive(false);
    freehand.setActive(true);
    drawStroke(QPointF(200, 240));
    QCOMPARE(driver.modificationCount, 5);
    QCOMPARE(driver.annotationCount(), size_t(3));
    freehand.setPenWidth(freehand.getPenWidth() - 3.0);
}

void AnnotationToolsTest::middleButtonLeftToTheView()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    // The sheet can be dragged by the middle button while a shape is being drawn:
    // the tool does not take the button and the picked points stay
    QAction polylineAction;
    pdf::PDFCreateLineTypeTool polyline(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::PolyLine, &polylineAction, nullptr);
    ToolDriver driver(fixture, polyline);
    driver.click(QPointF(50, 50));
    driver.click(QPointF(150, 50));

    QVERIFY(driver.press(QPointF(200, 200)));
    driver.release(QPointF(200, 200));
    QVERIFY(!driver.press(QPointF(300, 300), Qt::NoModifier, Qt::MiddleButton));
    {
        const QPoint position = driver.toDevice(QPointF(320, 320));
        QMouseEvent moveEvent(QEvent::MouseMove, position, position, Qt::NoButton, Qt::MiddleButton, Qt::NoModifier);
        polyline.mouseMoveEvent(&fixture.widget, &moveEvent);
        QVERIFY(!moveEvent.isAccepted());
        QMouseEvent releaseEvent(QEvent::MouseButtonRelease, position, position, Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
        polyline.mouseReleaseEvent(&fixture.widget, &releaseEvent);
        QVERIFY(!releaseEvent.isAccepted());
    }

    driver.key(Qt::Key_Return);
    QCOMPARE(driver.modificationCount, 1);
    QCOMPARE(driver.lastNumbers("Vertices").size(), size_t(6));
}

void AnnotationToolsTest::deleteToolRemovesOneMarkup()
{
    pdf::PDFDocumentBuilder builder;
    const auto page = builder.appendPage(QRectF(0, 0, 200, 200));
    const auto area = builder.createAnnotationSquare(page, QRectF(20, 20, 160, 160), 1.0, Qt::yellow, Qt::black, "Area", "Area", "");
    builder.createAnnotationSquare(page, QRectF(80, 80, 40, 40), 1.0, Qt::green, Qt::black, "Fixture", "Fixture", "");
    AnnotationFixture fixture(builder.build());

    QAction action;
    pdf::PDFDeleteAnnotationTool tool(fixture.widget.getDrawWidgetProxy(), &fixture.tools, &action, nullptr);
    ToolDriver driver(fixture, tool);
    driver.click(QPointF(100, 100));
    QCOMPARE(driver.modificationCount, 1);

    // The large markup below the clicked one stays
    const std::vector<pdf::PDFObjectReference> annotations = driver.document->getCatalog()->getPage(0)->getAnnotations();
    QVERIFY(annotations == std::vector<pdf::PDFObjectReference>{ area });
}

void AnnotationToolsTest::smallCornersAreKept()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 400, 400));
    AnnotationFixture fixture(builder.build());
    auto* proxy = fixture.widget.getDrawWidgetProxy();

    QAction polylineAction;
    pdf::PDFCreateLineTypeTool polyline(proxy, &fixture.tools, pdf::PDFCreateLineTypeTool::Type::PolyLine, &polylineAction, nullptr);
    ToolDriver driver(fixture, polyline);

    // A corner 8 points large is drawn, then the view is zoomed out before the polyline is finished
    driver.click(QPointF(50, 50));
    driver.click(QPointF(150, 50));
    driver.click(QPointF(158, 58));
    driver.click(QPointF(158, 200));
    proxy->zoom(0.1);
    driver.key(Qt::Key_Return);
    QCOMPARE(driver.modificationCount, 1);
    QCOMPARE(driver.lastNumbers("Vertices").size(), size_t(8));
}

QTEST_MAIN(AnnotationToolsTest)

#include "tst_annotationtoolstest.moc"
