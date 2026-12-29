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

#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfencoding.h"
#include "pdfmarkupcolumns.h"
#include "pdfmarkupslist.h"
#include "pdfmarkuptrim.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffruns.h"
#include "pdfutils.h"

#include <QtTest>
#include <QBuffer>
#include <QPainterPath>

#include <cmath>

using namespace pdf;

/// Trimming of the markups at the edges of other markups
class MarkupTrimTest : public QObject
{
    Q_OBJECT

private slots:
    void cutsOfOpenPath();
    void cutsOfClosedPath();
    void piecesAndParts();
    void extensionOfPath();
    void kindsAndRefusals();
    void trimEndOfLine();
    void trimMiddleOfLine();
    void trimPolyline();
    void trimRectangleAndCircle();
    void trimFreehandDrawing();
    void trimWholeMarkup();
    void trimMeasuredLength();
    void trimMeasuredArc();
    void trimRunKeepsQuantities();
    void trimDimensionLine();
    void extendMarkups();
};

/// Helpers of the test
class MarkupTrimTestHelper
{
public:
    MarkupTrimTestHelper() = delete;

    using Path = PDFMarkupTrim::Path;

    static bool isNear(const QPointF& a, const QPointF& b, PDFReal tolerance = 0.01)
    {
        return QLineF(a, b).length() <= tolerance;
    }

    static Path path(const std::vector<QPointF>& points, bool isClosed = false)
    {
        Path result;
        result.points = points;
        result.isClosed = isClosed;
        return result;
    }

    static PDFObject dictionary(const std::vector<std::pair<const char*, PDFObject>>& entries)
    {
        PDFDictionaryBuilder builder;
        for (const auto& [key, value] : entries)
        {
            builder.addEntry(PDFInplaceOrMemoryString(key), PDFObject(value));
        }
        return PDFObject::createDictionary(std::move(builder));
    }

    static PDFObject name(const char* value)
    {
        return PDFObject::createName(value);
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

    static PDFObjectReference addLine(PDFDocumentBuilder& builder, PDFObjectReference page, QPointF from, QPointF to,
                                      AnnotationLineEnding start = AnnotationLineEnding::None, AnnotationLineEnding end = AnnotationLineEnding::None)
    {
        const PDFObjectReference reference = builder.createAnnotationLine(page, QRectF(from, to).normalized().adjusted(-5, -5, 5, 5), from, to, 2.0, QColor(), Qt::blue,
                                                                          "Author", "Line", "Note", start, end);
        builder.updateAnnotationAppearanceStreams(reference);
        return reference;
    }

    static PDFObjectReference addPolyline(PDFDocumentBuilder& builder, PDFObjectReference page, const QPolygonF& points,
                                          AnnotationLineEnding start = AnnotationLineEnding::None, AnnotationLineEnding end = AnnotationLineEnding::None)
    {
        const PDFObjectReference reference = builder.createAnnotationPolyline(page, points, 2.0, QColor(), Qt::red, "Author", "Polyline", "Note", start, end);
        builder.updateAnnotationAppearanceStreams(reference);
        return reference;
    }

    /// Polyline of a measured length
    static PDFObjectReference addLength(PDFDocumentBuilder& builder, PDFObjectReference page, const QPolygonF& points, const QString& text)
    {
        const PDFObjectReference reference = builder.createAnnotationPolyline(page, points, 1.0, QColor(), Qt::red, "Author", "Conduit", text, AnnotationLineEnding::None, AnnotationLineEnding::None);
        builder.mergeTo(reference, dictionary({ { "IT", name("PolyLineDimension") }, { "Measure", measure() } }));
        builder.updateAnnotationAppearanceStreams(reference);
        return reference;
    }

    static PDFAnnotationPtr parse(PDFDocumentBuilder& builder, PDFObjectReference reference)
    {
        return PDFAnnotation::parse(builder.getStorage(), reference);
    }

    static QLineF line(PDFDocumentBuilder& builder, PDFObjectReference reference)
    {
        const PDFAnnotationPtr annotation = parse(builder, reference);
        const PDFLineAnnotation* lineAnnotation = dynamic_cast<const PDFLineAnnotation*>(annotation.get());
        return lineAnnotation ? lineAnnotation->getLine() : QLineF();
    }

    static std::vector<QPointF> vertices(PDFDocumentBuilder& builder, PDFObjectReference reference)
    {
        const PDFAnnotationPtr annotation = parse(builder, reference);
        const PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.get());
        return polygonalAnnotation ? polygonalAnnotation->getVertices() : std::vector<QPointF>();
    }

    static std::vector<PDFObjectReference> annotations(PDFDocumentBuilder& builder, PDFObjectReference page)
    {
        PDFDocumentDataLoaderDecorator loader(builder.getStorage());
        return loader.readReferenceArrayFromDictionary(builder.getDictionaryFromObject(builder.getObjectByReference(page)), "Annots");
    }

