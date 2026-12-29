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

#include "dimensiontool.h"
#include "lightingshapetool.h"

#include "pdfannotation.h"
#include "pdfannotationgeometrydialog.h"
#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdflengthentry.h"
#include "pdfmeasure.h"
#include "pdfprogress.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QComboBox>
#include <QSignalSpy>

#include <algorithm>
#include <array>
#include <memory>
#include <cmath>

using namespace pdf;
using namespace pdfplugin;

/// Typed lengths and angles of the next point ("sketch to scale"): parsing of the lengths
/// in feet and inches and in the metric units, the direction on the screen of rotated pages,
/// the measuring tools, the wire run tool and the lengths of placed measurements at the
/// scale of the drawing in the geometry dialog
class LengthEntryTest : public QObject
{
    Q_OBJECT

private slots:
    void parseLength();
    void parseAngle();
    void keys();
    void nextPoint();
    void screenDirectionOfRotatedPages();
    void linearDimensionByTypedLengthAndAngle();
    void polylineByTypedLengthsAndLockedAngle();
    void horizontalDimensionWithoutAngle();
    void tabInDrawWidget();
    void invalidLengthIsNotPlaced();
    void wireRunByTypedLength();
    void geometryDialogMeasuredLength();
    void geometryDialogUnitOfMeasurement();
    void scaleWarningOfSheetWithoutScale();
    void escapeCancelsShapeFirst();
    void cutoutsOfArea();
    void exportedMeasurementValue();

private:
    static std::unique_ptr<QKeyEvent> createKey(int key, const QString& text = QString(), Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    static void typeText(PDFLengthEntry& entry, const QString& text);
    static bool isNear(const QPointF& a, const QPointF& b, PDFReal tolerance = 1e-6);
    static PDFDocument createSheet(int rotation = 0);
};

/// Draw widget with the tool manager
struct LengthEntryFixture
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
    QAction toolAction;

    explicit LengthEntryFixture(PDFDocument initialDocument) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);
        toolAction.setCheckable(true);

        PDFModifiedDocument modified(document, nullptr);
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
    }

    ~LengthEntryFixture()
    {
        tools.setActiveTool(nullptr);
        tools.setDocument(PDFModifiedDocument());
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        widget.setAnnotationManager(nullptr);
        widget.setToolManager(nullptr);
    }

    void activate(PDFWidgetTool* tool)
    {
        tools.addTool(tool);
        tools.setDocument(PDFModifiedDocument(document, nullptr));
        tools.setActiveTool(tool);
    }

    QTransform pageToDevice() const
    {
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(0);
        return item ? item->pageToDeviceMatrix : QTransform();
    }

    QPoint device(const QPointF& pagePoint) const
    {
        return pageToDevice().map(pagePoint).toPoint();
    }

    QPointF page(const QPoint& devicePoint) const
    {
        return pageToDevice().inverted().map(QPointF(devicePoint));
    }

    void move(QPoint position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        QMouseEvent moveEvent(QEvent::MouseMove, position, widget.mapToGlobal(position), Qt::NoButton, Qt::NoButton, modifiers);
        tools.mouseMoveEvent(&widget, &moveEvent);
    }

    void pick(QPoint position, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        move(position, modifiers);
        QMouseEvent pressEvent(QEvent::MouseButtonPress, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, modifiers);
        tools.mousePressEvent(&widget, &pressEvent);
        QMouseEvent releaseEvent(QEvent::MouseButtonRelease, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::NoButton, modifiers);
        tools.mouseReleaseEvent(&widget, &releaseEvent);
    }

    /// Sends the key, returns true, if it was accepted
    bool key(int key, const QString& text = QString())
    {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier, text);
        event.ignore();
        tools.keyPressEvent(&widget, &event);
        return event.isAccepted();
    }

    void type(const QString& text)
    {
        for (const QChar character : text)
        {
            if (character == '\t')
            {
                key(Qt::Key_Tab);
            }
            else
            {
                key(Qt::Key_unknown, QString(character));
            }
        }
    }
};

std::unique_ptr<QKeyEvent> LengthEntryTest::createKey(int key, const QString& text, Qt::KeyboardModifiers modifiers)
{
    std::unique_ptr<QKeyEvent> event = std::make_unique<QKeyEvent>(QEvent::KeyPress, key, modifiers, text);
    event->ignore();
    return event;
}

void LengthEntryTest::typeText(PDFLengthEntry& entry, const QString& text)
{
    for (const QChar character : text)
    {
        std::unique_ptr<QKeyEvent> event = character == '\t' ? createKey(Qt::Key_Tab) : createKey(Qt::Key_unknown, QString(character));
        entry.keyPressEvent(event.get());
    }
}

bool LengthEntryTest::isNear(const QPointF& a, const QPointF& b, PDFReal tolerance)
{
    return std::abs(a.x() - b.x()) <= tolerance && std::abs(a.y() - b.y()) <= tolerance;
}

