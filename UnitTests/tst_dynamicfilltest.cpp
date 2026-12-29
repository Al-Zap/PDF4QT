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
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfdocumentreader.h"
#include "pdfoptionalcontent.h"
#include "pdfrenderer.h"

#include <QtTest>
#include <QPainterPath>
#include <QPen>
#include <QPainter>
#include <QImage>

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
    void test_parking_islands_of_large_lot();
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
    void test_net_area_of_cutouts();
    void test_performance_dense_sheet();
    void realDocument();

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

void DynamicFillTest::test_parking_islands_of_large_lot()
{
    // A lot of 864 x 174 ft at 1 in = 30 ft with islands of 9 x 18 ft and 9 x 36 ft
    // and a pole symbol. The islands are 0.1 % and 0.2 % of the lot.
    const pdf::PDFReal unit = 72.0 / 30.0;
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 2600, 800));
    addRectangle(fill, QRectF(100, 100, 864 * unit, 174 * unit), true);
    addRectangle(fill, QRectF(400, 200, 9 * unit, 18 * unit), false);
    addRectangle(fill, QRectF(900, 200, 9 * unit, 36 * unit), true);
    QPainterPath symbol;
    symbol.addEllipse(QPointF(1500, 300), 4, 4);
    fill.addPath(symbol, QTransform());

    const pdf::PDFReal lotArea = 864 * 174 * unit * unit;
    const pdf::PDFReal islandsArea = (9 * 18 + 9 * 36) * unit * unit;
    const pdf::PDFReal symbolArea = M_PI * 16.0;

    // The default settings fill over the islands smaller than a ratio of the area:
    // the result says how many and how large they are
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(150, 150), pdf::PDFDynamicFill::Settings());
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(result.region.getHoleCount(), size_t(0));
    QCOMPARE(result.ignoredIslandCount, size_t(3));
    QVERIFY2(qAbs(result.ignoredIslandArea - (islandsArea + symbolArea)) < 1.0, qPrintable(QString::number(result.ignoredIslandArea)));
    QVERIFY(qAbs(result.region.getArea() - lotArea) < 0.01);

    // The tool cuts the islands out by their size on the ground (25 sq ft): both
    // islands are cutouts, only the pole symbol stays in the area
    QCOMPARE(pdf::PDFDynamicFill::getMinimalHoleArea(360.0), 144.0);
    pdf::PDFDynamicFill::Settings settings;
    settings.minimalHoleArea = pdf::PDFDynamicFill::getMinimalHoleArea(360.0);
    settings.minimalHoleAreaRatio = 0.0;
    result = fill.findRegion(QPointF(150, 150), settings);
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(result.region.getHoleCount(), size_t(2));
    QCOMPARE(result.ignoredIslandCount, size_t(1));
    QVERIFY2(qAbs(result.ignoredIslandArea - symbolArea) < 1.0, qPrintable(QString::number(result.ignoredIslandArea)));
    QVERIFY2(qAbs(result.region.getArea() - (lotArea - islandsArea)) < 0.01, qPrintable(QString::number(result.region.getArea())));

    // The size of the smallest island follows the scale between 40 and 300 square units
    QCOMPARE(pdf::PDFDynamicFill::getMinimalHoleArea(1200.0), 40.0);    // 1 in = 100 ft
    QCOMPARE(pdf::PDFDynamicFill::getMinimalHoleArea(240.0), 300.0);    // 1 in = 20 ft
    QCOMPARE(pdf::PDFDynamicFill::getMinimalHoleArea(96.0), 300.0);     // 1/8 in = 1 ft
    QCOMPARE(pdf::PDFDynamicFill::getMinimalHoleArea(0.0), 300.0);      // no scale
    QVERIFY(qAbs(pdf::PDFDynamicFill::getMinimalHoleArea(480.0) - 81.0) < 1e-9);    // 1 in = 40 ft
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
    QVERIFY2(qAbs(result.region.getOuterPerimeter() - 2.0 * M_PI * 100.0) < 0.5, qPrintable(QString::number(result.region.getOuterPerimeter())));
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