    static PDFMarkupTrim::Result trimAt(PDFDocumentBuilder& builder, PDFObjectReference annotation, const std::vector<PDFObjectReference>& edges, QPointF point, const PDFMarkupColumns& columns = PDFMarkupColumns())
    {
        const PDFMarkupTrim::Markup markup = PDFMarkupTrim::getMarkup(builder.getStorage(), annotation);
        const std::optional<PDFMarkupTrim::Place> place = PDFMarkupTrim::findPlace(markup.paths, point, 2.0);
        if (!markup.isTrimmable() || !place)
        {
            return PDFMarkupTrim::Result();
        }

        std::vector<PDFMarkupTrim::Markup> edgeMarkups;
        for (const PDFObjectReference edge : edges)
        {
            edgeMarkups.push_back(PDFMarkupTrim::getMarkup(builder.getStorage(), edge));
        }
        std::vector<const Path*> edgePaths;
        for (const PDFMarkupTrim::Markup& edge : edgeMarkups)
        {
            for (const Path& edgePath : edge.paths)
            {
                edgePaths.push_back(&edgePath);
            }
        }

        const Path& path = markup.paths[place->path];
        std::optional<PDFMarkupTrim::Piece> piece = PDFMarkupTrim::findPiece(path, PDFMarkupTrim::findCuts(path, edgePaths), place->position);
        if (!piece)
        {
            return PDFMarkupTrim::Result();
        }
        piece->path = place->path;
        return PDFMarkupTrim::trim(&builder, markup, { *piece }, columns);
    }

    static PDFDocument writeAndRead(const PDFDocument& document)
    {
        QBuffer buffer;
        buffer.open(QBuffer::ReadWrite);
        PDFDocumentWriter writer(nullptr);
        writer.write(&buffer, &document);
        PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
        return reader.readFromBuffer(buffer.data());
    }
};

using Helper = MarkupTrimTestHelper;

void MarkupTrimTest::cutsOfOpenPath()
{
    const PDFMarkupTrim::Path line = Helper::path({ { 0, 0 }, { 100, 0 } });
    const PDFMarkupTrim::Path first = Helper::path({ { 30, -10 }, { 30, 10 } });
    const PDFMarkupTrim::Path second = Helper::path({ { 70, -10 }, { 70, 10 } });
    QCOMPARE(PDFMarkupTrim::findCuts(line, { &second, &first }), (std::vector<PDFReal>{ 30.0, 70.0 }));

    // An edge ending on the line cuts it, an edge ending before the line does not
    const PDFMarkupTrim::Path touching = Helper::path({ { 50, 0 }, { 50, 40 } });
    const PDFMarkupTrim::Path away = Helper::path({ { 60, 1 }, { 60, 40 } });
    QCOMPARE(PDFMarkupTrim::findCuts(line, { &touching, &away }), (std::vector<PDFReal>{ 50.0 }));

    // A line lying on the line and an edge at the end of the line do not cut it
    const PDFMarkupTrim::Path parallel = Helper::path({ { 20, 0 }, { 60, 0 } });
    const PDFMarkupTrim::Path atEnd = Helper::path({ { 100, -10 }, { 100, 10 } });
    QVERIFY(PDFMarkupTrim::findCuts(line, { &parallel, &atEnd }).empty());

    // An edge going through a corner of a polyline cuts it once
    const PDFMarkupTrim::Path corner = Helper::path({ { 0, 0 }, { 50, 0 }, { 50, 50 } });
    const PDFMarkupTrim::Path diagonal = Helper::path({ { 40, 10 }, { 60, -10 } });
    QCOMPARE(PDFMarkupTrim::findCuts(corner, { &diagonal }).size(), size_t(1));

    // A polyline crossing itself is its own edge, unless the edges were chosen by the user
    const PDFMarkupTrim::Path loop = Helper::path({ { 0, 0 }, { 100, 0 }, { 100, 50 }, { 50, 50 }, { 50, -50 } });
    QCOMPARE(PDFMarkupTrim::findCuts(loop, { }), (std::vector<PDFReal>{ 50.0, 250.0 }));
    QVERIFY(PDFMarkupTrim::findCuts(loop, { }, false).empty());
}

void MarkupTrimTest::cutsOfClosedPath()
{
    const PDFMarkupTrim::Path square = Helper::path({ { 0, 0 }, { 100, 0 }, { 100, 100 }, { 0, 100 } }, true);
    QCOMPARE(square.getLength(), 400.0);

    const PDFMarkupTrim::Path vertical = Helper::path({ { 40, -20 }, { 40, 120 } });
    const std::vector<PDFReal> cuts = PDFMarkupTrim::findCuts(square, { &vertical });
    QCOMPARE(cuts, (std::vector<PDFReal>{ 40.0, 260.0 }));

    // The left piece goes over the first point of the path
    std::optional<PDFMarkupTrim::Piece> piece = PDFMarkupTrim::findPiece(square, cuts, 350.0);
    QVERIFY(piece);
    QCOMPARE(piece->from, 260.0);
    QCOMPARE(piece->to, 440.0);
    piece = PDFMarkupTrim::findPiece(square, cuts, 10.0);
    QVERIFY(piece);
    QCOMPARE(piece->from, 260.0);
    piece = PDFMarkupTrim::findPiece(square, cuts, 100.0);
    QVERIFY(piece);
    QCOMPARE(piece->from, 40.0);
    QCOMPARE(piece->to, 260.0);

    const std::vector<std::vector<QPointF>> parts = PDFMarkupTrim::getRemainingParts(square, { *piece });
    QCOMPARE(parts.size(), size_t(1));
    QCOMPARE(parts[0], (std::vector<QPointF>{ { 40, 100 }, { 0, 100 }, { 0, 0 }, { 40, 0 } }));

    // A closed shape cut at a single place can't be trimmed
    const PDFMarkupTrim::Path inside = Helper::path({ { 40, 50 }, { 40, 120 } });
    const std::vector<PDFReal> singleCut = PDFMarkupTrim::findCuts(square, { &inside });
    QCOMPARE(singleCut.size(), size_t(1));
    QVERIFY(!PDFMarkupTrim::findPiece(square, singleCut, 100.0));
}