PDFDocument LengthEntryTest::createSheet(int rotation)
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
    if (rotation != 0)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Rotate");
        factory << PDFInteger(rotation);
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(page, factory.takeObject());
    }
    return builder.build();
}

void LengthEntryTest::parseLength()
{
    auto parse = [](const QString& text, const QString& unit) { return PDFLengthEntry::parseLength(text, unit); };
    auto compareLength = [&](const QString& text, const QString& unit, PDFReal expected)
    {
        const std::optional<PDFReal> value = parse(text, unit);
        QVERIFY2(value.has_value(), qPrintable(text));
        QVERIFY2(std::abs(*value - expected) < 1e-9, qPrintable(QString("%1 -> %2, expected %3").arg(text).arg(*value).arg(expected)));
    };

    // A number without a unit is in the unit of the measurements
    compareLength("35.5", "ft", 35.5);
    compareLength("35,5", "m", 35.5);
    compareLength(".5", "ft", 0.5);
    compareLength("120", "ftin", 120.0);

    // Commas of thousands: a typed 1,250 is not 1.25
    compareLength("1,250", "ft", 1250.0);
    compareLength("1,250'", "ft", 1250.0);
    compareLength("1,250.5 ft", "ft", 1250.5);
    compareLength("12,345,678", "ft", 12345678.0);
    compareLength("1,250'-6\"", "ft", 1250.5);
    compareLength("1,25", "ft", 1.25);
    compareLength("0,250", "ft", 0.25);
    compareLength("1,2505", "ft", 1.2505);
    compareLength("12,5 m", "m", 12.5);
    {
        // A user with the decimal comma types 1,250 for 1.25
        const QLocale locale;
        QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
        compareLength("1,250", "m", 1.25);
        compareLength("1,250,000", "m", 1250000.0);
        compareLength("35,5", "m", 35.5);
        QLocale::setDefault(locale);
    }

    // Feet and inches
    compareLength("120'", "ft", 120.0);
    compareLength("12'-6\"", "ft", 12.5);
    compareLength("12' 6\"", "ft", 12.5);
    compareLength("12'6", "ft", 12.5);
    compareLength("12' 6 1/2\"", "ft", 12.0 + 6.5 / 12.0);
    compareLength("12'-6 1/2\"", "ft", 12.0 + 6.5 / 12.0);
    compareLength("6\"", "ft", 0.5);
    compareLength("3/4\"", "in", 0.75);
    compareLength("3 ft 6 in", "ft", 3.5);
    compareLength("2 yd", "ft", 6.0);
    compareLength("12 FT", "ft", 12.0);

    // Units of other systems are converted
    compareLength("10 m", "ft", 10.0 / 0.3048);
    compareLength("1000 mm", "m", 1.0);
    compareLength("100'", "m", 30.48);
    compareLength("1 km", "m", 1000.0);
    compareLength("1 mi", "ft", 5280.0);
    compareLength("72 pt", "in", 1.0);

    // Not lengths
    QVERIFY(!parse("", "ft"));
    QVERIFY(!parse("abc", "ft"));
    QVERIFY(!parse("12 6", "ft"));
    QVERIFY(!parse("12 xyz", "ft"));
    QVERIFY(!parse("1/0", "ft"));
    QVERIFY(!parse("-12", "ft"));
    QVERIFY(!parse("12'-", "ft"));

    // Unknown unit of the drawing: plain numbers and the same unit only
    compareLength("5", "units", 5.0);
    QVERIFY(!parse("5 ft", "units"));

    QCOMPARE(PDFLengthEntry::getPointsPerUnit("ft"), 864.0);
    QCOMPARE(PDFLengthEntry::getPointsPerUnit("ft-in"), 864.0);
    QCOMPARE(PDFLengthEntry::getPointsPerUnit("Feet"), 864.0);
    QCOMPARE(PDFLengthEntry::getPointsPerUnit("units"), 0.0);
}

void LengthEntryTest::parseAngle()
{
    QCOMPARE(PDFLengthEntry::parseAngle("45").value(), 45.0);
    QCOMPARE(PDFLengthEntry::parseAngle("-30.5").value(), -30.5);
    QCOMPARE(PDFLengthEntry::parseAngle("22,5").value(), 22.5);
    QCOMPARE(PDFLengthEntry::parseAngle(QString("90") + QChar(0x00B0)).value(), 90.0);
    QVERIFY(!PDFLengthEntry::parseAngle(""));
    QVERIFY(!PDFLengthEntry::parseAngle("abc"));
}

