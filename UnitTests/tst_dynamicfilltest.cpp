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

#include "pdfdynamicfill.h"
#include "pdfpainter.h"

#include <QtTest>
#include <QPainterPath>
#include <QPen>

#include <cmath>

class DynamicFillTest : public QObject
{
    Q_OBJECT

private slots:
    void test_rectangle_of_separate_lines();
    void test_strokes_of_one_path();
    void test_gap_closed_by_tolerance();
    void test_open_area_not_closed();
    void test_point_on_line();
    void test_no_geometry();
    void test_island_cut_out();
    void test_small_island_filled();
    void test_line_ending_inside_ignored();
    void test_window_grows();
    void test_circle_area();
    void test_boundary_closes_opening();
    void test_unite_adjacent_areas();
    void test_subtract_area();
    void test_unite_separate_areas();
    void test_compiled_page();
    void test_transformed_path();
    void test_click_inside_island();
    void test_acute_corner();
    void test_performance_dense_sheet();

private:
    static pdf::PDFDynamicFill createFill(QRectF pageBounds);
    static void addRectangle(pdf::PDFDynamicFill& fill, QRectF rect, bool asSeparateLines);
    static void addLine(pdf::PDFDynamicFill& fill, QPointF p1, QPointF p2);
};

pdf::PDFDynamicFill DynamicFillTest::createFill(QRectF pageBounds)
{
    pdf::PDFDynamicFill fill;
    fill.setPageBounds(pageBounds);
    return fill;
}

void DynamicFillTest::addLine(pdf::PDFDynamicFill& fill, QPointF p1, QPointF p2)
{
    QPolygonF polyline;
    polyline << p1 << p2;
    fill.addPolyline(polyline);
}

void DynamicFillTest::addRectangle(pdf::PDFDynamicFill& fill, QRectF rect, bool asSeparateLines)
{
    if (asSeparateLines)
    {
        addLine(fill, rect.topLeft(), rect.topRight());
        addLine(fill, rect.topRight(), rect.bottomRight());
        addLine(fill, rect.bottomRight(), rect.bottomLeft());
        addLine(fill, rect.bottomLeft(), rect.topLeft());
    }
    else
    {
        QPainterPath path;
        path.addRect(rect);
        fill.addPath(path, QTransform());
    }
}

void DynamicFillTest::test_rectangle_of_separate_lines()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addRectangle(fill, QRectF(100, 100, 200, 50), true);

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 120), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(result.region.getParts().size(), size_t(1));
    QVERIFY(qAbs(result.region.getArea() - 10000.0) < 0.01);
    QVERIFY(qAbs(result.region.getOuterPerimeter() - 500.0) < 0.01);
    QCOMPARE(result.region.getHoleCount(), size_t(0));
    QCOMPARE(result.region.getParts().front().outer.size(), qsizetype(4));
    QVERIFY(pdf::PDFDynamicFillRegion::getSignedArea(result.region.getParts().front().outer) > 0.0);
    QVERIFY(result.region.contains(QPointF(299, 149)));
    QVERIFY(!result.region.contains(QPointF(301, 149)));
}

void DynamicFillTest::test_strokes_of_one_path()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addRectangle(fill, QRectF(100, 100, 200, 50), false);

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 120), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(result.region.getArea() - 10000.0) < 0.01);
}

void DynamicFillTest::test_gap_closed_by_tolerance()
{
    // The top line ends 1.5 pt before the corner, the right line overshoots the bottom
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addLine(fill, QPointF(100, 100), QPointF(298.5, 100));
    addLine(fill, QPointF(300, 100), QPointF(300, 153));
    addLine(fill, QPointF(300, 150), QPointF(100, 150));
    addLine(fill, QPointF(100, 150), QPointF(100, 100));

    pdf::PDFDynamicFill::Settings settings;
    settings.gapTolerance = 2.0;
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 120), settings);
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY2(qAbs(result.region.getArea() - 10000.0) < 2.0, qPrintable(QString::number(result.region.getArea())));

    settings.gapTolerance = 1.0;
    result = fill.findRegion(QPointF(150, 120), settings);
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::NotClosed);
}

