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

#include "drawinglinetool.h"
#include "markupshapecontroller.h"

#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfconstants.h"
#include "pdffont.h"
#include "pdfoptionalcontent.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfmarkupshapes.h"
#include "pdfmeasure.h"
#include "pdfprogress.h"
#include "pdfsnapper.h"
#include "pdftakeoffitems.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QSignalSpy>
#include <QTimer>

#include <cmath>
#include <numbers>

using namespace pdf;
using namespace pdfplugin;

class MarkupShapesTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void offsetPolylineStraight();
    void offsetPolylineCorners();
    void offsetPolygon();
    void roundCornersGeometry();
    void shapesAndTargets();
    void convertPolylineToArea();
    void convertLineToLengthMeasurement();
    void convertPolylineToLengthMeasurement();
    void convertCloudToRectangle();
    void convertMeasurementToPlainMarkup();
    void offsetCopies();
    void roundCornersOfMarkups();
    void writtenAndRead();
    void offsetOfAreaWithCutouts();
    void conversionRemovesForeignTakeoffItem();
    void traceLine();

    void controllerOffset();
    void controllerContextMenu();
    void controllerDialogs();
    void drawingLineTool();
    void realDocument();

private:
    QString m_organizationName;
};

/// Helpers of the test
class MarkupShapesTestHelper
{
public:
    MarkupShapesTestHelper() = delete;

    static bool isNear(const QPointF& a, const QPointF& b, PDFReal tolerance = 1e-6)
    {
        return QLineF(a, b).length() <= tolerance;
    }

    static PDFReal polygonArea(const std::vector<QPointF>& points)
    {
        PDFReal area = 0.0;
        for (size_t i = 0; i < points.size(); ++i)
        {
            const QPointF& a = points[i];
            const QPointF& b = points[(i + 1) % points.size()];
            area += a.x() * b.y() - b.x() * a.y();
        }
        return std::abs(area) * 0.5;
    }

    static std::vector<QPointF> toVector(const QPolygonF& polygon)
    {
        return std::vector<QPointF>(polygon.cbegin(), polygon.cend());
    }

    static PDFObject name(const char* value)
    {
        PDFObjectFactory factory;
        factory << WrapName(value);
        return factory.takeObject();
    }

    /// Measure dictionary, one point of the page is one foot
    static PDFObject measure()
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Measure");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Subtype");
        factory << WrapName("RL");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("R");
        factory << QString("1 pt = 1 ft");
        factory.endDictionaryItem();
        for (const char* key : { "X", "D", "A" })
        {
            factory.beginDictionaryItem(key);
            factory.beginArray();
            factory.beginDictionary();
            factory.beginDictionaryItem("Type");
            factory << WrapName("NumberFormat");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("U");
            factory << QString(key[0] == 'A' ? "sq ft" : "ft");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("C");
            factory << 1.0;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endArray();
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        return factory.takeObject();
    }

    static PDFMarkupShapes::Measurement measurement(PDFMarkupShapes::Target target, const std::vector<QPointF>& points)
    {
        PDFMarkupShapes::Measurement result;
        result.measure = measure();
        if (target == PDFMarkupShapes::Target::AreaMeasurement)
        {
            result.contents = QString("%1 sq ft").arg(polygonArea(points), 0, 'f', 2);
            result.subject = "Area";
        }
        else
        {
            PDFReal length = 0.0;
            for (size_t i = 1; i < points.size(); ++i)
            {
                length += QLineF(points[i - 1], points[i]).length();
            }
            result.contents = QString("%1 ft").arg(length, 0, 'f', 2);
            result.subject = "Length";
        }
        return result;
    }

    static const PDFDictionary* dictionary(const PDFDocument* document, PDFObjectReference reference)
    {
        return document->getDictionaryFromObject(document->getObjectByReference(reference));
    }

    static QByteArray subtype(const PDFDocument* document, PDFObjectReference reference)
    {
        PDFDocumentDataLoaderDecorator loader(document);
        return loader.readNameFromDictionary(dictionary(document, reference), "Subtype");
    }

    static QString text(const PDFDocument* document, PDFObjectReference reference, const char* key)
    {
        PDFDocumentDataLoaderDecorator loader(document);
        return loader.readTextStringFromDictionary(dictionary(document, reference), key, QString());
    }

    static std::vector<PDFObjectReference> pageAnnotations(const PDFDocument* document, size_t pageIndex = 0)
    {
        PDFDocumentDataLoaderDecorator loader(document);
        const PDFPage* page = document->getCatalog()->getPage(pageIndex);
        const PDFDictionary* pageDictionary = document->getDictionaryFromObject(document->getObjectByReference(page->getPageReference()));
        return loader.readReferenceArrayFromDictionary(pageDictionary, "Annots");
    }

    /// Sheet with styled markups: a layer, a popup and a comment
    struct Sheet
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference layer;
        PDFObjectReference line;
        PDFObjectReference polyline;
        PDFObjectReference polygon;
        PDFObjectReference cloud;
        PDFObjectReference square;
        PDFObjectReference cloudSquare;
    };

    static Sheet createSheet()
    {
        Sheet sheet;
        PDFDocumentBuilder builder;
        sheet.page = builder.appendPage(QRectF(0, 0, 800, 800));

        PDFObjectFactory layerFactory;
        layerFactory.beginDictionary();
        layerFactory.beginDictionaryItem("Type");
        layerFactory << WrapName("OCG");
        layerFactory.endDictionaryItem();
        layerFactory.beginDictionaryItem("Name");
        layerFactory << QString("Takeoff");
        layerFactory.endDictionaryItem();
        layerFactory.endDictionary();
        sheet.layer = builder.addObject(layerFactory.takeObject());

        const QColor color(10, 120, 200);
        sheet.line = builder.createAnnotationLine(sheet.page, QRectF(100, 700, 200, 0), QPointF(100, 700), QPointF(300, 700), 2.0, QColor(), color,
                                                  "Estimator", "", "", AnnotationLineEnding::None, AnnotationLineEnding::OpenArrow);

        QPolygonF polyline;
        polyline << QPointF(100, 500) << QPointF(300, 500) << QPointF(300, 600);
        sheet.polyline = builder.createAnnotationPolyline(sheet.page, polyline, 3.0, QColor(), color, "Estimator", "Trench", "Run A",
                                                          AnnotationLineEnding::None, AnnotationLineEnding::None);

        QPolygonF polygon;
        polygon << QPointF(400, 400) << QPointF(600, 400) << QPointF(600, 600) << QPointF(400, 600);
        sheet.polygon = builder.createAnnotationPolygon(sheet.page, polygon, 2.0, Qt::yellow, color, "Estimator", "", "");

        QPolygonF cloud;
        cloud << QPointF(100, 100) << QPointF(250, 120) << QPointF(230, 300) << QPointF(90, 260);
        sheet.cloud = builder.createAnnotationPolygon(sheet.page, cloud, 1.0, QColor(), Qt::red, "Reviewer", "", "Check this");

        sheet.square = builder.createAnnotationSquare(sheet.page, QRectF(500, 100, 100, 50), 2.0, QColor(), color, "Estimator", "", "");
        sheet.cloudSquare = builder.createAnnotationSquare(sheet.page, QRectF(650, 100, 100, 80), 1.0, QColor(), Qt::red, "Reviewer", "", "");

        // Layer, dash pattern, opacity on the markups; clouds by the border effect
        for (PDFObjectReference annotation : { sheet.line, sheet.polyline, sheet.polygon, sheet.square })
        {
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("OC");
            factory << sheet.layer;
            factory.endDictionaryItem();
            factory.beginDictionaryItem("CA");
            factory << 0.8;
            factory.endDictionaryItem();
            factory.endDictionary();
            builder.mergeTo(annotation, factory.takeObject());
        }

        for (PDFObjectReference annotation : { sheet.cloud, sheet.cloudSquare })
        {
            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem("BE");
            factory.beginDictionary();
            factory.beginDictionaryItem("S");
            factory << WrapName("C");
            factory.endDictionaryItem();
            factory.beginDictionaryItem("I");
            factory << 1.0;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endDictionaryItem();
            factory.endDictionary();
            builder.mergeTo(annotation, factory.takeObject());
            builder.updateAnnotationAppearanceStreams(annotation);
        }

        builder.createAnnotationPopup(sheet.page, sheet.polyline, QRectF(320, 500, 150, 80), false);
        sheet.document = builder.build();
        return sheet;
    }
};