void LengthEntryTest::keys()
{
    PDFLengthEntry entry;

    // Only a number starts the length, other keys stay for the tool
    std::unique_ptr<QKeyEvent> letter = createKey(Qt::Key_C, "c");
    QVERIFY(!entry.isKeyUsed(letter.get()));
    std::unique_ptr<QKeyEvent> enter = createKey(Qt::Key_Return, "\r");
    QVERIFY(!entry.isKeyUsed(enter.get()));
    std::unique_ptr<QKeyEvent> escape = createKey(Qt::Key_Escape);
    QVERIFY(!entry.isKeyUsed(escape.get()));
    std::unique_ptr<QKeyEvent> backspace = createKey(Qt::Key_Backspace);
    QVERIFY(!entry.isKeyUsed(backspace.get()));
    std::unique_ptr<QKeyEvent> controlDigit = createKey(Qt::Key_1, "1", Qt::ControlModifier);
    QVERIFY(!entry.isKeyUsed(controlDigit.get()));

    typeText(entry, "12'-6\"");
    QCOMPARE(entry.getLengthText(), QString("12'-6\""));
    QVERIFY(!entry.isAngleFieldActive());

    // Letters of the units after the number
    typeText(entry, " ft");
    QCOMPARE(entry.getLengthText(), QString("12'-6\" ft"));
    for (int i = 0; i < 3; ++i)
    {
        std::unique_ptr<QKeyEvent> event = createKey(Qt::Key_Backspace);
        QCOMPARE(entry.keyPressEvent(event.get()), PDFLengthEntry::KeyResult::Edited);
        QVERIFY(event->isAccepted());
    }
    QCOMPARE(entry.getLengthText(), QString("12'-6\""));

    // Tab and the angle
    typeText(entry, "\t-45");
    QVERIFY(entry.isAngleFieldActive());
    QCOMPARE(entry.getAngleText(), QString("-45"));
    QVERIFY(entry.getText().contains("12'-6\""));
    QVERIFY(entry.getText().contains("-45_"));

    // Backspace over the empty angle goes back to the length
    for (int i = 0; i < 4; ++i)
    {
        std::unique_ptr<QKeyEvent> event = createKey(Qt::Key_Backspace);
        entry.keyPressEvent(event.get());
    }
    QVERIFY(!entry.isAngleFieldActive());
    QCOMPARE(entry.getAngleText(), QString());

    // < switches to the angle too
    typeText(entry, "<30");
    QCOMPARE(entry.getAngleText(), QString("30"));

    std::unique_ptr<QKeyEvent> commit = createKey(Qt::Key_Enter, "\r");
    QCOMPARE(entry.keyPressEvent(commit.get()), PDFLengthEntry::KeyResult::Commit);

    std::unique_ptr<QKeyEvent> clear = createKey(Qt::Key_Escape);
    QCOMPARE(entry.keyPressEvent(clear.get()), PDFLengthEntry::KeyResult::Edited);
    QVERIFY(entry.isEmpty());

    // Without the angle field, Tab is not used
    entry.setAngleEnabled(false);
    std::unique_ptr<QKeyEvent> tab = createKey(Qt::Key_Tab);
    QVERIFY(!entry.isKeyUsed(tab.get()));
    QCOMPARE(entry.keyPressEvent(tab.get()), PDFLengthEntry::KeyResult::Ignored);
    QVERIFY(!tab->isAccepted());
}

void LengthEntryTest::nextPoint()
{
    PDFLengthEntry entry;
    entry.setScaleProvider([](PDFInteger, const QPointF&)
    {
        // 1 pt = 0.5 ft
        PDFLengthEntry::Scale scale;
        scale.unitsPerPagePoint = 0.5;
        scale.unit = "ft";
        return scale;
    });

    const QPointF last(100, 100);

    // Nothing typed, the cursor is the point
    QCOMPARE(entry.getNextPoint(0, last, QPointF(130, 77), PageRotation::None, false), QPointF(130, 77));
    QVERIFY(!entry.isValid(0, last));

    // Length in the direction of the cursor (down on the screen is down on the page)
    entry.setTexts("10'", QString());
    QVERIFY(entry.isValid(0, last));
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(100, 50), PageRotation::None, false), QPointF(100, 80)));

    // Length and angle (counterclockwise on the screen = counterclockwise on the page)
    entry.setTexts("10'", "0");
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(0, 0), PageRotation::None, false), QPointF(120, 100)));
    entry.setTexts("10'", "90");
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(0, 0), PageRotation::None, false), QPointF(100, 120)));
    entry.setTexts("120\"", "180");
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(0, 0), PageRotation::None, false), QPointF(80, 100)));

    // Locked to 45 degrees, length typed
    entry.setTexts("10", QString());
    const PDFReal diagonal = 20.0 / std::sqrt(2.0);
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(130, 128), PageRotation::None, true), QPointF(100 + diagonal, 100 + diagonal)));

    // Angle only - the cursor is projected onto the direction
    entry.setTexts(QString(), "90");
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(107, 150), PageRotation::None, false), QPointF(100, 150)));

    // Locked to 45 degrees without a typed length
    entry.clear();
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(160, 104), PageRotation::None, true), QPointF(160, 100)));
    QVERIFY(isNear(PDFLengthEntry::lockAngle(last, QPointF(160, 104), PageRotation::None), QPointF(160, 100)));

    // The direction of the angle is on the screen, a rotated page has another direction
    entry.setTexts("10'", "0");
    QVERIFY(isNear(entry.getNextPoint(0, last, QPointF(0, 0), PageRotation::Rotate90, false), QPointF(100, 120)));

    // Invalid texts: the point stays at the cursor
    entry.setTexts("abc", QString());
    QVERIFY(!entry.isValid(0, last));
    QCOMPARE(entry.getNextPoint(0, last, QPointF(130, 77), PageRotation::None, false), QPointF(130, 77));
    entry.setTexts("10", "x");
    QVERIFY(!entry.isValid(0, last));

    // Unknown scale of the sheet
    PDFLengthEntry withoutScale;
    withoutScale.setTexts("10", QString());
    QVERIFY(!withoutScale.isValid(0, last));
}