void DynamicFillTest::test_net_area_of_cutouts()
{
    using Region = pdf::PDFDynamicFillRegion;
    auto rectangle = [](pdf::PDFReal x, pdf::PDFReal y, pdf::PDFReal width, pdf::PDFReal height) { return QPolygonF(QRectF(x, y, width, height)); };
    auto near = [](pdf::PDFReal value, pdf::PDFReal expected, pdf::PDFReal tolerance) { return std::abs(value - expected) <= tolerance; };
    auto cutoutArea = [](const std::vector<QPolygonF>& cutouts)
    {
        pdf::PDFReal area = 0.0;
        for (const QPolygonF& cutout : cutouts)
        {
            area += std::abs(Region::getSignedArea(cutout));
        }
        return area;
    };
    const QPolygonF outline = rectangle(0, 0, 100, 100);

    // Separate cutouts inside of the outline: the plain sums are right, nothing is changed
    std::vector<QPolygonF> cutouts = { rectangle(10, 10, 20.123, 20), rectangle(50, 50, 10, 10.456) };
    Region::Correction correction = Region::getCorrection(outline, cutouts);
    QCOMPARE(correction.area, 0.0);
    QCOMPARE(correction.perimeter, 0.0);
    QCOMPARE(Region::getNetCutouts(outline, cutouts), cutouts);
    QCOMPARE(Region::getCorrection(outline, { }).area, 0.0);
    QCOMPARE(Region::getCorrection(QPolygonF(), cutouts).area, 0.0);

    // Two overlapping cutouts 20 x 20 with the common part 10 x 20: 600 instead of 800
    cutouts = { rectangle(10, 10, 20, 20), rectangle(20, 10, 20, 20) };
    correction = Region::getCorrection(outline, cutouts);
    QVERIFY(near(correction.area, 200.0, 1e-3));
    QVERIFY(near(correction.perimeter, 100.0 - 160.0, 0.05));
    std::vector<QPolygonF> netCutouts = Region::getNetCutouts(outline, cutouts);
    QCOMPARE(netCutouts.size(), size_t(1));
    QVERIFY(near(cutoutArea(netCutouts), 600.0, 1e-3));
    QCOMPARE(Region::getCorrection(outline, netCutouts).area, 0.0);

    // A cutout inside of another one, also drawn in the other direction
    QPolygonF reversed = rectangle(15, 15, 5, 5);
    std::reverse(reversed.begin(), reversed.end());
    correction = Region::getCorrection(outline, { rectangle(10, 10, 20, 20), reversed });
    QVERIFY(near(correction.area, 25.0, 1e-3));
    QVERIFY(near(correction.perimeter, -20.0, 0.05));

    // A cutout over the edge of the outline: only the part inside is subtracted
    cutouts = { rectangle(90, 40, 20, 20) };
    correction = Region::getCorrection(outline, cutouts);
    QVERIFY(near(correction.area, 200.0, 1e-3));
    QVERIFY(near(correction.perimeter, 420.0 - 480.0, 0.05));
    netCutouts = Region::getNetCutouts(outline, cutouts);
    QCOMPARE(netCutouts.size(), size_t(1));
    QVERIFY(near(cutoutArea(netCutouts), 200.0, 1e-3));

    // A cutout with an edge on the outline has the right area, the common edge is no perimeter
    correction = Region::getCorrection(outline, { rectangle(80, 40, 20, 20) });
    QCOMPARE(correction.area, 0.0);
    QVERIFY(near(correction.perimeter, 440.0 - 480.0, 0.05));

    // Cutouts outside of the outline (one touches it) do not change the area
    cutouts = { rectangle(200, 0, 10, 10), rectangle(100, 40, 10, 10) };
    QVERIFY(near(Region::getCorrection(outline, cutouts).area, 200.0, 1e-3));
    QVERIFY(Region::getNetCutouts(outline, cutouts).empty());

    // Four cutouts around an island of the area, the island is measured
    cutouts = { rectangle(10, 10, 30, 10), rectangle(10, 30, 30, 10), rectangle(10, 10, 10, 30), rectangle(30, 10, 10, 30) };
    QVERIFY(near(Region::getCorrection(outline, cutouts).area, 1200.0 - 800.0, 1e-3));
    QCOMPARE(Region::getNetCutouts(outline, cutouts).size(), size_t(4));

    // An outline crossing itself (bow tie): both lobes are measured, the plain formula gives zero
    const QPolygonF bowTie({ QPointF(0, 0), QPointF(100, 100), QPointF(100, 0), QPointF(0, 100) });
    QVERIFY(near(Region::getSignedArea(bowTie), 0.0, 1e-9));
    QVERIFY(near(Region::getCorrection(bowTie, { }).area, 5000.0, 1e-2));
    QCOMPARE(Region::getCorrection(bowTie, { }).perimeter, 0.0);
}