void MarkupTrimTest::piecesAndParts()
{
    const PDFMarkupTrim::Path line = Helper::path({ { 0, 0 }, { 60, 0 }, { 60, 40 } });
    const std::vector<PDFReal> cuts = { 20.0, 80.0 };

    std::optional<PDFMarkupTrim::Piece> piece = PDFMarkupTrim::findPiece(line, cuts, 5.0);
    QVERIFY(piece);
    QCOMPARE(piece->from, 0.0);
    QCOMPARE(piece->to, 20.0);
    QCOMPARE(PDFMarkupTrim::getRemainingParts(line, { *piece }), (std::vector<std::vector<QPointF>>{ { { 20, 0 }, { 60, 0 }, { 60, 40 } } }));

    piece = PDFMarkupTrim::findPiece(line, cuts, 60.0);
    QVERIFY(piece);
    QCOMPARE(piece->from, 20.0);
    QCOMPARE(piece->to, 80.0);
    QCOMPARE(PDFMarkupTrim::getPiecePoints(line, piece->from, piece->to), (std::vector<QPointF>{ { 20, 0 }, { 60, 0 }, { 60, 20 } }));
    QCOMPARE(PDFMarkupTrim::getRemainingParts(line, { *piece }), (std::vector<std::vector<QPointF>>{ { { 0, 0 }, { 20, 0 } }, { { 60, 20 }, { 60, 40 } } }));

    piece = PDFMarkupTrim::findPiece(line, cuts, 95.0);
    QVERIFY(piece);
    QCOMPARE(piece->from, 80.0);
    QCOMPARE(piece->to, 100.0);

    QVERIFY(!PDFMarkupTrim::findPiece(line, { }, 10.0));
    QVERIFY(PDFMarkupTrim::getRemainingParts(line, { PDFMarkupTrim::getWholePiece(line) }).empty());
    QCOMPARE(PDFMarkupTrim::findCrossings(line, { { 10, -5 }, { 10, 5 }, { 50, 5 }, { 50, -5 } }), (std::vector<PDFReal>{ 10.0, 50.0 }));

    const std::optional<PDFMarkupTrim::Place> place = PDFMarkupTrim::findPlace({ line }, QPointF(62, 10), 3.0);
    QVERIFY(place);
    QCOMPARE(place->position, 70.0);
    QCOMPARE(place->distance, 2.0);
    QVERIFY(!PDFMarkupTrim::findPlace({ line }, QPointF(70, 10), 3.0));
}

void MarkupTrimTest::extensionOfPath()
{
    const PDFMarkupTrim::Path line = Helper::path({ { 0, 0 }, { 50, 0 } });
    const PDFMarkupTrim::Path nearEdge = Helper::path({ { 80, -10 }, { 80, 10 } });
    const PDFMarkupTrim::Path farEdge = Helper::path({ { 120, -10 }, { 120, 10 } });
    const PDFMarkupTrim::Path leftEdge = Helper::path({ { -30, -10 }, { -30, 10 } });
    const std::vector<const PDFMarkupTrim::Path*> edges = { &farEdge, &nearEdge, &leftEdge };

    std::optional<PDFMarkupTrim::Extension> extension = PDFMarkupTrim::findExtension(line, 40.0, edges);
    QVERIFY(extension);
    QVERIFY(!extension->isStart);
    QVERIFY(Helper::isNear(extension->from, QPointF(50, 0)));
    QVERIFY(Helper::isNear(extension->to, QPointF(80, 0)));

    extension = PDFMarkupTrim::findExtension(line, 10.0, edges);
    QVERIFY(extension);
    QVERIFY(extension->isStart);
    QVERIFY(Helper::isNear(extension->to, QPointF(-30, 0)));

    // A line ending at an edge goes to the next one
    const PDFMarkupTrim::Path atEdge = Helper::path({ { 0, 0 }, { 80, 0 } });
    extension = PDFMarkupTrim::findExtension(atEdge, 70.0, edges);
    QVERIFY(extension);
    QVERIFY(Helper::isNear(extension->to, QPointF(120, 0)));

    QVERIFY(!PDFMarkupTrim::findExtension(line, 40.0, { &leftEdge }));
    QVERIFY(!PDFMarkupTrim::findExtension(Helper::path({ { 0, 0 }, { 10, 0 }, { 10, 10 } }, true), 5.0, edges));
}