void LengthEntryTest::screenDirectionOfRotatedPages()
{
    // Directions computed for the rotation are the directions on the screen
    for (const int rotation : { 0, 90, 180, 270 })
    {
        LengthEntryFixture fixture(createSheet(rotation));
        const PDFPage* page = fixture.document->getCatalog()->getPage(0);
        const PageRotation pageRotation = getPageRotationCombined(page->getPageRotation(), fixture.widget.getDrawWidgetProxy()->getPageRotation());
        const QTransform matrix = fixture.pageToDevice();
        QVERIFY(!matrix.isIdentity());

        for (const QPointF& vector : { QPointF(1, 0), QPointF(0, 1), QPointF(3, -2) })
        {
            QPointF screen = matrix.map(vector) - matrix.map(QPointF(0, 0));
            screen /= std::hypot(screen.x(), screen.y());
            const QPointF mapped = PDFLengthEntry::mapPageToScreen(vector / std::hypot(vector.x(), vector.y()), pageRotation);
            QVERIFY2(isNear(screen, mapped, 0.01), qPrintable(QString("rotation %1: %2 %3 / %4 %5").arg(rotation).arg(screen.x()).arg(screen.y()).arg(mapped.x()).arg(mapped.y())));
            QVERIFY(isNear(PDFLengthEntry::mapScreenToPage(mapped, pageRotation), vector / std::hypot(vector.x(), vector.y())));
        }
    }
}

void LengthEntryTest::linearDimensionByTypedLengthAndAngle()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::Linear, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 0.5, "ft" }; });
    fixture.activate(tool);

    std::vector<Dimension> spy;
    QObject::connect(tool, &DimensionTool::dimensionCreated, tool, [&spy](Dimension dimension) { spy.push_back(dimension); });
    const QPoint start = fixture.device(QPointF(100, 300));

    // Digits before the first point are not a length, after it they are
    QVERIFY(!fixture.key(Qt::Key_unknown, "1"));
    fixture.pick(start);
    const QPointF startPoint = fixture.page(start);
    QVERIFY(fixture.key(Qt::Key_unknown, "1"));
    fixture.type("00'\t45");
    QCOMPARE(tool->getLengthEntry().getLengthText(), QString("100'"));
    QCOMPARE(tool->getLengthEntry().getAngleText(), QString("45"));
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));

    QCOMPARE(spy.size(), size_t(1));
    const Dimension dimension = spy.front();
    QCOMPARE(dimension.getType(), Dimension::Linear);
    QCOMPARE(dimension.getPolygon().size(), size_t(2));
    QVERIFY(isNear(dimension.getPolygon().front(), startPoint));
    const PDFReal step = 200.0 / std::sqrt(2.0);
    QVERIFY(isNear(dimension.getPolygon().back(), startPoint + QPointF(step, step), 1e-6));
    QVERIFY(std::abs(dimension.getMeasuredValue() - 200.0) < 1e-6);
    QVERIFY(tool->getLengthEntry().isEmpty());
}

void LengthEntryTest::polylineByTypedLengthsAndLockedAngle()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::Polyline, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 0.5, "ft" }; });
    fixture.activate(tool);

    std::vector<Dimension> spy;
    QObject::connect(tool, &DimensionTool::dimensionCreated, tool, [&spy](Dimension dimension) { spy.push_back(dimension); });
    const QPoint start = fixture.device(QPointF(100, 300));
    fixture.pick(start);
    const QPointF startPoint = fixture.page(start);

    // The cursor to the right of the first point gives the direction
    fixture.move(fixture.device(QPointF(250, 302)));
    fixture.type("25'");
    QVERIFY(fixture.key(Qt::Key_Enter, "\r"));
    QVERIFY(spy.empty());

    // Shift locks a click to 45 degrees (the click is a bit off the diagonal)
    const QPointF second = startPoint + QPointF(50, 0);
    fixture.pick(fixture.device(second + QPointF(60, 64)), Qt::ShiftModifier);
    QVERIFY(tool->isAngleLocked());
    fixture.move(fixture.device(second + QPointF(60, 64)));
    QVERIFY(!tool->isAngleLocked());

    // A typed length of a clicked point: the click gives only the direction
    fixture.type("10");
    fixture.pick(fixture.device(second + QPointF(200, 0)));

    // Enter with nothing typed finishes the polyline
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(spy.size(), size_t(1));
    const Dimension dimension = spy.front();
    QCOMPARE(dimension.getType(), Dimension::Polyline);
    const std::vector<QPointF>& points = dimension.getPolygon();
    QCOMPARE(points.size(), size_t(4));
    QVERIFY(isNear(points[0], startPoint));
    QVERIFY(std::abs(QLineF(points[0], points[1]).length() - 50.0) < 1e-6);
    QVERIFY(isNear(points[1], second, 2.0));
    const QPointF secondPoint = points[1];
    QVERIFY(std::abs(points[2].x() - secondPoint.x() - (points[2].y() - secondPoint.y())) < 1e-6);
    QVERIFY(points[2].x() > secondPoint.x());
    const QLineF lastSegment(points[2], points[3]);
    QVERIFY(std::abs(lastSegment.length() - 20.0) < 1e-6);
}