void DynamicFillTest::test_open_area_not_closed()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addLine(fill, QPointF(100, 100), QPointF(300, 100));
    addLine(fill, QPointF(300, 100), QPointF(300, 150));
    addLine(fill, QPointF(300, 150), QPointF(100, 150));

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 120), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::NotClosed);
    QVERIFY(result.region.isEmpty());
}

void DynamicFillTest::test_point_on_line()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addRectangle(fill, QRectF(100, 100, 200, 50), true);

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 100.5), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::PointOnLine);

    result = fill.findRegion(QPointF(700, 100), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Invalid);
}

void DynamicFillTest::test_no_geometry()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 120), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::NoGeometry);
}

void DynamicFillTest::test_island_cut_out()
{
    // Parking lot with a building inside
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 1000, 800));
    addRectangle(fill, QRectF(100, 100, 600, 400), true);
    addRectangle(fill, QRectF(300, 200, 100, 80), false);

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 150), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(result.region.getParts().size(), size_t(1));
    QCOMPARE(result.region.getHoleCount(), size_t(1));
    QVERIFY(qAbs(result.region.getArea() - (240000.0 - 8000.0)) < 0.01);
    QVERIFY(qAbs(result.region.getHolesPerimeter() - 360.0) < 0.01);
    QVERIFY(pdf::PDFDynamicFillRegion::getSignedArea(result.region.getParts().front().holes.front()) < 0.0);
    QVERIFY(!result.region.contains(QPointF(350, 250)));
}

void DynamicFillTest::test_small_island_filled()
{
    // A light pole symbol (circle of 4 pt radius) and a label drawn by lines are not cut out
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 1000, 800));
    addRectangle(fill, QRectF(100, 100, 600, 400), true);

    QPainterPath symbol;
    symbol.addEllipse(QPointF(400, 300), 4, 4);
    fill.addPath(symbol, QTransform());
    addLine(fill, QPointF(450, 300), QPointF(460, 310));
    addLine(fill, QPointF(460, 310), QPointF(470, 300));

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 150), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(result.region.getHoleCount(), size_t(0));
    QVERIFY(qAbs(result.region.getArea() - 240000.0) < 0.01);

    // With no limit the symbol becomes a cutout of its exact size
    pdf::PDFDynamicFill::Settings settings;
    settings.minimalHoleArea = 0.0;
    settings.minimalHoleAreaRatio = 0.0;
    result = fill.findRegion(QPointF(150, 150), settings);
    QCOMPARE(result.region.getHoleCount(), size_t(1));
    QVERIFY2(qAbs(result.region.getArea() - (240000.0 - M_PI * 16.0)) < 1.0, qPrintable(QString::number(result.region.getArea())));
}

void DynamicFillTest::test_line_ending_inside_ignored()
{
    // Parking stall lines from the curb into the lot do not reduce the area
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 1000, 800));
    addRectangle(fill, QRectF(100, 100, 600, 400), true);
    for (int i = 0; i < 20; ++i)
    {
        addLine(fill, QPointF(120 + i * 25, 100), QPointF(120 + i * 25, 160));
    }

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(400, 300), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY2(qAbs(result.region.getArea() - 240000.0) < 0.5, qPrintable(QString::number(result.region.getArea())));
    QCOMPARE(result.region.getHoleCount(), size_t(0));
}

void DynamicFillTest::test_window_grows()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 3600, 2400));
    addRectangle(fill, QRectF(50, 50, 3400, 2200), true);
    addRectangle(fill, QRectF(3300, 2100, 20, 20), true);

    pdf::PDFDynamicFill::Settings settings;
    settings.initialWindowSize = 100.0;
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(200, 200), settings);
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(result.region.getArea() - 3400.0 * 2200.0) < 0.1);
    QVERIFY(result.window.width() > 3000.0);
}