void MarkupTrimTest::kindsAndRefusals()
{
    using Kind = PDFMarkupTrim::Kind;
    using Refusal = PDFMarkupTrim::Refusal;

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    auto read = [&builder](PDFObjectReference reference) { return PDFMarkupTrim::getMarkup(builder.getStorage(), reference); };

    const PDFObjectReference line = Helper::addLine(builder, page, QPointF(0, 0), QPointF(100, 0));
    QCOMPARE(read(line).kind, Kind::Line);
    QVERIFY(read(line).isExtendable);

    QPolygonF points;
    points << QPointF(0, 0) << QPointF(100, 0) << QPointF(100, 100);
    QCOMPARE(read(Helper::addPolyline(builder, page, points)).kind, Kind::Polyline);

    // A polyline ending at its start is a closed line
    QPolygonF closedPoints = points;
    closedPoints << QPointF(0, 0);
    const PDFMarkupTrim::Markup closed = read(Helper::addPolyline(builder, page, closedPoints));
    QCOMPARE(closed.kind, Kind::Polyline);
    QVERIFY(closed.paths.front().isClosed);
    QCOMPARE(closed.paths.front().points.size(), size_t(3));
    QVERIFY(!closed.isExtendable);

    const PDFObjectReference polygon = builder.createAnnotationPolygon(page, points, 1.0, QColor(), Qt::red, "Author", "Polygon", "");
    QCOMPARE(read(polygon).kind, Kind::Outline);
    QVERIFY(!read(polygon).isExtendable);

    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(200, 200, 100, 50), 1.0, QColor(), Qt::red, "Author", "Square", "");
    QCOMPARE(read(square).kind, Kind::Outline);

    // A measured angle, area, cloud, count marker and a text are refused, but the area and the cloud are edges
    const PDFObjectReference angle = Helper::addLength(builder, page, points, "90 deg");
    builder.mergeTo(angle, Helper::dictionary({ { "Measure", PDFObject() } }));
    QCOMPARE(read(angle).refusal, Refusal::Angle);

    const PDFObjectReference area = builder.createAnnotationPolygon(page, points, 1.0, QColor(), Qt::red, "Author", "Area", "5000 sq ft");
    builder.mergeTo(area, Helper::dictionary({ { "IT", Helper::name("PolygonDimension") }, { "Measure", Helper::measure() } }));
    QCOMPARE(read(area).refusal, Refusal::Area);
    QVERIFY(read(area).isEdge);

    const PDFObjectReference cloud = builder.createAnnotationPolygon(page, points, 1.0, QColor(), Qt::red, "Author", "Cloud", "");
    builder.mergeTo(cloud, Helper::dictionary({ { "IT", Helper::name("PolygonCloud") } }));
    QCOMPARE(read(cloud).refusal, Refusal::Cloud);
    QVERIFY(read(cloud).isEdge);

    const PDFObjectReference count = builder.createAnnotationCircle(page, QRectF(20, 20, 10, 10), 1.0, Qt::red, Qt::red, "Author", "A", "");
    builder.mergeTo(count, Helper::dictionary({ { "PDF4QT_FixtureType", PDFObject::createString("A") } }));
    QCOMPARE(read(count).refusal, Refusal::Count);
    QVERIFY(!read(count).isEdge);

    const PDFObjectReference text = builder.createAnnotationText(page, QRectF(20, 20, 10, 10), TextAnnotationIcon::Comment, "Author", "Note", "Text", false);
    QCOMPARE(read(text).refusal, Refusal::Shape);
    QVERIFY(!read(text).isEdge);
    QVERIFY(!PDFMarkupTrim::getMarkup(builder.getStorage(), PDFObjectReference()).isTrimmable());
}

void MarkupTrimTest::trimEndOfLine()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference line = Helper::addLine(builder, page, QPointF(100, 100), QPointF(300, 100), AnnotationLineEnding::Circle, AnnotationLineEnding::OpenArrow);
    const PDFObjectReference edge = Helper::addLine(builder, page, QPointF(200, 50), QPointF(200, 150));

    const PDFMarkupTrim::Result result = Helper::trimAt(builder, line, { edge }, QPointF(250, 101));
    QVERIFY(result.isChanged);
    QVERIFY(!result.isRemoved);
    QCOMPARE(result.markups, std::vector<PDFObjectReference>{ line });
    QVERIFY(Helper::isNear(Helper::line(builder, line).p1(), QPointF(100, 100)));
    QVERIFY(Helper::isNear(Helper::line(builder, line).p2(), QPointF(200, 100)));

    // The arrow was on the removed end, the circle on the other end stays
    const PDFAnnotationPtr annotation = Helper::parse(builder, line);
    const PDFLineAnnotation* lineAnnotation = dynamic_cast<const PDFLineAnnotation*>(annotation.get());
    QVERIFY(lineAnnotation);
    QCOMPARE(lineAnnotation->getStartLineEnding(), AnnotationLineEnding::Circle);
    QCOMPARE(lineAnnotation->getEndLineEnding(), AnnotationLineEnding::None);
    QVERIFY(annotation->getRectangle().right() < 220.0);
    QCOMPARE(Helper::annotations(builder, page).size(), size_t(2));
}