void LengthEntryTest::horizontalDimensionWithoutAngle()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::LinearHorizontal, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 1.0 / 12.0, "ft" }; });
    fixture.activate(tool);

    std::vector<Dimension> spy;
    QObject::connect(tool, &DimensionTool::dimensionCreated, tool, [&spy](Dimension dimension) { spy.push_back(dimension); });
    const QPoint start = fixture.device(QPointF(300, 300));
    fixture.pick(start);
    const QPointF startPoint = fixture.page(start);

    // Cursor to the lower left - the horizontal line goes to the left
    fixture.move(fixture.device(QPointF(200, 250)));
    QVERIFY(!fixture.key(Qt::Key_Tab));
    fixture.type("6'-6\"");
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));

    QCOMPARE(spy.size(), size_t(1));
    const Dimension dimension = spy.front();
    QVERIFY(isNear(dimension.getPolygon().back(), startPoint - QPointF(78.0, 0.0), 1e-6));
}

void LengthEntryTest::tabInDrawWidget()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::Linear, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 0.5, "ft" }; });
    fixture.activate(tool);
    fixture.pick(fixture.device(QPointF(100, 300)));
    fixture.type("10");

    // Tab of the draw widget switches to the angle instead of moving the focus
    QWidget* drawWidget = fixture.widget.getDrawWidget()->getWidget();
    QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier, "\t");
    QCoreApplication::sendEvent(drawWidget, &tab);
    QVERIFY(tab.isAccepted());
    QVERIFY(tool->getLengthEntry().isAngleFieldActive());

    // Without a picked point, Tab is not used by the tool
    fixture.tools.setActiveTool(nullptr);
    QKeyEvent query(QEvent::ShortcutOverride, Qt::Key_Tab, Qt::NoModifier, "\t");
    query.ignore();
    fixture.tools.shortcutOverrideEvent(drawWidget, &query);
    QVERIFY(!query.isAccepted());
}

void LengthEntryTest::invalidLengthIsNotPlaced()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::Linear, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 0.5, "ft" }; });
    fixture.activate(tool);

    std::vector<Dimension> spy;
    QObject::connect(tool, &DimensionTool::dimensionCreated, tool, [&spy](Dimension dimension) { spy.push_back(dimension); });
    QSignalSpy messages(tool, &DimensionTool::messageDisplayRequest);
    fixture.pick(fixture.device(QPointF(100, 300)));
    fixture.type("12 6");
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QVERIFY(spy.empty());
    QCOMPARE(messages.count(), 1);
    QCOMPARE(tool->getLengthEntry().getLengthText(), QString("12 6"));

    // Backspace removes the typed text, the picked point stays
    for (int i = 0; i < 4; ++i)
    {
        QVERIFY(fixture.key(Qt::Key_Backspace));
    }
    QVERIFY(tool->getLengthEntry().isEmpty());
    QVERIFY(spy.empty());
    fixture.type("4");
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(spy.size(), size_t(1));
    QVERIFY(std::abs(spy.front().getMeasuredValue() - 8.0) < 1e-6);
}

void LengthEntryTest::wireRunByTypedLength()
{
    LengthEntryFixture fixture(createSheet());
    LightingShapeTool* tool = new LightingShapeTool(fixture.widget.getDrawWidgetProxy(), LightingShapeTool::Mode::Polyline, &fixture.toolAction, &fixture.widget);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 0.25, "ft" }; });
    fixture.activate(tool);

    QSignalSpy spy(tool, &LightingShapeTool::shapePicked);
    const QPoint start = fixture.device(QPointF(100, 300));
    fixture.pick(start);
    const QPointF startPoint = fixture.page(start);

    // 30' up on the screen, then 10 m to the right (Tab and the angle)
    fixture.move(fixture.device(QPointF(100, 500)));
    fixture.type("30'");
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(tool->getPoints().size(), qsizetype(2));
    QVERIFY(isNear(tool->getPoints().back(), startPoint + QPointF(0, 120), 1e-6));

    fixture.type("10 m\t0");
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(tool->getPoints().size(), qsizetype(3));
    QVERIFY(isNear(tool->getPoints().back(), startPoint + QPointF(4.0 * 10.0 / 0.3048, 120), 1e-6));

    // Enter with nothing typed finishes the run
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.front().at(1).value<QPolygonF>().size(), qsizetype(3));

    // A tool without the scale does not take the digits
    LightingShapeTool* areaTool = new LightingShapeTool(fixture.widget.getDrawWidgetProxy(), LightingShapeTool::Mode::Area, &fixture.toolAction, &fixture.widget);
    fixture.activate(areaTool);
    fixture.pick(start);
    QVERIFY(!fixture.key(Qt::Key_unknown, "1"));
}