void MarkupShapesTest::initTestCase()
{
    // The remembered settings of the dialogs must not touch the settings of the user
    m_organizationName = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName("MelkaJ-MarkupShapesTest");
}

void MarkupShapesTest::cleanupTestCase()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.clear();
    QCoreApplication::setOrganizationName(m_organizationName);
}

void MarkupShapesTest::offsetPolylineStraight()
{
    using Helper = MarkupShapesTestHelper;

    QPolygonF line;
    line << QPointF(0, 0) << QPointF(100, 0);

    // Left of the drawing direction is up (the y axis of the page points up)
    const QPolygonF left = PDFMarkupShapes::offsetPolyline(line, 10.0);
    QCOMPARE(left.size(), 2);
    QVERIFY(Helper::isNear(left[0], QPointF(0, 10)));
    QVERIFY(Helper::isNear(left[1], QPointF(100, 10)));

    const QPolygonF right = PDFMarkupShapes::offsetPolyline(line, -10.0);
    QVERIFY(Helper::isNear(right[0], QPointF(0, -10)));
    QVERIFY(Helper::isNear(right[1], QPointF(100, -10)));

    // Collinear points and repeated points do not change the line
    QPolygonF collinear;
    collinear << QPointF(0, 0) << QPointF(50, 0) << QPointF(50, 0) << QPointF(100, 0);
    const QPolygonF collinearOffset = PDFMarkupShapes::offsetPolyline(collinear, 5.0);
    QCOMPARE(collinearOffset.size(), 3);
    for (const QPointF& point : collinearOffset)
    {
        QCOMPARE(point.y(), 5.0);
    }

    // Degenerated lines
    QVERIFY(PDFMarkupShapes::offsetPolyline(QPolygonF(), 5.0).isEmpty());
    QPolygonF point;
    point << QPointF(3, 3) << QPointF(3, 3);
    QVERIFY(PDFMarkupShapes::offsetPolyline(point, 5.0).isEmpty());
}

void MarkupShapesTest::offsetPolylineCorners()
{
    using Helper = MarkupShapesTestHelper;

    // Right angle - the corner is mitered, every offset point is at the distance from the line
    QPolygonF corner;
    corner << QPointF(0, 0) << QPointF(100, 0) << QPointF(100, 100);
    const QPolygonF outside = PDFMarkupShapes::offsetPolyline(corner, -10.0);
    QCOMPARE(outside.size(), 3);
    QVERIFY(Helper::isNear(outside[0], QPointF(0, -10)));
    QVERIFY(Helper::isNear(outside[1], QPointF(110, -10)));
    QVERIFY(Helper::isNear(outside[2], QPointF(110, 100)));

    const QPolygonF inside = PDFMarkupShapes::offsetPolyline(corner, 10.0);
    QVERIFY(Helper::isNear(inside[1], QPointF(90, 10)));

    // A very sharp corner is beveled (the miter would be too long)
    QPolygonF sharp;
    sharp << QPointF(0, 0) << QPointF(100, 0) << QPointF(0, 5);
    const QPolygonF beveled = PDFMarkupShapes::offsetPolyline(sharp, -10.0);
    QCOMPARE(beveled.size(), 4);
    for (const QPointF& point : beveled)
    {
        QVERIFY(QLineF(point, QPointF(100, 0)).length() < 50.0 || point.x() < 1.0);
    }

    // The line turning back
    QPolygonF back;
    back << QPointF(0, 0) << QPointF(100, 0) << QPointF(50, 0);
    QCOMPARE(PDFMarkupShapes::offsetPolyline(back, 10.0).size(), 4);
}

void MarkupShapesTest::offsetPolygon()
{
    using Helper = MarkupShapesTestHelper;

    QPolygonF square;
    square << QPointF(0, 0) << QPointF(100, 0) << QPointF(100, 100) << QPointF(0, 100);

    // Grown - corners stay sharp
    std::vector<QPolygonF> grown = PDFMarkupShapes::offsetPolygon(square, 10.0);
    QCOMPARE(grown.size(), size_t(1));
    QCOMPARE(grown.front().size(), 4);
    QCOMPARE(grown.front().boundingRect(), QRectF(-10, -10, 120, 120));

    // The same with the opposite orientation of the polygon
    QPolygonF reversed;
    reversed << QPointF(0, 0) << QPointF(0, 100) << QPointF(100, 100) << QPointF(100, 0) << QPointF(0, 0);
    grown = PDFMarkupShapes::offsetPolygon(reversed, 10.0);
    QCOMPARE(grown.size(), size_t(1));
    QCOMPARE(grown.front().boundingRect(), QRectF(-10, -10, 120, 120));

    const std::vector<QPolygonF> shrunk = PDFMarkupShapes::offsetPolygon(square, -10.0);
    QCOMPARE(shrunk.size(), size_t(1));
    QCOMPARE(shrunk.front().boundingRect(), QRectF(10, 10, 80, 80));
    QVERIFY(std::abs(Helper::polygonArea(Helper::toVector(shrunk.front())) - 6400.0) < 0.01);

    // Shrunk too much, the area vanishes
    QVERIFY(PDFMarkupShapes::offsetPolygon(square, -60.0).empty());

    // A dumbbell splits into two areas
    QPolygonF dumbbell;
    dumbbell << QPointF(0, 0) << QPointF(100, 0) << QPointF(100, 45) << QPointF(200, 45) << QPointF(200, 0) << QPointF(300, 0)
             << QPointF(300, 100) << QPointF(200, 100) << QPointF(200, 55) << QPointF(100, 55) << QPointF(100, 100) << QPointF(0, 100);
    QCOMPARE(PDFMarkupShapes::offsetPolygon(dumbbell, -10.0).size(), size_t(2));

    QVERIFY(PDFMarkupShapes::offsetPolygon(QPolygonF() << QPointF(0, 0) << QPointF(1, 1), 5.0).empty());

    // Sides of a shape
    PDFMarkupShapes::Shape shape;
    shape.points = Helper::toVector(square);
    shape.isClosed = true;
    QCOMPARE(PDFMarkupShapes::getOffsetShapes(shape, 10.0, PDFMarkupShapes::OffsetSide::Both).size(), size_t(2));
    QCOMPARE(PDFMarkupShapes::getOffsetShapes(shape, 10.0, PDFMarkupShapes::OffsetSide::Left).front().boundingRect(), QRectF(-10, -10, 120, 120));
    QCOMPARE(PDFMarkupShapes::getOffsetShapes(shape, 10.0, PDFMarkupShapes::OffsetSide::Right).front().boundingRect(), QRectF(10, 10, 80, 80));
    QVERIFY(PDFMarkupShapes::getOffsetShapes(shape, 0.0, PDFMarkupShapes::OffsetSide::Both).empty());
}

void MarkupShapesTest::roundCornersGeometry()
{
    using Helper = MarkupShapesTestHelper;

    const std::vector<QPointF> square = { QPointF(0, 0), QPointF(100, 0), QPointF(100, 100), QPointF(0, 100) };
    const std::vector<QPointF> rounded = PDFMarkupShapes::roundCorners(square, true, 10.0);
    QVERIFY(rounded.size() > 4 * 4);

    // Area of a square with round corners
    const PDFReal expectedArea = 100.0 * 100.0 - (4.0 - std::numbers::pi) * 10.0 * 10.0;
    QVERIFY2(std::abs(Helper::polygonArea(rounded) - expectedArea) < 5.0, qPrintable(QString::number(Helper::polygonArea(rounded))));

    // All points lie within the square, the arcs are tangent to the sides
    for (const QPointF& point : rounded)
    {
        QVERIFY(point.x() >= -1e-9 && point.x() <= 100.0 + 1e-9 && point.y() >= -1e-9 && point.y() <= 100.0 + 1e-9);
    }
    QVERIFY(std::find_if(rounded.cbegin(), rounded.cend(), [](const QPointF& point) { return MarkupShapesTestHelper::isNear(point, QPointF(10, 0)); }) != rounded.cend());
    QVERIFY(std::find_if(rounded.cbegin(), rounded.cend(), [](const QPointF& point) { return MarkupShapesTestHelper::isNear(point, QPointF(0, 10)); }) != rounded.cend());
    QVERIFY(std::find(rounded.cbegin(), rounded.cend(), QPointF(0, 0)) == rounded.cend());

    // A radius larger than the sides - reduced to a half of the side (a circle)
    const std::vector<QPointF> circle = PDFMarkupShapes::roundCorners(square, true, 500.0);
    QVERIFY(std::abs(Helper::polygonArea(circle) - std::numbers::pi * 50.0 * 50.0) < 30.0);

    // Open polyline keeps its end points, only the inner corner is rounded
    const std::vector<QPointF> polyline = { QPointF(0, 0), QPointF(100, 0), QPointF(100, 100) };
    const std::vector<QPointF> roundedPolyline = PDFMarkupShapes::roundCorners(polyline, false, 20.0);
    QCOMPARE(roundedPolyline.front(), QPointF(0, 0));
    QCOMPARE(roundedPolyline.back(), QPointF(100, 100));
    QVERIFY(roundedPolyline.size() > 3);
    QVERIFY(Helper::isNear(roundedPolyline[1], QPointF(80, 0)));

    // Straight polyline has no corner, zero radius does nothing
    const std::vector<QPointF> straight = { QPointF(0, 0), QPointF(50, 0), QPointF(100, 0) };
    QCOMPARE(PDFMarkupShapes::roundCorners(straight, false, 10.0), straight);
    QCOMPARE(PDFMarkupShapes::roundCorners(square, true, 0.0), square);
}