void MarkupTrimTest::trimMiddleOfLine()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference line = Helper::addLine(builder, page, QPointF(100, 100), QPointF(300, 100), AnnotationLineEnding::OpenArrow, AnnotationLineEnding::OpenArrow);
    builder.createAnnotationPopup(page, line, QRectF(320, 100, 100, 50), false);
    const PDFObjectReference first = Helper::addLine(builder, page, QPointF(150, 50), QPointF(150, 150));
    const PDFObjectReference second = Helper::addLine(builder, page, QPointF(250, 50), QPointF(250, 150));
    const size_t count = Helper::annotations(builder, page).size();

    const PDFMarkupTrim::Result result = Helper::trimAt(builder, line, { first, second }, QPointF(200, 100));
    QVERIFY(result.isChanged);
    QCOMPARE(result.markups.size(), size_t(2));
    QCOMPARE(result.markups[0], line);
    QCOMPARE(Helper::annotations(builder, page).size(), count + 1);

    const QLineF left = Helper::line(builder, result.markups[0]);
    const QLineF right = Helper::line(builder, result.markups[1]);
    QVERIFY(Helper::isNear(left.p1(), QPointF(100, 100)) && Helper::isNear(left.p2(), QPointF(150, 100)));
    QVERIFY(Helper::isNear(right.p1(), QPointF(250, 100)) && Helper::isNear(right.p2(), QPointF(300, 100)));

    // The arrows stay at the outer ends, the comment window at the first part
    const PDFAnnotationPtr leftAnnotation = Helper::parse(builder, result.markups[0]);
    const PDFAnnotationPtr rightAnnotation = Helper::parse(builder, result.markups[1]);
    const PDFLineAnnotation* leftLine = dynamic_cast<const PDFLineAnnotation*>(leftAnnotation.get());
    const PDFLineAnnotation* rightLine = dynamic_cast<const PDFLineAnnotation*>(rightAnnotation.get());
    QCOMPARE(leftLine->getStartLineEnding(), AnnotationLineEnding::OpenArrow);
    QCOMPARE(leftLine->getEndLineEnding(), AnnotationLineEnding::None);
    QCOMPARE(rightLine->getStartLineEnding(), AnnotationLineEnding::None);
    QCOMPARE(rightLine->getEndLineEnding(), AnnotationLineEnding::OpenArrow);
    QVERIFY(leftLine->getPopupAnnotation().isValid());
    QVERIFY(!rightLine->getPopupAnnotation().isValid());

    // Both parts look the same and each has its own name and its own drawing
    QCOMPARE(rightLine->getBorder().getWidth(), leftLine->getBorder().getWidth());
    QCOMPARE(rightLine->getColor(), leftLine->getColor());
    QVERIFY(rightLine->getName() != leftLine->getName());

    const PDFDocument document = Helper::writeAndRead(builder.build());
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), count + 1);
}

void MarkupTrimTest::trimPolyline()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    QPolygonF points;
    points << QPointF(100, 100) << QPointF(300, 100) << QPointF(300, 300);
    const PDFObjectReference polyline = Helper::addPolyline(builder, page, points);
    const PDFObjectReference first = Helper::addLine(builder, page, QPointF(200, 50), QPointF(200, 150));
    const PDFObjectReference second = Helper::addLine(builder, page, QPointF(250, 200), QPointF(350, 200));

    // The corner between the edges is removed
    const PDFMarkupTrim::Result result = Helper::trimAt(builder, polyline, { first, second }, QPointF(299, 120));
    QCOMPARE(result.markups.size(), size_t(2));
    const std::vector<QPointF> left = Helper::vertices(builder, result.markups[0]);
    const std::vector<QPointF> right = Helper::vertices(builder, result.markups[1]);
    QCOMPARE(left.size(), size_t(2));
    QCOMPARE(right.size(), size_t(2));
    QVERIFY(Helper::isNear(left[1], QPointF(200, 100)));
    QVERIFY(Helper::isNear(right[0], QPointF(300, 200)));
    QVERIFY(Helper::isNear(right[1], QPointF(300, 300)));
}