void DynamicFillTest::test_performance_dense_sheet()
{
    // ARCH D sheet with a large lot full of short lines (symbols, labels drawn by
    // lines) and a field of hatch lines near each other, which form one island
    pdf::PDFDynamicFill fill = createFill(QRectF(0, 0, 2592, 1728));
    addRectangle(fill, QRectF(100, 100, 2000, 1400), true);

    for (int i = 0; i < 60000; ++i)
    {
        const qreal x = 120 + (i % 300) * 6.0;
        const qreal y = 120 + (i / 300) * 6.0;
        addLine(fill, QPointF(x, y), QPointF(x + 1.0, y + 0.5));
    }

    for (int i = 0; i < 10000; ++i)
    {
        const qreal x = 1950 + (i % 50) * 2.0;
        const qreal y = 1250 + (i / 50) * 1.0;
        addLine(fill, QPointF(x, y), QPointF(x + 1.0, y));
    }

    QElapsedTimer timer;
    timer.start();
    pdf::PDFDynamicFill::Result result = fill.findRegion(QPointF(2080, 1490), pdf::PDFDynamicFill::Settings());
    const qint64 elapsed = timer.elapsed();
    qInfo() << "Dense sheet:" << elapsed << "ms," << result.polylineCount << "polylines";

    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
    QCOMPARE(result.region.getHoleCount(), size_t(1));

    // The hatched field is a cutout of the size of the field
    const pdf::PDFReal holeArea = qAbs(pdf::PDFDynamicFillRegion::getSignedArea(result.region.getParts().front().holes.front()));
    QVERIFY2(qAbs(holeArea - 99.0 * 199.0) < 300.0, qPrintable(QString::number(holeArea)));
    QVERIFY2(qAbs(result.region.getArea() + holeArea - 2800000.0) < 1.0, qPrintable(QString::number(result.region.getArea())));
    QVERIFY2(elapsed < 20000, qPrintable(QString::number(elapsed)));

    // Second click uses the raster of the page created by the first one
    timer.restart();
    result = fill.findRegion(QPointF(150, 1490), pdf::PDFDynamicFill::Settings());
    qInfo() << "Second click:" << timer.elapsed() << "ms";
    QCOMPARE(result.status, pdf::PDFDynamicFill::Status::Found);
}