void LengthEntryTest::geometryDialogMeasuredLength()
{
    // Polyline of 3 points, 1 pt = 0.5 ft
    PDFAnnotationManipulator::EditablePoints points;
    points.points = { QPointF(0, 0), QPointF(100, 0), QPointF(100, 50) };
    points.isClosed = false;
    PDFAnnotationGeometryDialog dialog(QRectF(0, 0, 100, 50), points, PDFAnnotationManipulator::Capabilities(PDFAnnotationManipulator::EditPoints | PDFAnnotationManipulator::Move), nullptr);
    dialog.setMeasureUnit(0.5, "ft");
    QCOMPARE(dialog.findChild<QComboBox*>()->currentText(), QString("Measured (ft)"));
    QCOMPARE(dialog.getTotalLength(), 150.0);

    // Total length 100 ft = 200 pt: the last segment becomes 100 pt long in its direction
    dialog.setTotalLength(200.0);
    QVERIFY(dialog.isPointsChanged());
    QVERIFY(isNear(dialog.getPoints().back(), QPointF(100, 100), 1e-3));

    // A length shorter than the other segments is refused
    dialog.setTotalLength(50.0);
    QVERIFY(isNear(dialog.getPoints().back(), QPointF(100, 100), 1e-3));

    // Segment length in feet
    dialog.setSegment(0);
    dialog.setSegmentLength(40.0);
    QVERIFY(isNear(dialog.getPoints()[1], QPointF(40, 0), 1e-3));

    // Invalid unit is not added
    const int unitCount = dialog.findChild<QComboBox*>()->count();
    dialog.setMeasureUnit(0.0, "ft");
    QCOMPARE(dialog.findChild<QComboBox*>()->count(), unitCount);
}

void LengthEntryTest::geometryDialogUnitOfMeasurement()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
    const PDFObjectReference line = builder.createAnnotationLine(page, QRectF(100, 100, 200, 0), QPointF(100, 100), QPointF(300, 100), 1.0, QColor(), Qt::blue,
                                                                 "Author", "Length", "100 ft", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference plainLine = builder.createAnnotationLine(page, QRectF(100, 200, 200, 0), QPointF(100, 200), QPointF(300, 200), 1.0, QColor(), Qt::blue,
                                                                      "Author", "Line", "", AnnotationLineEnding::None, AnnotationLineEnding::None);

    // Measure of the scale 1 pt = 0.5 ft
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("IT");
    factory << WrapName("LineDimension");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Measure");
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("U");
    factory << QString("ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << 0.5;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(line, factory.takeObject());
    const PDFDocument document = builder.build();

    PDFAnnotationManipulator::EditablePoints points;
    points.points = { QPointF(100, 100), QPointF(300, 100) };
    PDFAnnotationGeometryDialog dialog(QRectF(100, 100, 200, 0), points, PDFAnnotationManipulator::Capabilities(PDFAnnotationManipulator::EditPoints), nullptr);
    QVERIFY(dialog.setMeasureUnitOfAnnotation(&document.getStorage(), line));
    QCOMPARE(dialog.findChild<QComboBox*>()->currentText(), QString("Measured (ft)"));

    // 150 ft = 300 pt
    dialog.setSegmentLength(300.0);
    QVERIFY(isNear(dialog.getPoints().back(), QPointF(400, 100), 1e-3));

    // Not a measurement
    PDFAnnotationGeometryDialog plainDialog(QRectF(100, 200, 200, 0), points, PDFAnnotationManipulator::Capabilities(PDFAnnotationManipulator::EditPoints), nullptr);
    QVERIFY(!plainDialog.setMeasureUnitOfAnnotation(&document.getStorage(), plainLine));
    QVERIFY(!plainDialog.setMeasureUnitOfAnnotation(nullptr, line));
    QCOMPARE(plainDialog.findChild<QComboBox*>()->count(), 3);
}

QTEST_MAIN(LengthEntryTest)

void LengthEntryTest::scaleWarningOfSheetWithoutScale()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::Polyline, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);

    // The left half of the sheet has no scale, the right half is a viewport with a scale
    const QString warning = "This sheet has no scale yet";
    std::vector<PDFInteger> askedPages;
    tool->setScaleWarningProvider([&](PDFInteger pageIndex, QPointF point)
    {
        askedPages.push_back(pageIndex);
        return point.x() < 300.0 ? warning : QString();
    });
    fixture.activate(tool);

    // Before the first point: the place under the cursor
    fixture.move(fixture.device(QPointF(100, 300)));
    QCOMPARE(tool->getScaleWarning(0), warning);
    QVERIFY(tool->getScaleWarning(1).isEmpty());
    QVERIFY(std::all_of(askedPages.cbegin(), askedPages.cend(), [](PDFInteger pageIndex) { return pageIndex == 0; }));
    fixture.move(fixture.device(QPointF(400, 300)));
    QVERIFY(tool->getScaleWarning(0).isEmpty());

    // After the first point: the scale of the first point is used by the measurement
    fixture.pick(fixture.device(QPointF(100, 300)));
    fixture.move(fixture.device(QPointF(400, 300)));
    QCOMPARE(tool->getScaleWarning(0), warning);

    // The warning is drawn next to the cursor
    QVERIFY(!fixture.widget.getDrawWidget()->getWidget()->grab().isNull());

    // Without the provider (or when calibrating) there is no warning
    QAction calibrateAction;
    QAction areaAction;
    DimensionTool calibrateTool(DimensionTool::Calibrate, fixture.widget.getDrawWidgetProxy(), &calibrateAction, nullptr);
    calibrateTool.setScaleWarningProvider([&warning](PDFInteger, QPointF) { return warning; });
    QVERIFY(calibrateTool.getScaleWarning(0).isEmpty());
    DimensionTool areaTool(DimensionTool::Area, fixture.widget.getDrawWidgetProxy(), &areaAction, nullptr);
    QVERIFY(areaTool.getScaleWarning(0).isEmpty());
}