void MarkupTrimTest::trimRectangleAndCircle()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(100, 100, 200, 100), 2.0, Qt::yellow, Qt::red, "Author", "Rectangle", "");
    builder.updateAnnotationAppearanceStreams(square);
    const PDFObjectReference edge = Helper::addLine(builder, page, QPointF(180, 50), QPointF(180, 250));

    const PDFMarkupTrim::Result result = Helper::trimAt(builder, square, { edge }, PDFMarkupTrim::getMarkup(builder.getStorage(), square).paths.front().points[1] + QPointF(0, 40));
    QVERIFY(result.isChanged);
    QCOMPARE(result.markups, std::vector<PDFObjectReference>{ square });

    // The right side is gone, the left part is an open line without a fill
    const PDFAnnotationPtr annotation = Helper::parse(builder, square);
    QCOMPARE(annotation->getType(), AnnotationType::Polyline);
    const std::vector<QPointF> vertices = Helper::vertices(builder, square);
    QCOMPARE(vertices.size(), size_t(4));
    QVERIFY(std::abs(vertices.front().x() - 180.0) < 0.01);
    QVERIFY(std::abs(vertices.back().x() - 180.0) < 0.01);
    QVERIFY(std::abs(vertices[1].x() - vertices[2].x()) < 0.01);
    QVERIFY(annotation->getRectangle().right() < 200.0);
    QVERIFY(!builder.getDictionaryFromObject(builder.getObjectByReference(square))->hasKey("IC"));
    QCOMPARE(annotation->getBorder().getWidth(), 2.0);

    // Upper half of a circle
    const PDFObjectReference circle = builder.createAnnotationCircle(page, QRectF(400, 400, 100, 100), 1.0, QColor(), Qt::red, "Author", "Circle", "");
    builder.updateAnnotationAppearanceStreams(circle);
    const PDFObjectReference horizontal = Helper::addLine(builder, page, QPointF(350, 450), QPointF(550, 450));
    const PDFMarkupTrim::Path circlePath = PDFMarkupTrim::getMarkup(builder.getStorage(), circle).paths.front();
    const QPointF bottom = *std::min_element(circlePath.points.cbegin(), circlePath.points.cend(), [](const QPointF& a, const QPointF& b) { return a.y() < b.y(); });
    QVERIFY(Helper::trimAt(builder, circle, { horizontal }, bottom).isChanged);
    QCOMPARE(Helper::parse(builder, circle)->getType(), AnnotationType::Polyline);
    for (const QPointF& point : Helper::vertices(builder, circle))
    {
        QVERIFY(point.y() > 449.9);
        QVERIFY(std::abs(QLineF(point, QPointF(450, 450)).length() - 50.0) < 1.5);
    }
}

void MarkupTrimTest::trimFreehandDrawing()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    Polygons strokes;
    strokes.push_back(QPolygonF() << QPointF(100, 100) << QPointF(200, 105) << QPointF(300, 100));
    strokes.push_back(QPolygonF() << QPointF(100, 300) << QPointF(300, 300));
    const PDFObjectReference ink = builder.createAnnotationInk(page, strokes, 2.0, Qt::red, "Author", "Drawing", "");
    builder.updateAnnotationAppearanceStreams(ink);
    const PDFObjectReference first = Helper::addLine(builder, page, QPointF(150, 50), QPointF(150, 150));
    const PDFObjectReference second = Helper::addLine(builder, page, QPointF(250, 50), QPointF(250, 150));

    // The first stroke becomes two strokes of the same markup, the second one stays
    const PDFMarkupTrim::Result result = Helper::trimAt(builder, ink, { first, second }, QPointF(200, 105));
    QVERIFY(result.isChanged);
    QCOMPARE(result.markups, std::vector<PDFObjectReference>{ ink });
    const PDFAnnotationManipulator::Parts parts = PDFAnnotationManipulator::getParts(builder.getStorage(), ink);
    QCOMPARE(parts.shapes.size(), size_t(3));
    int secondStrokes = 0;
    for (const QPolygonF& stroke : parts.shapes)
    {
        secondStrokes += std::abs(stroke.front().y() - 300.0) < 0.01 ? 1 : 0;
        for (const QPointF& point : stroke)
        {
            QVERIFY(point.y() > 299.0 || point.x() < 150.01 || point.x() > 249.99);
        }
    }
    QCOMPARE(secondStrokes, 1);
}

void MarkupTrimTest::trimWholeMarkup()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference line = Helper::addLine(builder, page, QPointF(100, 100), QPointF(300, 100));
    const PDFMarkupTrim::Markup markup = PDFMarkupTrim::getMarkup(builder.getStorage(), line);
    const PDFMarkupTrim::Result result = PDFMarkupTrim::trim(&builder, markup, { PDFMarkupTrim::getWholePiece(markup.paths.front()) }, { });
    QVERIFY(result.isChanged);
    QVERIFY(result.isRemoved);
    QVERIFY(result.markups.empty());
    QVERIFY(Helper::annotations(builder, page).empty());

    // Nothing is changed without a piece
    const PDFObjectReference other = Helper::addLine(builder, page, QPointF(100, 100), QPointF(300, 100));
    QVERIFY(!PDFMarkupTrim::trim(&builder, PDFMarkupTrim::getMarkup(builder.getStorage(), other), { }, { }).isChanged);
}