void MarkupShapesTest::shapesAndTargets()
{
    using Helper = MarkupShapesTestHelper;
    using Target = PDFMarkupShapes::Target;

    const Helper::Sheet sheet = Helper::createSheet();
    const PDFObjectStorage* storage = &sheet.document.getStorage();

    PDFMarkupShapes::Shape shape = PDFMarkupShapes::getShape(storage, sheet.line);
    QVERIFY(shape.isValid() && shape.isLine && !shape.isClosed);
    QCOMPARE(PDFMarkupShapes::getTargets(storage, sheet.line), (std::vector<Target>{ Target::Polyline, Target::LengthMeasurement }));

    shape = PDFMarkupShapes::getShape(storage, sheet.polyline);
    QCOMPARE(shape.points.size(), size_t(3));
    QCOMPARE(PDFMarkupShapes::getTargets(storage, sheet.polyline), (std::vector<Target>{ Target::Polygon, Target::AreaMeasurement, Target::LengthMeasurement }));

    shape = PDFMarkupShapes::getShape(storage, sheet.polygon);
    QVERIFY(shape.isClosed && !shape.isCloud);
    QCOMPARE(PDFMarkupShapes::getTargets(storage, sheet.polygon), (std::vector<Target>{ Target::Polyline, Target::AreaMeasurement }));

    shape = PDFMarkupShapes::getShape(storage, sheet.cloud);
    QVERIFY(shape.isClosed && shape.isCloud);
    QCOMPARE(PDFMarkupShapes::getTargets(storage, sheet.cloud), (std::vector<Target>{ Target::Polyline, Target::Rectangle, Target::AreaMeasurement }));

    // Corners of a square are on the middle of its border
    shape = PDFMarkupShapes::getShape(storage, sheet.square);
    QVERIFY(shape.isRectangle && shape.isClosed);
    QCOMPARE(Helper::toVector(QPolygonF(QList<QPointF>(shape.points.cbegin(), shape.points.cend()))).size(), size_t(4));
    QVERIFY(std::abs(Helper::polygonArea(shape.points) - 98.0 * 48.0) < 1e-6);
    QCOMPARE(PDFMarkupShapes::getTargets(storage, sheet.square), (std::vector<Target>{ Target::Polygon, Target::AreaMeasurement }));
    QCOMPARE(PDFMarkupShapes::getTargets(storage, sheet.cloudSquare), (std::vector<Target>{ Target::Polygon, Target::Rectangle, Target::AreaMeasurement }));

    QVERIFY(PDFMarkupShapes::canRoundCorners(storage, sheet.polygon));
    QVERIFY(PDFMarkupShapes::canRoundCorners(storage, sheet.square));
    QVERIFY(!PDFMarkupShapes::canRoundCorners(storage, sheet.line));

    // Not a shape: the popup, an invalid reference, an angle measurement
    QVERIFY(!PDFMarkupShapes::getShape(storage, PDFObjectReference()).isValid());
    QVERIFY(PDFMarkupShapes::getTargets(storage, PDFObjectReference(9999, 0)).empty());

    PDFDocumentBuilder builder(&sheet.document);
    QPolygonF angle;
    angle << QPointF(10, 10) << QPointF(50, 10) << QPointF(50, 50);
    const PDFObjectReference angleMeasurement = builder.createAnnotationPolyline(sheet.page, angle, 1.0, QColor(), Qt::black, "", "", "90°",
                                                                                 AnnotationLineEnding::None, AnnotationLineEnding::None);
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("IT");
    factory << WrapName("PolyLineDimension");
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(angleMeasurement, factory.takeObject());
    const PDFDocument document = builder.build();
    QVERIFY(!PDFMarkupShapes::getShape(&document.getStorage(), angleMeasurement).isValid());

    QCOMPARE(QString(PDFMarkupShapes::getTargetName(Target::AreaMeasurement)), QString("Area Measurement"));
}

void MarkupShapesTest::convertPolylineToArea()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    const PDFObject oldObject = sheet.document.getObjectByReference(sheet.polyline);
    const PDFDictionary* oldDictionary = sheet.document.getDictionaryFromObject(oldObject);
    const PDFObject popup = oldDictionary->get("Popup");
    QVERIFY(popup.isReference());

    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.polyline, PDFMarkupShapes::Target::Polygon));
    const PDFDocument document = builder.build();

    // The same object, its place on the page, its popup, style and layer
    QCOMPARE(Helper::subtype(&document, sheet.polyline), QByteArray("Polygon"));
    const PDFDictionary* dictionary = Helper::dictionary(&document, sheet.polyline);
    QCOMPARE(dictionary->get("Popup"), popup);
    QCOMPARE(dictionary->get("OC"), PDFObject::createReference(sheet.layer));
    QCOMPARE(dictionary->get("C"), oldDictionary->get("C"));
    QCOMPARE(dictionary->get("BS"), oldDictionary->get("BS"));
    QCOMPARE(dictionary->get("CA"), oldDictionary->get("CA"));
    QCOMPARE(Helper::text(&document, sheet.polyline, "T"), QString("Estimator"));
    QCOMPARE(Helper::text(&document, sheet.polyline, "Subj"), QString("Trench"));
    QCOMPARE(Helper::text(&document, sheet.polyline, "Contents"), QString("Run A"));
    QVERIFY(dictionary->hasKey("AP"));
    QVERIFY(!dictionary->hasKey("LE"));
    QCOMPARE(Helper::pageAnnotations(&document), Helper::pageAnnotations(&sheet.document));

    const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), sheet.polyline);
    const PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.get());
    QVERIFY(polygon);
    QCOMPARE(polygon->getVertices(), (std::vector<QPointF>{ QPointF(100, 500), QPointF(300, 500), QPointF(300, 600) }));

    // Polygon back to a polyline - its outline is closed
    PDFDocumentBuilder backBuilder(&document);
    QVERIFY(PDFMarkupShapes::convert(&backBuilder, sheet.polyline, PDFMarkupShapes::Target::Polyline));
    const PDFDocument backDocument = backBuilder.build();
    QCOMPARE(Helper::subtype(&backDocument, sheet.polyline), QByteArray("PolyLine"));
    QCOMPARE(PDFMarkupShapes::getShape(&backDocument.getStorage(), sheet.polyline).points.size(), size_t(4));

    // A target the markup does not support, a measurement without a function
    PDFDocumentBuilder invalidBuilder(&sheet.document);
    QVERIFY(!PDFMarkupShapes::convert(&invalidBuilder, sheet.polyline, PDFMarkupShapes::Target::Rectangle));
    QVERIFY(!PDFMarkupShapes::convert(&invalidBuilder, sheet.polyline, PDFMarkupShapes::Target::AreaMeasurement));
    QVERIFY(!PDFMarkupShapes::convert(nullptr, sheet.polyline, PDFMarkupShapes::Target::Polygon));
}