void LengthEntryTest::escapeCancelsShapeFirst()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::Polyline, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    tool->setLengthScaleProvider([](PDFInteger, const QPointF&) { return PDFLengthEntry::Scale{ 0.5, "ft" }; });
    fixture.activate(tool);

    std::vector<Dimension> spy;
    QObject::connect(tool, &DimensionTool::dimensionCreated, tool, [&spy](Dimension dimension) { spy.push_back(dimension); });

    // Escape drops the unfinished polyline with its typed length, the tool stays
    fixture.pick(fixture.device(QPointF(100, 300)));
    fixture.pick(fixture.device(QPointF(200, 300)));
    fixture.type("25");
    QVERIFY(!tool->getLengthEntry().isEmpty());
    QVERIFY(fixture.key(Qt::Key_Escape));
    QCOMPARE(fixture.tools.getActiveTool(), tool);
    QVERIFY(tool->getLengthEntry().isEmpty());
    QVERIFY(!fixture.key(Qt::Key_Return, "\r"));
    QVERIFY(spy.empty());

    // A new polyline is drawn by the same tool
    fixture.pick(fixture.device(QPointF(100, 400)));
    fixture.pick(fixture.device(QPointF(200, 400)));
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(spy.size(), size_t(1));
    QCOMPARE(spy.front().getPolygon().size(), size_t(2));

    // Nothing is drawn: Escape stops the tool
    QVERIFY(fixture.key(Qt::Key_Escape));
    QVERIFY(!fixture.tools.getActiveTool());
}

void LengthEntryTest::cutoutsOfArea()
{
    LengthEntryFixture fixture(createSheet());
    DimensionTool* tool = new DimensionTool(DimensionTool::AreaWithCutouts, fixture.widget.getDrawWidgetProxy(), &fixture.toolAction, &fixture.widget);
    tool->setSnapToDrawing(false);
    fixture.activate(tool);

    std::vector<Dimension> spy;
    QObject::connect(tool, &DimensionTool::dimensionCreated, tool, [&spy](Dimension dimension) { spy.push_back(dimension); });

    auto pickRectangle = [&fixture](const QRectF& rectangle)
    {
        for (const QPointF& point : { rectangle.topLeft(), rectangle.topRight(), rectangle.bottomRight(), rectangle.bottomLeft() })
        {
            fixture.pick(fixture.device(point));
        }
        QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    };

    // Two overlapping cutouts, a cutout over the edge of the area and a cutout outside of it
    pickRectangle(QRectF(100, 200, 300, 300));
    pickRectangle(QRectF(150, 250, 60, 60));
    pickRectangle(QRectF(180, 250, 60, 60));
    pickRectangle(QRectF(370, 400, 60, 60));
    pickRectangle(QRectF(450, 250, 50, 50));
    QVERIFY(spy.empty());
    QVERIFY(fixture.key(Qt::Key_Return, "\r"));
    QCOMPARE(spy.size(), size_t(1));

    // The picked points are rounded to the pixels
    QCOMPARE(spy.front().getCutouts().size(), size_t(2));
    const PDFReal expectedArea = 300.0 * 300.0 - 90.0 * 60.0 - 30.0 * 60.0;
    QVERIFY2(qAbs(spy.front().getMeasuredValue() - expectedArea) < 0.02 * expectedArea, qPrintable(QString::number(spy.front().getMeasuredValue())));

    // The stored cutouts give the same area by the plain sum too
    const std::vector<QPointF>& outline = spy.front().getPolygon();
    PDFReal area = Dimension::computeMeasuredValue(Dimension::Area, outline, 1.0);
    for (const std::vector<QPointF>& cutout : spy.front().getCutouts())
    {
        area -= Dimension::computeMeasuredValue(Dimension::Area, cutout, 1.0);
    }
    QVERIFY(qAbs(area - spy.front().getMeasuredValue()) < 1e-2);

    // Exact values: closed polygons
    auto rectangle = [](PDFReal x, PDFReal y, PDFReal width, PDFReal height)
    {
        return std::vector<QPointF>{ QPointF(x, y), QPointF(x + width, y), QPointF(x + width, y + height), QPointF(x, y + height), QPointF(x, y) };
    };
    const std::vector<QPointF> square = rectangle(0, 0, 100, 100);
    QCOMPARE(Dimension::computeCutoutsArea(square, { }, 2.0), 0.0);
    QCOMPARE(Dimension::computeCutoutsPerimeter(square, { }, 2.0), 0.0);
    QVERIFY(qAbs(Dimension::computeCutoutsArea(square, { rectangle(10, 10, 20, 20), rectangle(20, 10, 20, 20) }, 2.0) - 4.0 * 600.0) < 1e-2);
    QVERIFY(qAbs(Dimension::computeCutoutsPerimeter(square, { rectangle(10, 10, 20, 20), rectangle(20, 10, 20, 20) }, 2.0) - 2.0 * 100.0) < 0.1);
    QCOMPARE(Dimension::computeCutoutsArea(square, { rectangle(10, 10, 20, 20) }, 1.0), 400.0);

    // Both lobes of an area crossing itself are measured
    const std::vector<QPointF> bowTie = { QPointF(0, 0), QPointF(100, 100), QPointF(100, 0), QPointF(0, 100), QPointF(0, 0) };
    QVERIFY(qAbs(Dimension::computeMeasuredValue(Dimension::Area, bowTie, 1.0) - 5000.0) < 1e-2);
}