void MarkupTrimTest::trimMeasuredLength()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    QPolygonF points;
    points << QPointF(100, 100) << QPointF(300, 100) << QPointF(300, 300) << QPointF(500, 300);
    const PDFObjectReference length = Helper::addLength(builder, page, points, "600 ft");
    const PDFObjectReference edge = Helper::addLine(builder, page, QPointF(400, 250), QPointF(400, 350));
    const PDFObjectReference secondEdge = Helper::addLine(builder, page, QPointF(250, 50), QPointF(250, 150));
    const PDFObjectReference thirdEdge = Helper::addLine(builder, page, QPointF(280, 200), QPointF(320, 200));

    auto lengths = [&builder]()
    {
        std::vector<PDFReal> result;
        const PDFDocument document = builder.build();
        for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&document))
        {
            if (item.hasLength())
            {
                result.push_back(item.length);
            }
        }
        return result;
    };
    QCOMPARE(lengths(), std::vector<PDFReal>{ 600.0 });

    QVERIFY(Helper::trimAt(builder, length, { edge }, QPointF(450, 300)).isChanged);
    QCOMPARE(Helper::parse(builder, length)->getContents(), QString("500 ft"));

    // The middle: 100 ft around the corner and 50 ft are removed, the second part has three points
    // and it is still a length, not an angle
    const PDFMarkupTrim::Result result = Helper::trimAt(builder, length, { secondEdge, thirdEdge }, QPointF(290, 100));
    QCOMPARE(result.markups.size(), size_t(2));
    QCOMPARE(Helper::parse(builder, result.markups[0])->getContents(), QString("150 ft"));
    QCOMPARE(Helper::vertices(builder, result.markups[1]).size(), size_t(3));
    QCOMPARE(Helper::parse(builder, result.markups[1])->getContents(), QString("200 ft"));
    QVERIFY(!PDFAnnotationManipulator::isAngularMeasurement(Helper::parse(builder, result.markups[1]).get()));
    QCOMPARE(lengths(), (std::vector<PDFReal>{ 150.0, 200.0 }));
}

void MarkupTrimTest::trimMeasuredArc()
{
    // A measured arc is a path with a curve: a half of a circle with the radius 100
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    QPolygonF points;
    points << QPointF(200, 300) << QPointF(300, 400) << QPointF(400, 300);
    const PDFObjectReference arc = Helper::addLength(builder, page, points, "314.16 ft");

    const QPainterPath path = PDFGeometryUtils::createArcPath(QPointF(300, 300), 100.0, M_PI, -M_PI);
    PDFObjectFactory factory;
    factory.beginArray();
    for (int i = 0; i < path.elementCount(); ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (element.isCurveTo())
        {
            factory << std::vector<PDFReal>{ element.x, element.y, path.elementAt(i + 1).x, path.elementAt(i + 1).y, path.elementAt(i + 2).x, path.elementAt(i + 2).y };
            i += 2;
        }
        else
        {
            factory << std::vector<PDFReal>{ element.x, element.y };
        }
    }
    factory.endArray();
    builder.mergeTo(arc, Helper::dictionary({ { "Path", factory.takeObject() },
                                              { PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY, Helper::name(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH) } }));

    const PDFMarkupTrim::Markup markup = PDFMarkupTrim::getMarkup(builder.getStorage(), arc);
    QCOMPARE(markup.kind, PDFMarkupTrim::Kind::Polyline);
    QVERIFY(!markup.isExtendable);

    const PDFObjectReference edge = Helper::addLine(builder, page, QPointF(300, 350), QPointF(300, 450));
    QVERIFY(Helper::trimAt(builder, arc, { edge }, QPointF(400, 301)).isChanged);

    // A quarter of the circle is left
    const std::vector<QPointF> vertices = Helper::vertices(builder, arc);
    QVERIFY(vertices.size() > 5);
    QVERIFY(Helper::isNear(vertices.front(), QPointF(200, 300)));
    QVERIFY(Helper::isNear(vertices.back(), QPointF(300, 400), 0.1));
    const QString contents = Helper::parse(builder, arc)->getContents();
    QVERIFY2(std::abs(QString(contents).remove(" ft").toDouble() - 157.08) < 0.2, qPrintable(contents));
}