void MarkupShapesTest::convertLineToLengthMeasurement()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.line, PDFMarkupShapes::Target::LengthMeasurement, &Helper::measurement, { "Line" }));
    const PDFDocument document = builder.build();

    QCOMPARE(Helper::subtype(&document, sheet.line), QByteArray("Line"));
    const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), sheet.line);
    const PDFLineAnnotation* line = dynamic_cast<const PDFLineAnnotation*>(annotation.get());
    QVERIFY(line);
    QCOMPARE(line->getIntent(), PDFLineAnnotation::Intent::Dimension);
    QCOMPARE(line->getLine(), QLineF(QPointF(100, 700), QPointF(300, 700)));
    QCOMPARE(Helper::text(&document, sheet.line, "Contents"), QString("200.00 ft"));
    QCOMPARE(Helper::text(&document, sheet.line, "Subj"), QString("Length"));
    const PDFDictionary* dictionary = Helper::dictionary(&document, sheet.line);
    QVERIFY(dictionary->hasKey("Measure"));
    QCOMPARE(dictionary->get("OC"), PDFObject::createReference(sheet.layer));
    QVERIFY(dictionary->hasKey("LE"));

    // The measured value is recognized by the markups list
    PDFMeasure measure = PDFMeasure::parse(&document.getStorage(), dictionary->get("Measure"));
    const std::vector<PDFAnnotationManipulator::MeasuredValue> values = PDFAnnotationManipulator::getMeasuredValues(annotation.get(), measure);
    QCOMPARE(values.size(), size_t(1));
    QVERIFY(std::abs(values.front().value - 200.0) < 1e-6);
}

void MarkupShapesTest::convertPolylineToLengthMeasurement()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.polyline, PDFMarkupShapes::Target::LengthMeasurement, &Helper::measurement, { "Polyline" }));
    const PDFDocument document = builder.build();

    // Three points are a length, not an angle; the subject of the user is kept,
    // the comment stays below the measured value
    const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), sheet.polyline);
    const PDFPolygonalGeometryAnnotation* polyline = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.get());
    QVERIFY(polyline);
    QCOMPARE(polyline->getIntent(), PDFPolygonalGeometryAnnotation::Intent::Dimension);
    QVERIFY(polyline->isLengthMeasurement());
    QVERIFY(!PDFAnnotationManipulator::isAngularMeasurement(annotation.get()));
    QCOMPARE(Helper::text(&document, sheet.polyline, "Subj"), QString("Trench"));
    QCOMPARE(Helper::text(&document, sheet.polyline, "Contents"), QString("300.00 ft\nRun A"));

    // A length polyline with three points can get more points
    const PDFAnnotationManipulator::EditablePoints points = PDFAnnotationManipulator::getEditablePoints(annotation.get());
    QVERIFY(points.maximalCount > 3);
    QCOMPARE(PDFMarkupShapes::getTargets(&document.getStorage(), sheet.polyline),
             (std::vector<PDFMarkupShapes::Target>{ PDFMarkupShapes::Target::Polygon, PDFMarkupShapes::Target::AreaMeasurement, PDFMarkupShapes::Target::PlainMarkup }));

    // Length measurement to an area measurement - the value is replaced
    PDFDocumentBuilder areaBuilder(&document);
    QVERIFY(PDFMarkupShapes::convert(&areaBuilder, sheet.polyline, PDFMarkupShapes::Target::AreaMeasurement, &Helper::measurement, { "Polyline" }));
    const PDFDocument areaDocument = areaBuilder.build();
    QCOMPARE(Helper::subtype(&areaDocument, sheet.polyline), QByteArray("Polygon"));
    QCOMPARE(Helper::text(&areaDocument, sheet.polyline, "Contents"), QString("10000.00 sq ft"));
    QVERIFY(!Helper::dictionary(&areaDocument, sheet.polyline)->hasKey(PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY));
}

void MarkupShapesTest::convertCloudToRectangle()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.cloud, PDFMarkupShapes::Target::Rectangle));
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.cloudSquare, PDFMarkupShapes::Target::Rectangle));
    const PDFDocument document = builder.build();

    QCOMPARE(Helper::subtype(&document, sheet.cloud), QByteArray("Square"));
    QVERIFY(!Helper::dictionary(&document, sheet.cloud)->hasKey("BE"));
    QCOMPARE(Helper::text(&document, sheet.cloud, "Contents"), QString("Check this"));

    // The rectangle encloses the vertices of the cloud
    const PDFMarkupShapes::Shape shape = PDFMarkupShapes::getShape(&document.getStorage(), sheet.cloud);
    QVERIFY(shape.isRectangle && !shape.isCloud);
    const QRectF rectangle = QPolygonF(QList<QPointF>(shape.points.cbegin(), shape.points.cend())).boundingRect();
    QVERIFY(std::abs(rectangle.left() - 90.0) < 0.01 && std::abs(rectangle.right() - 250.0) < 0.01);
    QVERIFY(std::abs(rectangle.top() - 100.0) < 0.01 && std::abs(rectangle.bottom() - 300.0) < 0.01);

    // Cloudy square to a plain one - the rectangle of the base of the cloud
    const PDFMarkupShapes::Shape cloudSquare = PDFMarkupShapes::getShape(&sheet.document.getStorage(), sheet.cloudSquare);
    const PDFMarkupShapes::Shape plainSquare = PDFMarkupShapes::getShape(&document.getStorage(), sheet.cloudSquare);
    QVERIFY(!plainSquare.isCloud);
    for (size_t i = 0; i < 4; ++i)
    {
        QVERIFY(Helper::isNear(cloudSquare.points[i], plainSquare.points[i], 0.01));
    }

    // Square to a polygon keeps the cloud
    PDFDocumentBuilder polygonBuilder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&polygonBuilder, sheet.cloudSquare, PDFMarkupShapes::Target::Polygon));
    const PDFDocument polygonDocument = polygonBuilder.build();
    QCOMPARE(Helper::subtype(&polygonDocument, sheet.cloudSquare), QByteArray("Polygon"));
    QVERIFY(PDFMarkupShapes::getShape(&polygonDocument.getStorage(), sheet.cloudSquare).isCloud);
}

void MarkupShapesTest::convertMeasurementToPlainMarkup()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.square, PDFMarkupShapes::Target::AreaMeasurement, &Helper::measurement, { }));
    PDFDocument document = builder.build();

    QCOMPARE(Helper::subtype(&document, sheet.square), QByteArray("Polygon"));
    QCOMPARE(Helper::text(&document, sheet.square, "Contents"), QString("4704.00 sq ft"));
    QCOMPARE(Helper::text(&document, sheet.square, "Subj"), QString("Area"));
    QVERIFY(PDFMarkupShapes::getShape(&document.getStorage(), sheet.square).isMeasurement);

    PDFDocumentBuilder plainBuilder(&document);
    QVERIFY(PDFMarkupShapes::convert(&plainBuilder, sheet.square, PDFMarkupShapes::Target::PlainMarkup));
    document = plainBuilder.build();
    const PDFDictionary* dictionary = Helper::dictionary(&document, sheet.square);
    QVERIFY(!dictionary->hasKey("Measure"));
    QVERIFY(!dictionary->hasKey("IT"));
    QCOMPARE(Helper::subtype(&document, sheet.square), QByteArray("Polygon"));
    QCOMPARE(dictionary->get("OC"), PDFObject::createReference(sheet.layer));

    // A measurement function, which does not measure, converts nothing
    PDFDocumentBuilder failingBuilder(&sheet.document);
    QVERIFY(!PDFMarkupShapes::convert(&failingBuilder, sheet.square, PDFMarkupShapes::Target::AreaMeasurement,
                                      [](PDFMarkupShapes::Target, const std::vector<QPointF>&) { return PDFMarkupShapes::Measurement(); }));
}