void DynamicFillTest::test_circle_area()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    QPainterPath circle;
    circle.addEllipse(QPointF(300, 200), 100, 100);
    fill.addPath(circle, QTransform());

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(300, 200), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    const double expected = M_PI * 100.0 * 100.0;
    QVERIFY2(qAbs(result.region.getArea() - expected) / expected < 0.001, qPrintable(QString::number(result.region.getArea())));
    QVERIFY(qAbs(result.region.getOuterPerimeter() - 2.0 * M_PI * 100.0) < 0.5);
}

void DynamicFillTest::test_boundary_closes_opening()
{
    // Lot open to the street on the right side
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addLine(fill, QPointF(100, 100), QPointF(300, 100));
    addLine(fill, QPointF(100, 150), QPointF(300, 150));
    addLine(fill, QPointF(100, 100), QPointF(100, 150));

    QCOMPARE(fill.findRegion(QPointF(150, 120), pdf::PDFDynamicFill::Settings()).status, pdf::PDFDynamicFill::Status::NotClosed);

    QPolygonF boundary;
    boundary << QPointF(250, 100) << QPointF(250, 150);
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 120), pdf::PDFDynamicFill::Settings(), { boundary });
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(result.region.getArea() - 7500.0) < 0.01);
}

void DynamicFillTest::test_unite_adjacent_areas()
{
    // Two rooms separated by a wall line
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addRectangle(fill, QRectF(100, 100, 200, 100), true);
    addLine(fill, QPointF(200, 100), QPointF(200, 200));

    pdf::PDFDynamicFill::Result left = fill.findRegion(QPointF(150, 150), pdf::PDFDynamicFill::Settings());
    pdf::PDFDynamicFill::Result right = fill.findRegion(QPointF(250, 150), pdf::PDFDynamicFill::Settings());
    QCOMPARE(left.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(right.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(left.region.getArea() - 10000.0) < 0.01);

    pdf::PDFDynamicFillRegion united = pdf::PDFDynamicFillRegion::unite(left.region, right.region);
    QCOMPARE(united.getParts().size(), size_t(1));
    QCOMPARE(united.getHoleCount(), size_t(0));
    QVERIFY2(qAbs(united.getArea() - 20000.0) < 0.01, qPrintable(QString::number(united.getArea())));
    QVERIFY2(qAbs(united.getOuterPerimeter() - 600.0) < 0.1, qPrintable(QString::number(united.getOuterPerimeter())));

    // Uniting with itself changes nothing
    pdf::PDFDynamicFillRegion same = pdf::PDFDynamicFillRegion::unite(united, left.region);
    QVERIFY(qAbs(same.getArea() - 20000.0) < 0.01);
}

void DynamicFillTest::test_subtract_area()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addRectangle(fill, QRectF(100, 100, 200, 100), true);
    addLine(fill, QPointF(200, 100), QPointF(200, 200));

    pdf::PDFDynamicFill::Result left = fill.findRegion(QPointF(150, 150), pdf::PDFDynamicFill::Settings());
    pdf::PDFDynamicFill::Result right = fill.findRegion(QPointF(250, 150), pdf::PDFDynamicFill::Settings());
    pdf::PDFDynamicFillRegion united = pdf::PDFDynamicFillRegion::unite(left.region, right.region);

    pdf::PDFDynamicFillRegion difference = pdf::PDFDynamicFillRegion::subtract(united, right.region);
    QCOMPARE(difference.getParts().size(), size_t(1));
    QVERIFY2(qAbs(difference.getArea() - 10000.0) < 0.1, qPrintable(QString::number(difference.getArea())));

    pdf::PDFDynamicFillRegion empty = pdf::PDFDynamicFillRegion::subtract(left.region, left.region);
    QVERIFY(empty.isEmpty());
}