void MarkupTrimTest::trimRunKeepsQuantities()
{
    // A conduit run with a homerun is split: the homerun and the numbers of a summed
    // column stay with the first part, the circuit is on both of them
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference run = Helper::addLength(builder, page, QPolygonF() << QPointF(100, 100) << QPointF(300, 100), "200 ft");
    const PDFObjectReference first = Helper::addLine(builder, page, QPointF(150, 50), QPointF(150, 150));
    const PDFObjectReference second = Helper::addLine(builder, page, QPointF(250, 50), QPointF(250, 150));

    PDFMarkupColumn extraColumn;
    extraColumn.id = "C1";
    extraColumn.name = "Extra Feet";
    extraColumn.type = PDFMarkupColumnType::Number;
    extraColumn.total = PDFMarkupColumnTotal::Sum;
    PDFMarkupColumnSet::setColumns(&builder, { extraColumn });
    PDFMarkupColumnSet::setValue(&builder, run, extraColumn.id, "10");
    PDFDocument document = builder.build();
    {
        PDFDocumentBuilder itemBuilder(&document);
        QCOMPARE(PDFTakeoffItems::assignItem(&itemBuilder, &document, { run }, PDFTakeoffRuns::createRunItem("Conduit", QString())).size(), size_t(1));
        document = itemBuilder.build();
    }
    {
        PDFDocumentBuilder inputsBuilder(&document);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputsBuilder, &document, { run }, { { "Homerun", "1", QString(), QStringList() },
                                                                                { "Homerun Length", "50", QString(), QStringList() },
                                                                                { "Circuit", "7", QString(), QStringList() } }), 1);
        document = inputsBuilder.build();
    }

    PDFDocumentBuilder trimBuilder(&document);
    const PDFMarkupTrim::Result result = Helper::trimAt(trimBuilder, run, { first, second }, QPointF(200, 100), PDFMarkupColumnSet::getColumns(&document));
    QCOMPARE(result.markups.size(), size_t(2));
    document = Helper::writeAndRead(trimBuilder.build());

    std::vector<PDFTakeoffRuns::RunValues> runs;
    std::vector<QString> extraFeet;
    for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&document))
    {
        if (item.hasLength())
        {
            runs.push_back(PDFTakeoffRuns::getRunValues(item));
            const PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(&document.getStorage(), item.annotation);
            extraFeet.push_back(values.count("C1") ? values.at("C1") : QString());
        }
    }
    QCOMPARE(runs.size(), size_t(2));
    QVERIFY(runs[0].homerun);
    QVERIFY(!runs[1].homerun);
    QCOMPARE(runs[0].measuredLength, 50.0);
    QCOMPARE(runs[1].measuredLength, 50.0);
    QCOMPARE(runs[0].circuit, QString("7"));
    QCOMPARE(runs[1].circuit, QString("7"));
    QCOMPARE(extraFeet[0], QString("10"));
    QCOMPARE(extraFeet[1], QString("0"));
}

void MarkupTrimTest::trimDimensionLine()
{
    // The dimension line is drawn 20 units above the measured points, it is trimmed where it is drawn
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference line = Helper::addLine(builder, page, QPointF(100, 100), QPointF(300, 100), AnnotationLineEnding::ClosedArrow, AnnotationLineEnding::ClosedArrow);
    builder.mergeTo(line, Helper::dictionary({ { "IT", Helper::name("LineDimension") }, { "Measure", Helper::measure() }, { "LL", PDFObject::createReal(20.0) },
                                               { "Contents", PDFObject::createString("200 ft") } }));
    builder.updateAnnotationAppearanceStreams(line);
    const PDFObjectReference edge = Helper::addLine(builder, page, QPointF(200, 110), QPointF(200, 150));

    const PDFMarkupTrim::Markup markup = PDFMarkupTrim::getMarkup(builder.getStorage(), line);
    QCOMPARE(markup.kind, PDFMarkupTrim::Kind::Line);
    QVERIFY(Helper::isNear(markup.paths.front().points.front(), QPointF(100, 120)));

    QVERIFY(Helper::trimAt(builder, line, { edge }, QPointF(250, 120)).isChanged);
    QVERIFY(Helper::isNear(Helper::line(builder, line).p1(), QPointF(100, 100)));
    QVERIFY(Helper::isNear(Helper::line(builder, line).p2(), QPointF(200, 100)));

    // The measured value follows, and the dimension line keeps both of its arrows
    const PDFAnnotationPtr annotation = Helper::parse(builder, line);
    QCOMPARE(annotation->getContents(), QString("100 ft"));
    QCOMPARE(dynamic_cast<const PDFLineAnnotation*>(annotation.get())->getEndLineEnding(), AnnotationLineEnding::ClosedArrow);
}

void MarkupTrimTest::extendMarkups()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 800, 800));
    const PDFObjectReference line = Helper::addLine(builder, page, QPointF(100, 100), QPointF(200, 100), AnnotationLineEnding::None, AnnotationLineEnding::OpenArrow);
    const PDFObjectReference length = Helper::addLength(builder, page, QPolygonF() << QPointF(100, 200) << QPointF(200, 200), "100 ft");
    const PDFObjectReference edge = Helper::addLine(builder, page, QPointF(300, 50), QPointF(300, 250));
    const PDFMarkupTrim::Path edgePath = PDFMarkupTrim::getMarkup(builder.getStorage(), edge).paths.front();

    for (const PDFObjectReference reference : { line, length })
    {
        const PDFMarkupTrim::Markup markup = PDFMarkupTrim::getMarkup(builder.getStorage(), reference);
        const std::optional<PDFMarkupTrim::Extension> extension = PDFMarkupTrim::findExtension(markup.paths.front(), 90.0, { &edgePath });
        QVERIFY(extension);
        QVERIFY(PDFMarkupTrim::extend(&builder, markup, *extension));
    }

    QVERIFY(Helper::isNear(Helper::line(builder, line).p2(), QPointF(300, 100)));
    const PDFAnnotationPtr annotation = Helper::parse(builder, line);
    QCOMPARE(dynamic_cast<const PDFLineAnnotation*>(annotation.get())->getEndLineEnding(), AnnotationLineEnding::OpenArrow);
    QVERIFY(Helper::isNear(Helper::vertices(builder, length).back(), QPointF(300, 200)));
    QCOMPARE(Helper::parse(builder, length)->getContents(), QString("200 ft"));
}

QTEST_MAIN(MarkupTrimTest)

#include "tst_markuptrimtest.moc"