void MarkupShapesTest::offsetCopies()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);

    const std::vector<PDFObjectReference> polylineCopies = PDFMarkupShapes::createOffsetCopies(&builder, sheet.polyline, 10.0, PDFMarkupShapes::OffsetSide::Both);
    const std::vector<PDFObjectReference> squareCopies = PDFMarkupShapes::createOffsetCopies(&builder, sheet.square, 5.0, PDFMarkupShapes::OffsetSide::Left);
    const std::vector<PDFObjectReference> lineCopies = PDFMarkupShapes::createOffsetCopies(&builder, sheet.line, 20.0, PDFMarkupShapes::OffsetSide::Right);
    QCOMPARE(polylineCopies.size(), size_t(2));
    QCOMPARE(squareCopies.size(), size_t(1));
    QCOMPARE(lineCopies.size(), size_t(1));
    QVERIFY(PDFMarkupShapes::createOffsetCopies(&builder, sheet.square, 500.0, PDFMarkupShapes::OffsetSide::Right).empty());
    const PDFDocument document = builder.build();

    // The copies are on the page after the original markups
    const std::vector<PDFObjectReference> annotations = Helper::pageAnnotations(&document);
    for (PDFObjectReference copy : { polylineCopies[0], polylineCopies[1], squareCopies[0], lineCopies[0] })
    {
        QVERIFY(std::find(annotations.cbegin(), annotations.cend(), copy) != annotations.cend());
        const PDFDictionary* dictionary = Helper::dictionary(&document, copy);
        QCOMPARE(dictionary->get("OC"), PDFObject::createReference(sheet.layer));
        QCOMPARE(dictionary->get("CA"), PDFObject::createReal(0.8));
        QVERIFY(!dictionary->hasKey("Popup"));
        QVERIFY(dictionary->hasKey("AP"));
        QCOMPARE(dictionary->get("P"), PDFObject::createReference(sheet.page));
        QCOMPARE(Helper::text(&document, copy, "T"), QString("Estimator"));
    }

    QCOMPARE(Helper::text(&document, polylineCopies[0], "Subj"), QString("Trench"));
    QVERIFY(Helper::text(&document, polylineCopies[0], "NM") != Helper::text(&document, polylineCopies[1], "NM"));

    // Polyline 100,500 - 300,500 - 300,600 moved 10 to the left (up and inside of the corner)
    PDFMarkupShapes::Shape shape = PDFMarkupShapes::getShape(&document.getStorage(), polylineCopies[0]);
    QCOMPARE(shape.points, (std::vector<QPointF>{ QPointF(100, 510), QPointF(290, 510), QPointF(290, 600) }));
    shape = PDFMarkupShapes::getShape(&document.getStorage(), polylineCopies[1]);
    QCOMPARE(shape.points, (std::vector<QPointF>{ QPointF(100, 490), QPointF(310, 490), QPointF(310, 600) }));

    // Square grown to a polygon, the line moved down (right of its direction)
    QCOMPARE(Helper::subtype(&document, squareCopies[0]), QByteArray("Polygon"));
    shape = PDFMarkupShapes::getShape(&document.getStorage(), squareCopies[0]);
    QCOMPARE(QPolygonF(QList<QPointF>(shape.points.cbegin(), shape.points.cend())).boundingRect(), QRectF(496, 96, 108, 58));
    QCOMPARE(Helper::subtype(&document, lineCopies[0]), QByteArray("Line"));
    QCOMPARE(PDFMarkupShapes::getShape(&document.getStorage(), lineCopies[0]).points, (std::vector<QPointF>{ QPointF(100, 680), QPointF(300, 680) }));

    // Offset of a measurement measures the copy
    PDFDocumentBuilder measurementBuilder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&measurementBuilder, sheet.polygon, PDFMarkupShapes::Target::AreaMeasurement, &Helper::measurement));
    const PDFDocument measuredDocument = measurementBuilder.build();
    QCOMPARE(Helper::text(&measuredDocument, sheet.polygon, "Contents"), QString("40000.00 sq ft"));

    PDFDocumentBuilder copyBuilder(&measuredDocument);
    const std::vector<PDFObjectReference> measuredCopies = PDFMarkupShapes::createOffsetCopies(&copyBuilder, sheet.polygon, 10.0, PDFMarkupShapes::OffsetSide::Left);
    QCOMPARE(measuredCopies.size(), size_t(1));
    const PDFDocument copyDocument = copyBuilder.build();
    QVERIFY(Helper::dictionary(&copyDocument, measuredCopies.front())->hasKey("Measure"));
    QCOMPARE(Helper::text(&copyDocument, measuredCopies.front(), "Contents"), QString("48400.00 sq ft"));
}

void MarkupShapesTest::roundCornersOfMarkups()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::roundCorners(&builder, sheet.polygon, 20.0));
    QVERIFY(PDFMarkupShapes::roundCorners(&builder, sheet.square, 10.0));
    QVERIFY(PDFMarkupShapes::roundCorners(&builder, sheet.polyline, 30.0));
    QVERIFY(!PDFMarkupShapes::roundCorners(&builder, sheet.line, 30.0));
    QVERIFY(!PDFMarkupShapes::roundCorners(&builder, sheet.polygon, 0.0));
    const PDFDocument document = builder.build();

    PDFMarkupShapes::Shape shape = PDFMarkupShapes::getShape(&document.getStorage(), sheet.polygon);
    QVERIFY(shape.points.size() > 8);
    QVERIFY(std::abs(Helper::polygonArea(shape.points) - (40000.0 - (4.0 - std::numbers::pi) * 400.0)) < 10.0);
    QCOMPARE(Helper::dictionary(&document, sheet.polygon)->get("OC"), PDFObject::createReference(sheet.layer));

    // A rectangle with round corners is a polygon
    QCOMPARE(Helper::subtype(&document, sheet.square), QByteArray("Polygon"));
    QVERIFY(PDFMarkupShapes::getShape(&document.getStorage(), sheet.square).points.size() > 8);

    shape = PDFMarkupShapes::getShape(&document.getStorage(), sheet.polyline);
    QCOMPARE(shape.points.front(), QPointF(100, 500));
    QCOMPARE(shape.points.back(), QPointF(300, 600));

    // Round corners of a measurement measure the new shape
    PDFDocumentBuilder measurementBuilder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&measurementBuilder, sheet.polyline, PDFMarkupShapes::Target::LengthMeasurement, &Helper::measurement));
    QVERIFY(PDFMarkupShapes::roundCorners(&measurementBuilder, sheet.polyline, 50.0));
    const PDFDocument measuredDocument = measurementBuilder.build();
    const QString contents = Helper::text(&measuredDocument, sheet.polyline, "Contents");
    const PDFReal expectedLength = 300.0 - 2.0 * 50.0 + std::numbers::pi * 50.0 * 0.5;
    // The arc is approximated by its chords
    QVERIFY2(std::abs(contents.section(' ', 0, 0).toDouble() - expectedLength) < 0.5, qPrintable(contents));
}

void MarkupShapesTest::writtenAndRead()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.polyline, PDFMarkupShapes::Target::LengthMeasurement, &Helper::measurement));
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.cloud, PDFMarkupShapes::Target::Rectangle));
    const std::vector<PDFObjectReference> copies = PDFMarkupShapes::createOffsetCopies(&builder, sheet.polygon, 10.0, PDFMarkupShapes::OffsetSide::Both);
    QCOMPARE(copies.size(), size_t(2));
    const PDFDocument document = builder.build();

    QBuffer buffer;
    buffer.open(QBuffer::ReadWrite);
    PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(&buffer, &document));
    buffer.close();

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument readDocument = reader.readFromBuffer(buffer.data());
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    std::vector<QByteArray> subtypes;
    for (const PDFObjectReference& annotation : Helper::pageAnnotations(&readDocument))
    {
        subtypes.push_back(Helper::subtype(&readDocument, annotation));
    }
    QCOMPARE(std::count(subtypes.cbegin(), subtypes.cend(), QByteArray("Polygon")), 3);
    QCOMPARE(std::count(subtypes.cbegin(), subtypes.cend(), QByteArray("Square")), 3);

    bool hasLengthMeasurement = false;
    for (const PDFObjectReference& annotation : Helper::pageAnnotations(&readDocument))
    {
        const PDFAnnotationPtr parsed = PDFAnnotation::parse(&readDocument.getStorage(), annotation);
        if (const PDFPolygonalGeometryAnnotation* polyline = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(parsed.get()))
        {
            hasLengthMeasurement = hasLengthMeasurement || polyline->isLengthMeasurement();
        }
    }
    QVERIFY(hasLengthMeasurement);
}