void DynamicFillTest::realDocument()
{
    // PDF4QT_DYNAMIC_FILL_TEST_FILE = file, PDF4QT_DYNAMIC_FILL_TEST_PAGE = page index,
    // PDF4QT_DYNAMIC_FILL_TEST_POINTS = "x,y;x,y" in the page coordinates (a grid
    // of points when not set), PDF4QT_DYNAMIC_FILL_TEST_IMAGE = image with the areas
    const QString fileName = qEnvironmentVariable("PDF4QT_DYNAMIC_FILL_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_DYNAMIC_FILL_TEST_FILE is not set");
    }

    pdf::PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const pdf::PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == pdf::PDFDocumentReader::Result::OK, qPrintable(fileName));
    const size_t pageIndex = size_t(qEnvironmentVariableIntValue("PDF4QT_DYNAMIC_FILL_TEST_PAGE"));
    const pdf::PDFPage* page = document.getCatalog()->getPage(pageIndex);
    QVERIFY(page);

    pdf::PDFFontCache fontCache(pdf::DEFAULT_FONT_CACHE_LIMIT, pdf::DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    pdf::PDFICCProfileCache iccProfileCache;
    pdf::PDFOptionalContentActivity optionalContentActivity(&document, pdf::OCUsage::View, nullptr);
    pdf::PDFModifiedDocument modifiedDocument(const_cast<pdf::PDFDocument*>(&document), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    pdf::PDFCMSPointer cms(new pdf::PDFCMSGeneric());
    pdf::PDFRenderer::Features features = pdf::PDFRenderer::getDefaultFeatures();
    features.setFlag(pdf::PDFRenderer::DisplayAnnotations, false);
    pdf::PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, features, pdf::PDFMeshQualitySettings());

    QElapsedTimer timer;
    timer.start();
    pdf::PDFPrecompiledPage compiledPage;
    renderer.compile(&compiledPage, pageIndex);
    const qint64 compileTime = timer.restart();
    const pdf::PDFDynamicFill fill = pdf::PDFDynamicFill::create(&compiledPage, page->getMediaBox());
    const qint64 createTime = timer.restart();
    qInfo().noquote() << QString("Page %1: compiled in %2 ms, %3 polylines in %4 ms").arg(pageIndex).arg(compileTime).arg(fill.getPolylineCount()).arg(createTime);

    std::vector<QPointF> points;
    const QString pointsText = qEnvironmentVariable("PDF4QT_DYNAMIC_FILL_TEST_POINTS");
    for (const QString& pointText : pointsText.split(';', Qt::SkipEmptyParts))
    {
        const QStringList coordinates = pointText.split(',');
        if (coordinates.size() == 2)
        {
            points.emplace_back(coordinates[0].toDouble(), coordinates[1].toDouble());
        }
    }

    const QRectF mediaBox = page->getMediaBox();
    if (points.empty())
    {
        for (int i = 1; i < 6; ++i)
        {
            for (int j = 1; j < 6; ++j)
            {
                points.emplace_back(mediaBox.left() + mediaBox.width() * i / 6.0, mediaBox.top() + mediaBox.height() * j / 6.0);
            }
        }
    }

    std::vector<pdf::PDFDynamicFillRegion> regions;
    for (const QPointF& point : points)
    {
        timer.restart();
        pdf::PDFDynamicFill::Result result = fill.findRegion(point, pdf::PDFDynamicFill::Settings());
        const qint64 time = timer.elapsed();

        size_t vertexCount = 0;
        for (const pdf::PDFDynamicFillRegion::Part& part : result.region.getParts())
        {
            vertexCount += part.outer.size();
            for (const QPolygonF& hole : part.holes)
            {
                vertexCount += hole.size();
            }
        }

        qInfo().noquote() << QString("(%1, %2): status %3, area %4 pt2, perimeter %5 pt, %6 holes, %7 vertices, window %8 pt, %9 polylines, %10 ms")
                             .arg(point.x(), 0, 'f', 1).arg(point.y(), 0, 'f', 1).arg(int(result.status)).arg(result.region.getArea(), 0, 'f', 1)
                             .arg(result.region.getOuterPerimeter(), 0, 'f', 1).arg(result.region.getHoleCount()).arg(vertexCount)
                             .arg(result.window.width(), 0, 'f', 0).arg(result.polylineCount).arg(time);
        regions.push_back(result.region);
    }

    const QString imageFileName = qEnvironmentVariable("PDF4QT_DYNAMIC_FILL_TEST_IMAGE");
    if (!imageFileName.isEmpty())
    {
        const qreal scale = 3000.0 / qMax(mediaBox.width(), mediaBox.height());
        QImage image(qCeil(mediaBox.width() * scale), qCeil(mediaBox.height() * scale), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QTransform matrix;
        matrix.translate(0, image.height());
        matrix.scale(scale, -scale);
        matrix.translate(-mediaBox.left(), -mediaBox.top());

        QPainter painter(&image);
        compiledPage.draw(&painter, mediaBox, matrix, features, 1.0);
        painter.setRenderHint(QPainter::Antialiasing);
        for (size_t i = 0; i < regions.size(); ++i)
        {
            QColor color = QColor::fromHsv(int(i * 47) % 360, 255, 220);
            painter.setPen(QPen(color, 2.0));
            color.setAlpha(80);
            painter.setBrush(color);
            painter.drawPath(matrix.map(regions[i].toPainterPath()));
            painter.setPen(Qt::red);
            painter.drawEllipse(matrix.map(points[i]), 5, 5);
        }
        painter.end();
        QVERIFY(image.save(imageFileName));
    }
}

QTEST_MAIN(DynamicFillTest)

#include "tst_dynamicfilltest.moc"