void DynamicFillTest::test_unite_separate_areas()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addRectangle(fill, QRectF(100, 100, 50, 50), true);
    addRectangle(fill, QRectF(300, 100, 100, 50), true);

    pdf::PDFDynamicFillRegion united = pdf::PDFDynamicFillRegion::unite(fill.findRegion(QPointF(120, 120), pdf::PDFDynamicFill::Settings()).region,
                                                                        fill.findRegion(QPointF(350, 120), pdf::PDFDynamicFill::Settings()).region);
    QCOMPARE(united.getParts().size(), size_t(2));
    QVERIFY(qAbs(united.getArea() - 7500.0) < 0.01);
    QVERIFY(qAbs(united.getOuterPerimeter() - 500.0) < 0.1);
    QVERIFY(united.getBoundingRect().contains(QRectF(100, 100, 300, 50).adjusted(1, 1, -1, -1)));
}

void DynamicFillTest::test_compiled_page()
{
    pdf::PDFPrecompiledPage page;
    QPainterPath outline;
    outline.addRect(QRectF(100, 100, 200, 100));
    page.addPath(QPen(Qt::black, 2.0), QBrush(Qt::NoBrush), outline, false);

    // Text is not a line of the drawing
    QPainterPath text;
    text.addRect(QRectF(150, 140, 40, 20));
    page.addPath(QPen(Qt::NoPen), QBrush(Qt::black), text, true);

    pdf::PDFDynamicFill fill = pdf::PDFDynamicFill::create(&page, QRectF(0, 0, 600, 400));
    QCOMPARE(fill.getPolylineCount(), size_t(1));

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(170, 150), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(result.region.getArea() - 20000.0) < 0.01);
}

void DynamicFillTest::test_transformed_path()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    QPainterPath path;
    path.addRect(QRectF(0, 0, 10, 5));
    QTransform matrix;
    matrix.translate(100, 100);
    matrix.rotate(30);
    matrix.scale(10, 10);
    fill.addPath(path, matrix);

    pdf::PDFDynamicFill::Result result = fill.findRegion(matrix.map(QPointF(5, 2.5)), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY2(qAbs(result.region.getArea() - 5000.0) < 0.1, qPrintable(QString::number(result.region.getArea())));
}

void DynamicFillTest::test_click_inside_island()
{
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 1000, 800));
    addRectangle(fill, QRectF(100, 100, 600, 400), true);
    addRectangle(fill, QRectF(300, 200, 100, 80), false);

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(350, 240), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(result.region.getArea() - 8000.0) < 0.01);
}

void DynamicFillTest::test_acute_corner()
{
    // Triangle with an angle of about 11 degrees
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 600, 400));
    addLine(fill, QPointF(100, 100), QPointF(500, 100));
    addLine(fill, QPointF(500, 100), QPointF(500, 180));
    addLine(fill, QPointF(500, 180), QPointF(100, 100));

    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(400, 120), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY2(qAbs(result.region.getArea() - 16000.0) < 1.0, qPrintable(QString::number(result.region.getArea())));
}

void DynamicFillTest::test_performance_dense_sheet()
{
    // ARCH D sheet with 200 000 short lines (hatches, text drawn by lines) and a large lot
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 2592, 1728));
    addRectangle(fill, QRectF(100, 100, 2000, 1400), true);

    for (int i = 0; i < 200000; ++i)
    {
        const qreal x = 120 + (i % 500) * 3.9;
        const qreal y = 120 + (i / 500) * 3.4;
        addLine(fill, QPointF(x, y), QPointF(x + 1.0, y + 0.5));
    }

    QElapsedTimer timer;
    timer.start();
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(2050, 1450), pdf::PDFDynamicFill::Settings());
    const qint64 elapsed = timer.elapsed();
    qInfo() << "Dense sheet:" << elapsed << "ms," << result.polylineCount << "polylines";

    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QVERIFY(qAbs(result.region.getArea() - 2800000.0) < 1.0);
    QVERIFY2(elapsed < 20000, qPrintable(QString::number(elapsed)));
}

QTEST_GUILESS_MAIN(DynamicFillTest)

#include "tst_dynamicfilltest.moc"