void MarkupShapesTest::traceLine()
{
    using Helper = MarkupShapesTestHelper;

    PDFPageGeometrySnapIndex index;

    // Curb drawn by CAD as separate segments in a random order, one of them twice
    index.addSegment(QPointF(100, 0), QPointF(200, 50), true, true, true);
    index.addSegment(QPointF(0, 0), QPointF(50, 0), true, true, true);
    index.addSegment(QPointF(200, 50), QPointF(300, 50), true, true, true);
    index.addSegment(QPointF(100, 0), QPointF(50, 0), true, true, true);
    index.addSegment(QPointF(50, 0), QPointF(100, 0), true, true, true);

    // Closed outline of a building
    index.addSegment(QPointF(500, 500), QPointF(600, 500), true, true, true);
    index.addSegment(QPointF(600, 500), QPointF(600, 600), true, true, true);
    index.addSegment(QPointF(600, 600), QPointF(500, 600), true, true, true);
    index.addSegment(QPointF(500, 600), QPointF(500, 500), true, true, true);

    // A crossing: a line branching at its middle point
    index.addSegment(QPointF(0, 300), QPointF(100, 300), true, true, true);
    index.addSegment(QPointF(100, 300), QPointF(200, 300), true, true, true);
    index.addSegment(QPointF(100, 300), QPointF(100, 400), true, true, true);
    index.addSegment(QPointF(0, 300), QPointF(-50, 300), true, true, true);

    // A curve (a radius of a drive)
    QPainterPath curve;
    curve.moveTo(300, 700);
    curve.cubicTo(350, 700, 400, 750, 400, 800);
    curve.lineTo(400, 900);
    index.addPath(curve, QTransform());
    index.build();

    bool isClosed = true;
    std::vector<QPointF> line = index.traceLine(QPointF(150, 26), 3.0, &isClosed);
    QVERIFY(!isClosed);
    QCOMPARE(line.size(), size_t(4));
    QVERIFY(Helper::isNear(line.front(), QPointF(0, 0), 1e-3) || Helper::isNear(line.front(), QPointF(300, 50), 1e-3));
    QVERIFY(Helper::isNear(line.back(), QPointF(0, 0), 1e-3) || Helper::isNear(line.back(), QPointF(300, 50), 1e-3));

    line = index.traceLine(QPointF(550, 501), 3.0, &isClosed);
    QVERIFY(isClosed);
    QCOMPARE(line.size(), size_t(4));

    // The branch stops the line at the crossing, the straight part beyond it is joined
    line = index.traceLine(QPointF(20, 301), 3.0, &isClosed);
    QVERIFY(!isClosed);
    QCOMPARE(line.size(), size_t(2));
    QVERIFY(std::abs(QLineF(line.front(), line.back()).length() - 150.0) < 1e-3);

    // The curve and the straight part after it
    line = index.traceLine(QPointF(400, 850), 3.0, &isClosed);
    QVERIFY(line.size() > 5);
    QVERIFY(Helper::isNear(line.front(), QPointF(300, 700), 1e-3) || Helper::isNear(line.back(), QPointF(300, 700), 1e-3));

    // Nothing near the point
    QVERIFY(index.traceLine(QPointF(1000, 1000), 3.0, &isClosed).empty());
    QVERIFY(index.traceLine(QPointF(150, 26), 0.0).empty());
    QVERIFY(PDFPageGeometrySnapIndex().traceLine(QPointF(0, 0), 3.0).empty());
}

/// Draw widget with the annotation manager, the tool manager and the controller
struct MarkupShapesFixture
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
    MarkupShapeController* controller = nullptr;
    int modificationCount = 0;
    std::vector<std::pair<std::vector<QPointF>, bool>> measuredLines;

    /// \param realPerPageUnit Scale of the sheet (feet per point)
    explicit MarkupShapesFixture(PDFDocument initialDocument, PDFReal realPerPageUnit) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);

        controller = new MarkupShapeController(&widget, [realPerPageUnit](PDFInteger, const QPointF&)
        {
            MarkupShapeController::ScaleInfo info;
            info.realPerPageUnit = realPerPageUnit;
            info.unitSymbol = "ft";
            info.scaleText = "test";
            return info;
        },
        [](PDFInteger, PDFMarkupShapes::Target target, const std::vector<QPointF>& points) { return MarkupShapesTestHelper::measurement(target, points); },
        { "Line" }, &widget);

        controller->setLineFunctions([this](PDFInteger, const std::vector<QPointF>& points, bool isArea)
        {
            measuredLines.emplace_back(points, isArea);
            return true;
        },
        [](PDFInteger, const std::vector<QPointF>&, bool isArea) { return isArea ? QString("area") : QString("length"); });

        apply(PDFModifiedDocument(document, nullptr));

        auto onModified = [this](PDFModifiedDocument modified)
        {
            ++modificationCount;
            document = modified;
            apply(PDFModifiedDocument(document, nullptr, modified.getFlags()));
        };
        QObject::connect(&annotations, &PDFWidgetAnnotationManager::documentModified, &annotations, onModified);
        QObject::connect(&tools, &PDFToolManager::documentModified, &tools, onModified);
    }

    ~MarkupShapesFixture()
    {
        tools.setActiveTool(nullptr);
        controller->setDocument(PDFModifiedDocument());
        tools.setDocument(PDFModifiedDocument());
        annotations.setDocument(PDFModifiedDocument());
        widget.setDocument(PDFModifiedDocument(), {});
        delete controller;
        widget.setAnnotationManager(nullptr);
        widget.setToolManager(nullptr);
    }

    void apply(PDFModifiedDocument modified)
    {
        widget.setDocument(modified, {});
        annotations.setDocument(modified);
        tools.setDocument(modified);
        controller->setDocument(modified);
    }

    QPoint device(const QPointF& pagePoint, PDFInteger pageIndex = 0) const
    {
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return (item ? item->pageToDeviceMatrix : QTransform()).map(pagePoint).toPoint();
    }

    /// Runs the function, the modal dialog of the given type is operated by the handler
    template<typename Dialog>
    bool runDialog(const std::function<void()>& function, const std::function<void(Dialog*)>& onDialog)
    {
        bool isDialogShown = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&]()
        {
            if (Dialog* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget()))
            {
                if (!isDialogShown)
                {
                    isDialogShown = true;
                    onDialog(dialog);
                }
            }
            else if (QWidget* modalWidget = QApplication::activeModalWidget())
            {
                modalWidget->close();
            }
        });
        timer.start(10);
        function();
        timer.stop();
        return isDialogShown;
    }
};

void MarkupShapesTest::controllerOffset()
{
    using Helper = MarkupShapesTestHelper;

    Helper::Sheet sheet = Helper::createSheet();
    MarkupShapesFixture fixture(std::move(sheet.document), 2.0); // 1 point = 2 ft

    QVERIFY(!fixture.controller->getOffsetAction()->isEnabled());
    fixture.annotations.setSelectedAnnotations({ sheet.polyline, sheet.square, sheet.cloud });
    QVERIFY(fixture.controller->getOffsetAction()->isEnabled());
    QVERIFY(fixture.controller->getRoundCornersAction()->isEnabled());
    QVERIFY(fixture.controller->getConvertAction()->isEnabled());
    QCOMPARE(fixture.controller->getShapeSelection().size(), size_t(3));

    // 20 ft is 10 points of the page; one step of undo, the copies are selected
    QCOMPARE(fixture.controller->offsetMarkups({ sheet.polyline }, 20.0, PDFMarkupShapes::OffsetSide::Left), size_t(1));
    QCOMPARE(fixture.modificationCount, 1);
    const std::vector<PDFObjectReference> selected = fixture.annotations.getSelectedAnnotations();
    QCOMPARE(selected.size(), size_t(1));
    QCOMPARE(PDFMarkupShapes::getShape(&fixture.document->getStorage(), selected.front()).points,
             (std::vector<QPointF>{ QPointF(100, 510), QPointF(290, 510), QPointF(290, 600) }));

    QCOMPARE(fixture.controller->roundCornersOfMarkups({ sheet.polygon }, 20.0), size_t(1));
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(PDFMarkupShapes::getShape(&fixture.document->getStorage(), sheet.polygon).points.size() > 8);

    QCOMPARE(fixture.controller->convertMarkups({ sheet.line, sheet.cloud }, PDFMarkupShapes::Target::LengthMeasurement), size_t(1));
    QCOMPARE(Helper::text(fixture.document.data(), sheet.line, "Contents"), QString("200.00 ft"));
    QCOMPARE(fixture.modificationCount, 3);

    // Nothing to do - no modification
    QCOMPARE(fixture.controller->offsetMarkups({ }, 20.0, PDFMarkupShapes::OffsetSide::Left), size_t(0));
    QCOMPARE(fixture.controller->convertMarkups({ sheet.line }, PDFMarkupShapes::Target::Rectangle), size_t(0));
    QCOMPARE(fixture.modificationCount, 3);
}