void LengthEntryTest::exportedMeasurementValue()
{
    const QLocale english(QLocale::English, QLocale::UnitedStates);
    double value = 0.0;
    QString unit;

    QVERIFY(Dimension::splitMeasurementText("A = 10,837.38 sq ft, P = 44'-0\"", english, value, unit));
    QCOMPARE(value, 10837.38);
    QCOMPARE(unit, QString("sq ft"));
    QVERIFY(Dimension::splitMeasurementText("L = 12'-6 1/2\"", english, value, unit));
    QVERIFY(qAbs(value - (12.0 + 6.5 / 12.0)) < 1e-9);
    QCOMPARE(unit, QString("ft"));
    QVERIFY(!Dimension::splitMeasurementText("Trench", english, value, unit));

    // Thousands separated by a space of the locale are not the end of the number
    const QLocale french(QLocale::French, QLocale::France);
    const QString frenchNumber = french.toString(10837.38, 'f', 2);
    QVERIFY(Dimension::splitMeasurementText(QString("L = %1 m").arg(frenchNumber), french, value, unit));
    QCOMPARE(value, 10837.38);
    QCOMPARE(unit, QString("m"));

    // A line 120 points long at the scale 1 point = 1 ft
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 72 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("U");
    factory << QString("ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << PDFReal(1.0);
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    const PDFObject measureObject = factory.takeObject();

    auto getValue = [&](const QString& contents, const PDFObject& measure)
    {
        PDFDocumentBuilder builder;
        const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
        const PDFObjectReference line = builder.createAnnotationLine(page, QRectF(), QPointF(100, 100), QPointF(220, 100), 1.0, Qt::black, Qt::black,
                                                                     "Title", "Length", contents, AnnotationLineEnding::None, AnnotationLineEnding::None);
        PDFObjectFactory updateFactory;
        updateFactory.beginDictionary();
        updateFactory.beginDictionaryItem("IT");
        updateFactory << WrapName("LineDimension");
        updateFactory.endDictionaryItem();
        updateFactory.endDictionary();
        builder.mergeTo(line, updateFactory.takeObject());
        const PDFDocument document = builder.build();
        const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), line);
        value = 0.0;
        unit.clear();
        return Dimension::getMeasurementValue(annotation.data(), PDFMeasure::parse(&document.getStorage(), measure), false, english, value, unit);
    };

    // The number of the text is the measured value
    QVERIFY(getValue("L = 120.00 ft", measureObject));
    QCOMPARE(value, 120.0);
    QCOMPARE(unit, QString("ft"));

    // The first number of an edited text is not the value (it was exported before), nor a text without numbers
    for (const QString& text : { QString("2 in conduit, 120 ft"), QString("Trench"), QString() })
    {
        QVERIFY(getValue(text, measureObject));
        QVERIFY2(qAbs(value - 120.0) < 1e-9, qPrintable(text));
        QCOMPARE(unit, QString("ft"));
    }

    // Without a scale only the text is known
    QVERIFY(getValue("L = 50.00 ft", PDFObject()));
    QCOMPARE(value, 50.0);
    QVERIFY(!getValue("Trench", PDFObject()));
}

#include "tst_lengthentrytest.moc"