void MarkupShapesTest::controllerContextMenu()
{
    using Helper = MarkupShapesTestHelper;

    Helper::Sheet sheet = Helper::createSheet();
    MarkupShapesFixture fixture(std::move(sheet.document), 1.0);

    auto menuTexts = [&fixture](const QPointF& pagePoint, const QString& triggeredObjectName = QString())
    {
        QStringList texts;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&texts, &triggeredObjectName]()
        {
            if (QMenu* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()))
            {
                for (QAction* action : menu->actions())
                {
                    texts << action->text();
                    if (QMenu* subMenu = action->menu())
                    {
                        for (QAction* subAction : subMenu->actions())
                        {
                            texts << QString("> %1").arg(subAction->text());
                            if (subAction->objectName() == triggeredObjectName)
                            {
                                subAction->trigger();
                            }
                        }
                    }
                }
                menu->close();
            }
        });
        timer.start(10);
        const QPoint position = fixture.device(pagePoint);
        QMouseEvent event(QEvent::MouseButtonPress, position, fixture.widget.mapToGlobal(position), Qt::RightButton, Qt::RightButton, Qt::NoModifier);
        fixture.annotations.mousePressEvent(&fixture.widget, &event);
        timer.stop();
        return texts;
    };

    fixture.annotations.setSelectedAnnotations({ sheet.cloud });
    QStringList texts = menuTexts(QPointF(100, 100));
    QVERIFY2(texts.contains("&Offset..."), qPrintable(texts.join(", ")));
    QVERIFY(texts.contains("&Round Corners..."));
    QVERIFY(texts.contains("Convert To"));
    QVERIFY(texts.contains("> Rectangle"));
    QVERIFY(texts.contains("> Area Measurement"));

    // Conversion from the menu
    texts = menuTexts(QPointF(100, 100), QString("convertTo_%1").arg(int(PDFMarkupShapes::Target::Rectangle)));
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(Helper::subtype(fixture.document.data(), sheet.cloud), QByteArray("Square"));

    // A sticky note has no shape - no commands
    PDFDocumentBuilder builder(fixture.document.data());
    const PDFObjectReference note = builder.createAnnotationText(sheet.page, QRectF(700, 700, 20, 20), TextAnnotationIcon::Comment, "Author", "", "Text", false);
    fixture.document.reset(new PDFDocument(builder.build()));
    fixture.apply(PDFModifiedDocument(fixture.document, nullptr));
    fixture.annotations.setSelectedAnnotations({ note });
    QVERIFY(!fixture.controller->getOffsetAction()->isEnabled());
    texts = menuTexts(QPointF(705, 705));
    QVERIFY(texts.contains("Copy"));
    QVERIFY(!texts.contains("&Offset..."));
}

void MarkupShapesTest::controllerDialogs()
{
    using Helper = MarkupShapesTestHelper;

    Helper::Sheet sheet = Helper::createSheet();
    MarkupShapesFixture fixture(std::move(sheet.document), 0.5); // 1 point = 0.5 ft

    // Nothing selected: a message, no dialog
    QVERIFY(!fixture.runDialog<MarkupShapeDialog>([&]() { fixture.controller->offsetSelection(); }, [](MarkupShapeDialog* dialog) { dialog->reject(); }));

    fixture.annotations.setSelectedAnnotations({ sheet.polygon, sheet.polyline });
    QString summary;
    QVERIFY(fixture.runDialog<MarkupShapeDialog>([&]() { fixture.controller->offsetSelection(); }, [&](MarkupShapeDialog* dialog)
    {
        QCOMPARE(dialog->getSideComboBox()->count(), 3);
        dialog->setDistance(5.0); // 10 points
        dialog->setSide(PDFMarkupShapes::OffsetSide::Both);
        summary = dialog->findChild<QLabel*>("summaryLabel")->text();
        dialog->accept();
    }));
    QVERIFY2(summary.contains("4"), qPrintable(summary));
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(fixture.annotations.getSelectedAnnotations().size(), size_t(4));

    // The settings are remembered
    PDFReal rememberedDistance = 0.0;
    fixture.annotations.setSelectedAnnotations({ sheet.polyline });
    QVERIFY(fixture.runDialog<MarkupShapeDialog>([&]() { fixture.controller->offsetSelection(); }, [&](MarkupShapeDialog* dialog)
    {
        rememberedDistance = dialog->getDistance();
        QCOMPARE(dialog->getSide(), PDFMarkupShapes::OffsetSide::Both);
        dialog->reject();
    }));
    QCOMPARE(rememberedDistance, 5.0);
    QCOMPARE(fixture.modificationCount, 1);

    // Round corners
    fixture.annotations.setSelectedAnnotations({ sheet.polygon, sheet.line });
    QVERIFY(fixture.runDialog<MarkupShapeDialog>([&]() { fixture.controller->roundCornersSelection(); }, [&](MarkupShapeDialog* dialog)
    {
        QVERIFY(!dialog->getSideComboBox());
        dialog->setDistance(10.0);
        dialog->accept();
    }));
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(PDFMarkupShapes::getShape(&fixture.document->getStorage(), sheet.polygon).points.size() > 8);

    // Convert menu of the ribbon
    fixture.annotations.setSelectedAnnotations({ sheet.line });
    QMenu menu;
    QVERIFY(fixture.controller->fillConvertMenu(&menu));
    QCOMPARE(menu.actions().size(), 2);
}

void MarkupShapesTest::drawingLineTool()
{
    // Sheet with a curb drawn as separate segments and a closed outline
    PDFDocumentBuilder builder;
    PDFPageContentStreamBuilder content(&builder, PDFContentStreamBuilder::CoordinateSystem::PDF);
    QPainter* painter = content.beginNewPage(QRectF(0, 0, 600, 600));
    painter->setPen(QPen(Qt::black, 1.0));
    painter->drawLine(QPointF(50, 100), QPointF(200, 100));
    painter->drawLine(QPointF(200, 100), QPointF(300, 150));
    painter->drawLine(QPointF(300, 150), QPointF(450, 150));
    painter->drawRect(QRectF(100, 300, 200, 100));
    content.end(painter);

    MarkupShapesFixture fixture(builder.build(), 1.0);
    pdf::PDFAsynchronousPageCompiler* compiler = fixture.widget.getDrawWidgetProxy()->getCompiler();
    QTRY_VERIFY_WITH_TIMEOUT(compiler->getCompiledPage(0, PDFAsynchronousPageCompiler::CompileMode::Persistent) != nullptr, 10000);

    DrawingLineTool* tool = fixture.controller->getDrawingLineTool();
    fixture.tools.setActiveTool(tool);
    QVERIFY(tool->isActive());

    auto click = [&](const QPointF& pagePoint, Qt::KeyboardModifiers modifiers)
    {
        const QPoint position = fixture.device(pagePoint);
        QMouseEvent moveEvent(QEvent::MouseMove, position, fixture.widget.mapToGlobal(position), Qt::NoButton, Qt::NoButton, modifiers);
        fixture.tools.mouseMoveEvent(&fixture.widget, &moveEvent);
        QMouseEvent pressEvent(QEvent::MouseButtonPress, position, fixture.widget.mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, modifiers);
        fixture.tools.mousePressEvent(&fixture.widget, &pressEvent);
        QMouseEvent releaseEvent(QEvent::MouseButtonRelease, position, fixture.widget.mapToGlobal(position), Qt::LeftButton, Qt::NoButton, modifiers);
        fixture.tools.mouseReleaseEvent(&fixture.widget, &releaseEvent);
    };

    // Hover highlights the whole curb
    const QPoint hoverPosition = fixture.device(QPointF(250, 125));
    QMouseEvent moveEvent(QEvent::MouseMove, hoverPosition, fixture.widget.mapToGlobal(hoverPosition), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    fixture.tools.mouseMoveEvent(&fixture.widget, &moveEvent);
    QCOMPARE(tool->getHighlightedLine().size(), size_t(4));

    click(QPointF(250, 125), Qt::NoModifier);
    QCOMPARE(fixture.measuredLines.size(), size_t(1));
    QCOMPARE(fixture.measuredLines[0].first.size(), size_t(4));
    QVERIFY(!fixture.measuredLines[0].second);
    PDFReal length = 0.0;
    for (size_t i = 1; i < fixture.measuredLines[0].first.size(); ++i)
    {
        length += QLineF(fixture.measuredLines[0].first[i - 1], fixture.measuredLines[0].first[i]).length();
    }
    QVERIFY2(std::abs(length - (150.0 + std::hypot(100.0, 50.0) + 150.0)) < 0.5, qPrintable(QString::number(length)));

    // Closed outline: area, Shift + click its length
    click(QPointF(200, 300), Qt::NoModifier);
    QCOMPARE(fixture.measuredLines.size(), size_t(2));
    QVERIFY(fixture.measuredLines[1].second);
    QCOMPARE(fixture.measuredLines[1].first.size(), size_t(4));

    click(QPointF(200, 300), Qt::ShiftModifier);
    QCOMPARE(fixture.measuredLines.size(), size_t(3));
    QVERIFY(!fixture.measuredLines[2].second);
    QCOMPARE(fixture.measuredLines[2].first.size(), size_t(5));

    // Empty paper - nothing measured
    click(QPointF(500, 500), Qt::NoModifier);
    QCOMPARE(fixture.measuredLines.size(), size_t(3));

    fixture.tools.setActiveTool(nullptr);
}

void MarkupShapesTest::realDocument()
{
    // PDF4QT_MARKUP_SHAPES_TEST_FILE = plan set, the lines of the drawing of each
    // sheet are traced from the midpoints of sampled segments (Measure Drawing Line)
    const QString fileName = qEnvironmentVariable("PDF4QT_MARKUP_SHAPES_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_MARKUP_SHAPES_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(fileName));

    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity optionalContentActivity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    PDFCMSPointer cms(new PDFCMSGeneric());

    PDFRenderer::Features features = PDFRenderer::getDefaultFeatures();
    features.setFlag(PDFRenderer::DisplayAnnotations, false);
    PDFRenderer renderer(&document, &fontCache, &iccProfileCache, cms.data(), &optionalContentActivity, features, PDFMeshQualitySettings());

    for (size_t pageIndex = 0; pageIndex < document.getCatalog()->getPageCount(); ++pageIndex)
    {
        PDFPrecompiledPage compiledPage;
        renderer.compile(&compiledPage, pageIndex);

        QElapsedTimer timer;
        timer.start();
        const PDFPageGeometrySnapIndex index = PDFPageGeometrySnapIndex::create(&compiledPage);
        const qint64 indexTime = timer.elapsed();

        // Midpoints of evenly sampled straight segments of the drawing
        std::vector<QPointF> samples;
        size_t segmentIndex = 0;
        compiledPage.enumerateVectorPaths([&](const QPainterPath& path, const QTransform& matrix)
        {
            for (int i = 1; i < path.elementCount(); ++i)
            {
                if (path.elementAt(i).type == QPainterPath::LineToElement && (segmentIndex++ % 997) == 0 && samples.size() < 200)
                {
                    samples.push_back(matrix.map((QPointF(path.elementAt(i - 1)) + QPointF(path.elementAt(i))) * 0.5));
                }
            }
        });

        timer.restart();
        size_t traced = 0;
        size_t closed = 0;
        size_t points = 0;
        size_t longest = 0;
        for (const QPointF& sample : samples)
        {
            bool isClosed = false;
            const std::vector<QPointF> line = index.traceLine(sample, 1.0, &isClosed);
            traced += line.empty() ? 0 : 1;
            closed += isClosed ? 1 : 0;
            points += line.size();
            longest = std::max(longest, line.size());
        }
        const qint64 traceTime = timer.elapsed();

        qInfo().noquote() << QString("Sheet %1: %2 segments, index %3 ms, %4 of %5 samples traced (%6 closed), %7 points on average, longest %8 points, tracing %9 ms")
                             .arg(pageIndex + 1).arg(index.getSegmentCount()).arg(indexTime).arg(traced).arg(samples.size()).arg(closed)
                             .arg(traced ? PDFReal(points) / PDFReal(traced) : 0.0, 0, 'f', 1).arg(longest).arg(traceTime);
        QCOMPARE(traced, samples.size());
    }
}

void MarkupShapesTest::offsetOfAreaWithCutouts()
{
    using Helper = MarkupShapesTestHelper;

    // Area 200 x 200 with a cutout 50 x 50 at its left side
    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.polygon, PDFMarkupShapes::Target::AreaMeasurement, &Helper::measurement));
    const std::vector<QPointF> cutout = { QPointF(410, 450), QPointF(460, 450), QPointF(460, 500), QPointF(410, 500) };
    QVERIFY(PDFAnnotationManipulator::setCutouts(&builder, sheet.polygon, { cutout }));
    const PDFDocument document = builder.build();
    QCOMPARE(Helper::text(&document, sheet.polygon, "Contents"), QString("37500.00 sq ft"));

    // The shrunk area contains only 30 x 50 of the cutout
    PDFDocumentBuilder copyBuilder(&document);
    const std::vector<PDFObjectReference> copies = PDFMarkupShapes::createOffsetCopies(&copyBuilder, sheet.polygon, 30.0, PDFMarkupShapes::OffsetSide::Right);
    QCOMPARE(copies.size(), size_t(1));
    const PDFDocument copyDocument = copyBuilder.build();
    QCOMPARE(Helper::text(&copyDocument, copies.front(), "Contents"), QString("18100.00 sq ft"));

    // The cutouts stay, when the area is converted to a polygon and measured again
    PDFDocumentBuilder plainBuilder(&document);
    QVERIFY(PDFMarkupShapes::convert(&plainBuilder, sheet.polygon, PDFMarkupShapes::Target::PlainMarkup));
    const PDFDocument plainDocument = plainBuilder.build();
    PDFDocumentBuilder areaBuilder(&plainDocument);
    QVERIFY(PDFMarkupShapes::convert(&areaBuilder, sheet.polygon, PDFMarkupShapes::Target::AreaMeasurement, &Helper::measurement));
    const PDFDocument areaDocument = areaBuilder.build();
    const QString areaText = Helper::text(&areaDocument, sheet.polygon, "Contents");
    QVERIFY2(areaText.startsWith("37500.00 sq ft"), qPrintable(areaText));

    // A polyline has no cutouts
    PDFDocumentBuilder polylineBuilder(&document);
    QVERIFY(PDFMarkupShapes::convert(&polylineBuilder, sheet.polygon, PDFMarkupShapes::Target::Polyline));
    const PDFDocument polylineDocument = polylineBuilder.build();
    QVERIFY(!Helper::dictionary(&polylineDocument, sheet.polygon)->hasKey(PDFPolygonalGeometryAnnotation::CUTOUTS_KEY));
}

void MarkupShapesTest::conversionRemovesForeignTakeoffItem()
{
    using Helper = MarkupShapesTestHelper;

    const Helper::Sheet sheet = Helper::createSheet();
    PDFDocumentBuilder builder(&sheet.document);
    QVERIFY(PDFMarkupShapes::convert(&builder, sheet.polygon, PDFMarkupShapes::Target::AreaMeasurement, &Helper::measurement));
    const PDFDocument measured = builder.build();

    PDFTakeoffItem item;
    item.id = "paving";
    item.name = "Paving";
    item.kind = PDFTakeoffItemKind::Area;
    PDFDocumentBuilder itemBuilder(&measured);
    QCOMPARE(PDFTakeoffItems::assignItem(&itemBuilder, &measured, { sheet.polygon }, item).size(), size_t(1));
    const PDFDocument document = itemBuilder.build();
    QVERIFY(PDFTakeoffItems::getAssignment(&document, sheet.polygon).isValid());

    // An open line is not an area of paving
    PDFDocumentBuilder polylineBuilder(&document);
    QVERIFY(PDFMarkupShapes::convert(&polylineBuilder, sheet.polygon, PDFMarkupShapes::Target::Polyline));
    const PDFDocument polylineDocument = polylineBuilder.build();
    QVERIFY(!PDFTakeoffItems::getAssignment(&polylineDocument, sheet.polygon).isValid());
}

QTEST_MAIN(MarkupShapesTest)

#include "tst_markupshapestest.moc"
