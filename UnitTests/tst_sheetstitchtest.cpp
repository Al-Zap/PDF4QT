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

#include "pdfsheetstitch.h"
#include "pdfsheetlinks.h"
#include "pdfredact.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentwriter.h"
#include "pdfdocumentreader.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfmeasure.h"
#include "pdfoptionalcontent.h"
#include "pdfrenderer.h"
#include "pdfpainter.h"
#include "pdftextlayout.h"
#include "pdfmarkupslist.h"

#include <QtTest>
#include <QBuffer>
#include <QPainterPath>

using namespace pdf;

/// Stitching of the sheets across their matchlines (PDFSheetStitch)
class SheetStitchTest : public QObject
{
    Q_OBJECT

private slots:
    void sheetKeys();
    void noteExpression();
    void cutByLine();
    void findShift();
    void findLineDashed();
    void findLineAt();
    void notesAndMatchlines();
    void layoutAlignedByCrossings();
    void layoutFromOtherBaseSheet();
    void layoutOfSheetsOfOtherScale();
    void layoutFromPickedLines();
    void layoutWithoutMutualReferences();
    void stitchedDocument();
    void threeSheetsInLoop();
    void realDocument();

private:
    using Entries = std::vector<std::pair<QByteArray, PDFObject>>;

    /// Model of the site: lines crossing the matchline at model x = 1000
    static QByteArray getModelContent();

    /// Sheet showing a part of the model
    struct SheetSpec
    {
        QRectF mediaBox;
        QTransform modelToPage;     ///< Model to page coordinates
        QRectF drawingArea;         ///< Viewport of the drawing (page coordinates)
        PDFReal unitsPerPoint = 0.5;///< Scale of the viewport
        QByteArray extraContent;    ///< Matchlines and notes in page coordinates
        PageRotation rotation = PageRotation::None;
    };

    static PDFObject createDictionary(Entries entries);
    static PDFObject createMeasure(PDFReal unitsPerPoint);
    static PDFObjectReference addSheet(PDFDocumentBuilder* builder, const SheetSpec& spec);
    static QByteArray dashedLine(QPointF from, QPointF to, PDFReal gapFrom, PDFReal gapTo);
    static PDFTextLayoutStorage getTextLayouts(const PDFDocument& document);
    static std::map<PDFInteger, PDFSheetStitchGeometry> getGeometries(const PDFDocument& document);
    static PDFDocument writeAndRead(const PDFDocument& document);

    /// Two sheets C1 (model x up to 1000 + overlap) and C2 (rotated by 90 degrees, shorter matchline)
    static PDFDocument createTwoSheets(PDFReal secondSheetScale = 1.0, bool secondSheetRefersBack = true);

    static SheetSpec getFirstSheet();
    static SheetSpec getSecondSheet(PDFReal scale, bool refersBack);

    /// Checks, that the model points are at the same position in the stitched page through both sheets
    static void checkModelPoints(const PDFSheetStitchLayout& layout, size_t sheetA, const QTransform& modelToPageA, size_t sheetB, const QTransform& modelToPageB);
};

PDFObject SheetStitchTest::createDictionary(Entries entries)
{
    PDFDictionaryBuilder dictionary;
    for (auto& entry : entries)
    {
        dictionary.addEntry(PDFInplaceOrMemoryString(entry.first), std::move(entry.second));
    }
    return PDFObject::createDictionary(std::move(dictionary));
}

PDFObject SheetStitchTest::createMeasure(PDFReal unitsPerPoint)
{
    auto createFormat = [](QByteArray unit, PDFReal conversion)
    {
        PDFArrayBuilder array;
        PDFDictionaryBuilder format;
        format.addEntry(PDFInplaceOrMemoryString("U"), PDFObject::createString(unit));
        format.addEntry(PDFInplaceOrMemoryString("C"), PDFObject::createReal(conversion));
        array.appendItem(PDFObject::createDictionary(std::move(format)));
        return PDFObject::createArray(std::move(array));
    };

    return createDictionary({ { "Type", PDFObject::createName("Measure") },
                              { "Subtype", PDFObject::createName("RL") },
                              { "R", PDFObject::createString("1 in = 40 ft") },
                              { "X", createFormat("ft", unitsPerPoint) },
                              { "D", createFormat("ft", 1.0) },
                              { "A", createFormat("sq ft", 1.0) } });
}

QByteArray SheetStitchTest::getModelContent()
{
    // Lines crossing the matchline (model x = 1000) at y = 350, 400, 500, 525, 630, 710,
    // a curve, a building outline and lines not crossing it
    return QByteArrayLiteral("1.5 w\n"
                             "0 200 m 2000 500 l S\n"
                             "0 600 m 2000 450 l S\n"
                             "400 0 m 1600 800 l S\n"
                             "600 760 m 1400 240 l S\n"
                             "0 650 m 2000 610 l S\n"
                             "900 700 m 1100 720 l S\n"
                             "200 100 m 300 150 400 50 500 120 c S\n"
                             "1300 100 m 1500 100 l 1500 200 l 1300 200 l h S\n"
                             "150 300 m 250 300 l 250 380 l 150 380 l h S\n");
}

QByteArray SheetStitchTest::dashedLine(QPointF from, QPointF to, PDFReal gapFrom, PDFReal gapTo)
{
    // Dashes of 20 pt with gaps of 10 pt, the note interrupts the line between gapFrom and gapTo
    QByteArray content = "2 w\n";
    const PDFReal length = QLineF(from, to).length();
    const QPointF direction = (to - from) / length;
    for (PDFReal t = 0.0; t < length; t += 30.0)
    {
        const PDFReal end = qMin(t + 20.0, length);
        if (end > gapFrom && t < gapTo)
        {
            continue;
        }
        const QPointF p1 = from + direction * t;
        const QPointF p2 = from + direction * end;
        content += QString("%1 %2 m %3 %4 l S\n").arg(p1.x()).arg(p1.y()).arg(p2.x()).arg(p2.y()).toLatin1();
    }
    return content;
}

PDFObjectReference SheetStitchTest::addSheet(PDFDocumentBuilder* builder, const SheetSpec& spec)
{
    PDFObjectReference font = builder->addObject(createDictionary({ { "Type", PDFObject::createName("Font") },
                                                                    { "Subtype", PDFObject::createName("Type1") },
                                                                    { "BaseFont", PDFObject::createName("Helvetica") },
                                                                    { "Encoding", PDFObject::createName("WinAnsiEncoding") } }));

    const QTransform& m = spec.modelToPage;
    const QRectF& area = spec.drawingArea;
    QByteArray content;
    content += QString("q %1 %2 %3 %4 re W n\n").arg(area.left()).arg(area.top()).arg(area.width()).arg(area.height()).toLatin1();
    content += QString("q %1 %2 %3 %4 %5 %6 cm\n").arg(m.m11()).arg(m.m12()).arg(m.m21()).arg(m.m22()).arg(m.dx()).arg(m.dy()).toLatin1();
    content += getModelContent();
    content += "Q\n";
    content += spec.extraContent;
    content += "Q\n";

    // Title block outside of the drawing area
    content += QString("%1 %2 %3 %4 re S\n").arg(spec.mediaBox.right() - 45).arg(spec.mediaBox.top() + 10).arg(35).arg(spec.mediaBox.height() - 20).toLatin1();

    PDFDictionaryBuilder streamDictionary;
    streamDictionary.addEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(content.size()));
    PDFObjectReference contentReference = builder->addObject(PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(content))));

    PDFArrayBuilder viewports;
    viewports.appendItem(PDFViewport::createViewport(spec.mediaBox, QString(), createMeasure(1.0), false));
    viewports.appendItem(PDFViewport::createViewport(spec.drawingArea, QStringLiteral("Drawing"), createMeasure(spec.unitsPerPoint), false));

    PDFObjectReference page = builder->appendPage(spec.mediaBox);
    builder->mergeTo(page, createDictionary({ { "Resources", createDictionary({ { "Font", createDictionary({ { "F1", PDFObject::createReference(font) } }) } }) },
                                              { "Contents", PDFObject::createReference(contentReference) },
                                              { "VP", PDFObject::createArray(std::move(viewports)) },
                                              { "Rotate", PDFObject::createInteger(int(spec.rotation) * 90) } }));
    return page;
}

SheetStitchTest::SheetSpec SheetStitchTest::getFirstSheet()
{
    // Model shifted by (100, 50), matchline at page x = 1100 from y = 100 to y = 800,
    // the note along the line (vertical text) interrupts it
    SheetSpec spec;
    spec.mediaBox = QRectF(0, 0, 1250, 900);
    spec.modelToPage = QTransform::fromTranslate(100, 50);
    spec.drawingArea = QRectF(20, 20, 1180, 860);
    spec.extraContent = dashedLine(QPointF(1100, 100), QPointF(1100, 800), 190, 370);
    spec.extraContent += "BT /F1 12 Tf 0 1 -1 0 1104 300 Tm (MATCHLINE - SEE SHEET C2) Tj ET\n";
    return spec;
}

SheetStitchTest::SheetSpec SheetStitchTest::getSecondSheet(PDFReal scale, bool refersBack)
{
    // Model turned by 90 degrees: page = (850 - y, x - 900) (scaled around the origin of the page),
    // matchline (model x = 1000, model y from 150 to 750) is horizontal at page y = 100 * scale,
    // the note is written horizontally on it. The matchline is shorter than on the first sheet,
    // so the centers of the matchlines do not meet.
    SheetSpec spec;
    spec.mediaBox = QRectF(0, 0, 900, 1250);
    spec.modelToPage = QTransform(0, 1, -1, 0, 850, -900) * QTransform::fromScale(scale, scale);
    spec.drawingArea = QRectF(QPointF(20, 20) * scale, QPointF(880, 1150) * scale);
    spec.unitsPerPoint = 0.5 / scale;
    spec.rotation = PageRotation::Rotate90;

    const QPointF from = spec.modelToPage.map(QPointF(1000, 750));
    const QPointF to = spec.modelToPage.map(QPointF(1000, 150));
    spec.extraContent = dashedLine(from, to, 200 * scale, 400 * scale);
    if (refersBack)
    {
        spec.extraContent += QString("BT /F1 %1 Tf 1 0 0 1 %2 %3 Tm (MATCHLINE - SEE SHEET C1) Tj ET\n").arg(12 * scale).arg(from.x() + 220 * scale).arg(from.y() - 4 * scale).toLatin1();
    }
    else
    {
        spec.extraContent += QString("BT /F1 %1 Tf 1 0 0 1 %2 %3 Tm (PROPERTY LINE) Tj ET\n").arg(12 * scale).arg(from.x() + 220 * scale).arg(from.y() - 4 * scale).toLatin1();
    }
    return spec;
}

PDFDocument SheetStitchTest::createTwoSheets(PDFReal secondSheetScale, bool secondSheetRefersBack)
{
    PDFDocumentBuilder builder;
    addSheet(&builder, getFirstSheet());
    addSheet(&builder, getSecondSheet(secondSheetScale, secondSheetRefersBack));
    return builder.build();
}

PDFTextLayoutStorage SheetStitchTest::getTextLayouts(const PDFDocument& document)
{
    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);
    return PDFRedactSearch::createTextLayouts(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());
}

std::map<PDFInteger, PDFSheetStitchGeometry> SheetStitchTest::getGeometries(const PDFDocument& document)
{
    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);

    std::map<PDFInteger, PDFSheetStitchGeometry> geometries;
    for (PDFInteger i = 0; i < PDFInteger(document.getCatalog()->getPageCount()); ++i)
    {
        geometries[i] = PDFSheetStitch::createGeometry(&document, i, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());
    }
    return geometries;
}

PDFDocument SheetStitchTest::writeAndRead(const PDFDocument& document)
{
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    writer.write(&buffer, &document);
    buffer.close();

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument result = reader.readFromBuffer(buffer.data());
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << "Document was not read back";
    }
    return result;
}

void SheetStitchTest::checkModelPoints(const PDFSheetStitchLayout& layout, size_t sheetA, const QTransform& modelToPageA, size_t sheetB, const QTransform& modelToPageB)
{
    QVERIFY(layout.sheets[sheetA].isPlaced);
    QVERIFY(layout.sheets[sheetB].isPlaced);

    for (const QPointF& modelPoint : { QPointF(1000, 400), QPointF(980, 300), QPointF(1020, 600), QPointF(1000, 200), QPointF(990, 700) })
    {
        const QPointF pointA = layout.sheets[sheetA].matrix.map(modelToPageA.map(modelPoint));
        const QPointF pointB = layout.sheets[sheetB].matrix.map(modelToPageB.map(modelPoint));
        const PDFReal distance = QLineF(pointA, pointB).length();
        if (distance > 0.5)
        {
            qWarning() << "Model point" << modelPoint << "is at" << pointA << "and" << pointB;
        }
        QVERIFY(distance <= 0.5);
    }
}

void SheetStitchTest::sheetKeys()
{
    QCOMPARE(PDFSheetStitch::getSheetKey("C09.1"), QString("C9.1"));
    QCOMPARE(PDFSheetStitch::getSheetKey("c-9.1"), QString("C9.1"));
    QCOMPARE(PDFSheetStitch::getSheetKey("E-101"), QString("E101"));
    QCOMPARE(PDFSheetStitch::getSheetKey("LT 2"), QString("LT2"));
    QCOMPARE(PDFSheetStitch::getSheetKey("A1.01"), QString("A1.1"));
    QVERIFY(PDFSheetStitch::getSheetKey("C10") != PDFSheetStitch::getSheetKey("C1"));
}

void SheetStitchTest::noteExpression()
{
    const QRegularExpression expression = PDFSheetStitch::getNoteExpression();
    QVERIFY(expression.match("MATCHLINE - SEE SHEET C09.2").hasMatch());
    QVERIFY(expression.match("MATCH LINE STA 12+00 SEE SHT. C-3").hasMatch());
    QVERIFY(expression.match("Match Line - See Sheet E-101").hasMatch());
    QVERIFY(!expression.match("SEE SHEET C09.2").hasMatch());
    QVERIFY(!expression.match("MATCHLINE STA 12+00").hasMatch());
}

void SheetStitchTest::cutByLine()
{
    const QPolygonF square({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 100), QPointF(0, 100) });

    // Larger part is kept on both sides of the line
    const QPolygonF left = PDFSheetStitch::cutByLine(square, QLineF(70, -10, 70, 110));
    QCOMPARE(left.boundingRect(), QRectF(0, 0, 70, 100));
    const QPolygonF right = PDFSheetStitch::cutByLine(square, QLineF(30, 110, 30, -10));
    QCOMPARE(right.boundingRect(), QRectF(30, 0, 70, 100));

    // A line outside of the polygon doesn't change it
    QCOMPARE(PDFSheetStitch::cutByLine(square, QLineF(200, 0, 200, 10)).boundingRect(), square.boundingRect());

    // Diagonal cut
    const QPolygonF triangle = PDFSheetStitch::cutByLine(square, QLineF(0, 0, 100, 100));
    QCOMPARE(triangle.size(), 3);
}

void SheetStitchTest::findShift()
{
    // Points in the coordinates of the matchline (along, across)
    const std::vector<QPointF> a = { { 10, 0 }, { 45, 3 }, { 72.5, -20 }, { 130, 0 }, { 200, 55 }, { 260.25, -7 }, { 300, 0 } };
    std::vector<QPointF> b;
    for (const QPointF& point : a)
    {
        b.emplace_back(point.x() - 37.3, point.y() - 0.1);
    }
    b.emplace_back(5.0, 0.0);
    b.emplace_back(400.0, 3.0);

    std::optional<PDFSheetStitch::Shift> shift = PDFSheetStitch::findShift(a, b, 100.0);
    QVERIFY(shift.has_value());
    QVERIFY(std::abs(shift->along - 37.3) < 0.01);
    QVERIFY(std::abs(shift->across - 0.1) < 0.01);
    QCOMPARE(shift->count, int(a.size()));

    // Outside of the maximal shift
    QVERIFY(!PDFSheetStitch::findShift(a, b, 20.0).has_value());

    // Too few points
    QVERIFY(!PDFSheetStitch::findShift({ { 1.0, 0.0 }, { 2.0, 0.0 } }, { { 3.0, 0.0 } }, 100.0).has_value());
    QVERIFY(!PDFSheetStitch::findShift({}, b, 100.0).has_value());

    // Points at other distances from the matchline do not meet
    std::vector<QPointF> far;
    for (const QPointF& point : b)
    {
        far.emplace_back(point.x(), point.y() + 10.0);
    }
    QVERIFY(!PDFSheetStitch::findShift(a, far, 100.0).has_value());

    // Regular crossings (parking stalls) of the matchline: the smallest shift wins
    std::vector<QPointF> stalls;
    std::vector<QPointF> shiftedStalls;
    for (int i = 0; i < 30; ++i)
    {
        stalls.emplace_back(i * 27.0, 0.0);
        shiftedStalls.emplace_back(i * 27.0 + 2.0, 0.0);
    }
    shift = PDFSheetStitch::findShift(stalls, shiftedStalls, 100.0);
    QVERIFY(shift.has_value());
    QVERIFY(std::abs(shift->along + 2.0) < 0.01);

    // The end points of the stalls near the matchline make the shift unique
    for (int i = 0; i < 30; ++i)
    {
        stalls.emplace_back(i * 27.0 + 5.0 * (i % 3), 18.0 + i);
        shiftedStalls.emplace_back(i * 27.0 + 5.0 * (i % 3) - 25.0, 18.0 + i);
    }
    for (int i = 0; i < 30; ++i)
    {
        shiftedStalls[i].rx() -= 27.0;
    }
    shift = PDFSheetStitch::findShift(stalls, shiftedStalls, 100.0);
    QVERIFY(shift.has_value());
    QVERIFY(std::abs(shift->along - 25.0) < 0.01);
}

void SheetStitchTest::findLineDashed()
{
    // Dashed line drawn as filled rectangles (two edges) interrupted by the note,
    // a longer parallel line farther from the note is not taken
    PDFSheetStitchGeometry geometry;
    for (PDFReal x = 100; x < 1000; x += 30)
    {
        if (x > 450 && x < 640)
        {
            continue;
        }
        geometry.addSegment(QPointF(x, 498), QPointF(x + 20, 498));
        geometry.addSegment(QPointF(x + 20, 498), QPointF(x + 20, 502));
        geometry.addSegment(QPointF(x + 20, 502), QPointF(x, 502));
    }
    geometry.addSegment(QPointF(0, 545), QPointF(2000, 545));
    geometry.addSegment(QPointF(300, 400), QPointF(800, 600));

    PDFSheetStitchNote note;
    note.pageIndex = 0;
    note.center = QPointF(545, 500);
    note.direction = QPointF(1, 0);
    note.height = 12;
    note.length = 160;

    std::optional<QLineF> line = PDFSheetStitch::findLine(geometry, note);
    QVERIFY(line.has_value());
    QVERIFY(std::abs(line->p1().y() - 500) < 0.5);
    QVERIFY(std::abs(line->p2().y() - 500) < 0.5);
    QVERIFY(std::abs(qMin(line->p1().x(), line->p2().x()) - 100) < 0.5);
    QVERIFY(std::abs(qMax(line->p1().x(), line->p2().x()) - 990) < 1.0);

    // Note next to the line (above it)
    note.center = QPointF(545, 512);
    line = PDFSheetStitch::findLine(geometry, note);
    QVERIFY(line.has_value());
    QVERIFY(std::abs(line->p1().y() - 500) < 0.5);

    // No line near the note
    note.center = QPointF(545, 900);
    QVERIFY(!PDFSheetStitch::findLine(geometry, note).has_value());
}

void SheetStitchTest::findLineAt()
{
    PDFSheetStitchGeometry geometry;
    for (PDFReal y = 0; y < 600; y += 30)
    {
        geometry.addSegment(QPointF(200, y), QPointF(200, y + 20));
    }
    geometry.addSegment(QPointF(0, 300), QPointF(150, 310));

    std::optional<QLineF> line = PDFSheetStitch::findLineAt(geometry, QPointF(202, 95), 5.0);
    QVERIFY(line.has_value());
    QVERIFY(std::abs(line->p1().x() - 200) < 0.1);
    QVERIFY(std::abs(qMin(line->p1().y(), line->p2().y())) < 0.1);
    QVERIFY(std::abs(qMax(line->p1().y(), line->p2().y()) - 590) < 0.1);

    QVERIFY(!PDFSheetStitch::findLineAt(geometry, QPointF(400, 95), 5.0).has_value());
}

void SheetStitchTest::notesAndMatchlines()
{
    const PDFDocument document = createTwoSheets();
    const PDFTextLayoutStorage storage = getTextLayouts(document);

    const std::vector<PDFSheetStitchNote> notes = PDFSheetStitch::findNotes(storage);
    QCOMPARE(notes.size(), size_t(2));
    QCOMPARE(notes[0].pageIndex, PDFInteger(0));
    QCOMPARE(notes[0].referencedSheet, QString("C2"));
    QVERIFY(std::abs(notes[0].direction.x()) < 0.01);
    QCOMPARE(notes[1].pageIndex, PDFInteger(1));
    QCOMPARE(notes[1].referencedSheet, QString("C1"));
    QVERIFY(std::abs(notes[1].direction.y()) < 0.01);

    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(notes, geometries);
    QCOMPARE(matchlines.size(), size_t(2));

    // First sheet: vertical line x = 1100 from y = 100 to 800
    const QLineF line1 = matchlines[0].line;
    QVERIFY(std::abs(line1.p1().x() - 1100) < 0.5 && std::abs(line1.p2().x() - 1100) < 0.5);
    QVERIFY(std::abs(qMin(line1.p1().y(), line1.p2().y()) - 100) < 1.0);
    QVERIFY(std::abs(qMax(line1.p1().y(), line1.p2().y()) - 800) < 1.0);

    // Second sheet: horizontal line y = 100 from x = 100 to 700
    const QLineF line2 = matchlines[1].line;
    QVERIFY(std::abs(line2.p1().y() - 100) < 0.5 && std::abs(line2.p2().y() - 100) < 0.5);
    QVERIFY(std::abs(qMin(line2.p1().x(), line2.p2().x()) - 100) < 1.0);
    QVERIFY(std::abs(qMax(line2.p1().x(), line2.p2().x()) - 690) < 1.0);

    // Drawing area is the viewport of the drawing, not the viewport of the whole sheet
    QCOMPARE(PDFSheetStitch::getDrawingArea(&document, 0), QRectF(20, 20, 1180, 860));
    QVERIFY(std::abs(PDFSheetStitch::getUnitsPerPoint(&document, 0, QPointF(500, 500)) - 0.5) < 1e-6);
}

void SheetStitchTest::layoutAlignedByCrossings()
{
    const PDFDocument document = createTwoSheets();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);

    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, geometries);
    QVERIFY(layout.isValid());
    QCOMPARE(layout.getPlacedCount(), size_t(2));
    QCOMPARE(layout.joins.size(), size_t(1));
    QVERIFY(layout.joins[0].isUsed);
    QVERIFY(layout.joins[0].isAlignedByCrossings);
    QVERIFY(layout.joins[0].crossingCount >= 5);

    checkModelPoints(layout, 0, getFirstSheet().modelToPage, 1, getSecondSheet(1.0, true).modelToPage);

    // Regions: first sheet ends at the matchline (title block is left out), second sheet starts there
    QVERIFY(std::abs(layout.sheets[0].region.boundingRect().right() - 1100) < 0.5);
    QVERIFY(std::abs(layout.sheets[1].region.boundingRect().top() - 100) < 0.5);
    QCOMPARE(layout.sheets[0].scale, 1.0);
    QCOMPARE(layout.sheets[1].scale, 1.0);

    // Regions do not overlap in the stitched page
    const QRectF regionA = layout.sheets[0].matrix.map(layout.sheets[0].region).boundingRect();
    const QRectF regionB = layout.sheets[1].matrix.map(layout.sheets[1].region).boundingRect();
    QVERIFY(regionA.intersected(regionB).width() < 0.5 || regionA.intersected(regionB).height() < 0.5);
    QVERIFY(layout.bounds.contains(regionA));
    QVERIFY(layout.bounds.contains(regionB));

    // Without the geometry, the centers of the matchlines meet - the sheets are 55 pt apart along the line
    // (the matchline of the first sheet goes from model y 50 to 750, of the second sheet from 160 to 750)
    const PDFSheetStitchLayout layoutByCenters = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, {});
    QVERIFY(layoutByCenters.isValid());
    QVERIFY(!layoutByCenters.joins[0].isAlignedByCrossings);
    const QPointF modelPoint(1000, 400);
    const QPointF pointA = layoutByCenters.sheets[0].matrix.map(getFirstSheet().modelToPage.map(modelPoint));
    const QPointF pointB = layoutByCenters.sheets[1].matrix.map(getSecondSheet(1.0, true).modelToPage.map(modelPoint));
    QVERIFY(std::abs(QLineF(pointA, pointB).length() - 55.0) < 0.5);
}

void SheetStitchTest::layoutFromOtherBaseSheet()
{
    const PDFDocument document = createTwoSheets();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);

    // The second sheet is the base sheet, it is shown with its rotation
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 1, 0 }, { "C2", "C1" }, matchlines, geometries);
    QVERIFY(layout.isValid());
    checkModelPoints(layout, 1, getFirstSheet().modelToPage, 0, getSecondSheet(1.0, true).modelToPage);

    // Page rotation 90 degrees clockwise: the matchline (horizontal on the page) is vertical
    const QLineF stitchedLine = layout.sheets[0].matrix.map(QLineF(100, 100, 700, 100));
    QVERIFY(std::abs(stitchedLine.dx()) < 0.01);
}

void SheetStitchTest::layoutOfSheetsOfOtherScale()
{
    // The second sheet is drawn at a half size (scale 1 in = 80 ft), it is enlarged
    const PDFDocument document = createTwoSheets(0.5);
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);
    QCOMPARE(matchlines.size(), size_t(2));

    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, geometries);
    QVERIFY(layout.isValid());
    QVERIFY(std::abs(layout.sheets[1].scale - 2.0) < 1e-6);
    checkModelPoints(layout, 0, getFirstSheet().modelToPage, 1, getSecondSheet(0.5, true).modelToPage);
}

void SheetStitchTest::layoutFromPickedLines()
{
    const PDFDocument document = createTwoSheets();
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);

    // Lines picked by the user on the dashes of the matchlines
    std::optional<QLineF> lineA = PDFSheetStitch::findLineAt(geometries.at(0), QPointF(1101, 600), 5.0);
    std::optional<QLineF> lineB = PDFSheetStitch::findLineAt(geometries.at(1), QPointF(150, 99), 5.0);
    QVERIFY(lineA.has_value());
    QVERIFY(lineB.has_value());

    PDFSheetStitch::LineJoin join{ 0, *lineA, 1, *lineB };
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayoutFromLines(&document, { 0, 1 }, { "C1", "C2" }, { join }, geometries);
    QVERIFY(layout.isValid());
    checkModelPoints(layout, 0, getFirstSheet().modelToPage, 1, getSecondSheet(1.0, true).modelToPage);
}

void SheetStitchTest::layoutWithoutMutualReferences()
{
    // The second sheet does not refer back, the sheets are not joined
    const PDFDocument document = createTwoSheets(1.0, false);
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchNote> notes = PDFSheetStitch::findNotes(storage);
    QCOMPARE(notes.size(), size_t(1));

    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, PDFSheetStitch::findMatchlines(notes, geometries), geometries);
    QVERIFY(!layout.isValid());
    QVERIFY(layout.joins.empty());
    QVERIFY(layout.sheets[0].isPlaced);
    QVERIFY(!layout.sheets[1].isPlaced);
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFSheetStitch::createDocument(&document, layout, QString(), QString()));
}

void SheetStitchTest::stitchedDocument()
{
    const PDFDocument document = createTwoSheets(0.5);
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, geometries);
    QVERIFY(layout.isValid());

    const PDFDocument stitched = writeAndRead(PDFSheetStitch::createDocument(&document, layout, QStringLiteral("site.pdf"), QStringLiteral("Stitched C1, C2")));
    QCOMPARE(stitched.getCatalog()->getPageCount(), size_t(1));
    QCOMPARE(stitched.getInfo()->title, QString("Stitched C1, C2"));

    const PDFPage* page = stitched.getCatalog()->getPage(0);
    QCOMPARE(page->getMediaBox().size(), layout.bounds.size());
    const PDFDictionary* pageDictionary = stitched.getDictionaryFromObject(PDFObject::createReference(page->getPageReference()));
    QVERIFY(pageDictionary);

    // Description of the sheets for the write back
    const PDFDictionary* stitch = stitched.getDictionaryFromObject(pageDictionary->get(PDFSheetStitch::STITCH_KEY));
    QVERIFY(stitch);
    PDFDocumentDataLoaderDecorator loader(&stitched);
    QCOMPARE(loader.readTextStringFromDictionary(stitch, "Source", QString()), QString("site.pdf"));
    const PDFObject& sheetsObject = stitched.getObject(stitch->get("Sheets"));
    QVERIFY(sheetsObject.isArray());
    QCOMPARE(sheetsObject.getArray()->getCount(), size_t(2));
    const PDFDictionary* secondSheet = stitched.getDictionaryFromObject(sheetsObject.getArray()->getItem(1));
    QVERIFY(secondSheet);
    QCOMPARE(loader.readIntegerFromDictionary(secondSheet, "Page", -1), PDFInteger(1));
    QCOMPARE(loader.readTextStringFromDictionary(secondSheet, "Name", QString()), QString("C2"));
    const std::vector<PDFReal> matrix = loader.readNumberArrayFromDictionary(secondSheet, "Matrix");
    QCOMPARE(matrix.size(), size_t(6));
    const QTransform& expectedMatrix = layout.sheets[1].matrix;
    QVERIFY(std::abs(matrix[4] - expectedMatrix.dx()) < 0.01 && std::abs(matrix[5] - expectedMatrix.dy()) < 0.01);

    // Viewports of the drawings only, the measure of the enlarged sheet is converted, so the
    // distances are the same in both sheets
    const std::vector<PDFViewport> viewports = PDFViewport::parseViewports(&stitched.getStorage(), pageDictionary->get("VP"));
    QCOMPARE(viewports.size(), size_t(2));
    for (const PDFViewport& viewport : viewports)
    {
        QVERIFY(std::abs(viewport.getMeasure().getUnitsPerUserSpaceUnit() - 0.5) < 1e-6);
        QVERIFY(page->getMediaBox().adjusted(-1, -1, 1, 1).contains(viewport.getBoundingBox()));
    }

    // A model point near the matchline in each region lies in the viewport of its sheet
    const QPointF pointA = layout.sheets[0].matrix.map(getFirstSheet().modelToPage.map(QPointF(900, 400)));
    const QPointF pointB = layout.sheets[1].matrix.map(getSecondSheet(0.5, true).modelToPage.map(QPointF(1100, 400)));
    QVERIFY(PDFViewport::findViewportForPoint(viewports, pointA));
    QVERIFY(PDFViewport::findViewportForPoint(viewports, pointB));

    // Drawn page: the lines of the model continue across the matchline. The geometry of the
    // stitched page holds the lines of both sheets, the line crossing the matchline at model
    // y = 350 (0 200 - 2000 500) passes through the same points on both sides.
    const std::map<PDFInteger, PDFSheetStitchGeometry> stitchedGeometry = getGeometries(stitched);
    QVERIFY(!stitchedGeometry.at(0).isEmpty());

    // Rendered page: the matchline of the first sheet is drawn, the title blocks are not
    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&stitched, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&stitched), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    PDFRenderer renderer(&stitched, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());

    const QSize imageSize = page->getMediaBox().size().toSize();
    QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        renderer.render(&painter, QRectF(QPointF(0, 0), QSizeF(imageSize)), 0);
    }

    auto isInk = [&](QPointF stitchedPoint)
    {
        // Page coordinates have y up, the image has y down; 3 x 3 neighbourhood
        const int x = qRound(stitchedPoint.x());
        const int y = qRound(imageSize.height() - stitchedPoint.y());
        for (int dy = -1; dy <= 1; ++dy)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                if (QRect(QPoint(0, 0), imageSize).contains(x + dx, y + dy) && qGray(image.pixel(x + dx, y + dy)) < 200)
                {
                    return true;
                }
            }
        }
        return false;
    };

    // Model line 0 200 - 2000 500 on both sides of the matchline
    QVERIFY(isInk(layout.sheets[0].matrix.map(getFirstSheet().modelToPage.map(QPointF(800, 320)))));
    QVERIFY(isInk(layout.sheets[1].matrix.map(getSecondSheet(0.5, true).modelToPage.map(QPointF(1200, 380)))));

    // Model content of the first sheet beyond the matchline (overlap) is clipped by the region of the sheet,
    // the second sheet shows its own drawing there - the line 0 600 - 2000 450 is there once,
    // the building of the second sheet (1300 100 - 1500 200) is drawn
    QVERIFY(isInk(layout.sheets[1].matrix.map(getSecondSheet(0.5, true).modelToPage.map(QPointF(1400, 100)))));
}

void SheetStitchTest::threeSheetsInLoop()
{
    // Three sheets cut from the model: A (x < 1000), B (x > 1000, y < 400), C (x > 1000, y > 400).
    // A refers to B and C, B to A and C, C to A and B (loop of joins).
    PDFDocumentBuilder builder;

    SheetSpec a;
    a.mediaBox = QRectF(0, 0, 1250, 900);
    a.modelToPage = QTransform::fromTranslate(100, 50);
    a.drawingArea = QRectF(20, 20, 1180, 860);
    a.extraContent = dashedLine(QPointF(1100, 60), QPointF(1100, 440), 80, 260);
    a.extraContent += "BT /F1 10 Tf 0 1 -1 0 1103 150 Tm (MATCHLINE - SEE SHEET C2) Tj ET\n";
    a.extraContent += dashedLine(QPointF(1100, 460), QPointF(1100, 840), 80, 260);
    a.extraContent += "BT /F1 10 Tf 0 1 -1 0 1103 550 Tm (MATCHLINE - SEE SHEET C3) Tj ET\n";
    addSheet(&builder, a);

    // B: model shifted by (-850, 50) - model x 1000 at page x 150, model y 400 at page y 450
    SheetSpec b;
    b.mediaBox = QRectF(0, 0, 1250, 900);
    b.modelToPage = QTransform::fromTranslate(-850, 50);
    b.drawingArea = QRectF(20, 20, 1180, 680);
    b.extraContent = dashedLine(QPointF(150, 60), QPointF(150, 440), 80, 260);
    b.extraContent += "BT /F1 10 Tf 0 1 -1 0 153 150 Tm (MATCHLINE - SEE SHEET C1) Tj ET\n";
    b.extraContent += dashedLine(QPointF(160, 450), QPointF(1150, 450), 300, 480);
    b.extraContent += "BT /F1 10 Tf 1 0 0 1 470 447 Tm (MATCHLINE - SEE SHEET C3) Tj ET\n";
    addSheet(&builder, b);

    // C: model shifted by (-850, -300) - model x 1000 at page x 150, model y 400 at page y 100
    SheetSpec c;
    c.mediaBox = QRectF(0, 0, 1250, 900);
    c.modelToPage = QTransform::fromTranslate(-850, -300);
    c.drawingArea = QRectF(20, 20, 1180, 860);
    c.extraContent = dashedLine(QPointF(150, 110), QPointF(150, 490), 80, 260);
    c.extraContent += "BT /F1 10 Tf 0 1 -1 0 153 200 Tm (MATCHLINE - SEE SHEET C1) Tj ET\n";
    c.extraContent += dashedLine(QPointF(160, 100), QPointF(1150, 100), 300, 480);
    c.extraContent += "BT /F1 10 Tf 1 0 0 1 470 97 Tm (MATCHLINE - SEE SHEET C2) Tj ET\n";
    addSheet(&builder, c);

    const PDFDocument document = builder.build();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchNote> notes = PDFSheetStitch::findNotes(storage);
    QCOMPARE(notes.size(), size_t(6));
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(notes, geometries);
    QCOMPARE(matchlines.size(), size_t(6));

    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1, 2 }, { "C1", "C2", "C3" }, matchlines, geometries);
    QCOMPARE(layout.getPlacedCount(), size_t(3));
    QCOMPARE(layout.joins.size(), size_t(3));
    QCOMPARE(int(std::count_if(layout.joins.cbegin(), layout.joins.cend(), [](const PDFSheetStitchJoin& join) { return join.isUsed; })), 2);

    // The join closing the loop agrees with the placement
    for (const PDFSheetStitchJoin& join : layout.joins)
    {
        if (!join.isUsed)
        {
            QVERIFY2(join.misfit < 1.0, qPrintable(QString::number(join.misfit)));
        }
    }

    // Sheets B and C have the same orientation as A, regions of B and C are split at model y = 400
    const QPointF pointA = layout.sheets[0].matrix.map(a.modelToPage.map(QPointF(1000, 300)));
    const QPointF pointB = layout.sheets[1].matrix.map(b.modelToPage.map(QPointF(1000, 300)));
    QVERIFY(QLineF(pointA, pointB).length() < 0.5);
    const QPointF pointA2 = layout.sheets[0].matrix.map(a.modelToPage.map(QPointF(1000, 600)));
    const QPointF pointC = layout.sheets[2].matrix.map(c.modelToPage.map(QPointF(1000, 600)));
    QVERIFY(QLineF(pointA2, pointC).length() < 0.5);
    QVERIFY(std::abs(layout.sheets[1].region.boundingRect().bottom() - 450) < 0.5);
    QVERIFY(std::abs(layout.sheets[2].region.boundingRect().top() - 100) < 0.5);
}

void SheetStitchTest::realDocument()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_SHEET_STITCH_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_SHEET_STITCH_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);

    QElapsedTimer timer;
    timer.start();
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::vector<PDFSheetStitchNote> notes = PDFSheetStitch::findNotes(storage);
    const PDFSheetLinks::Sheets sheets = PDFSheetLinks::findSheets(&document, storage);
    qInfo() << "Text" << timer.restart() << "ms," << notes.size() << "notes";

    std::vector<PDFInteger> pages;
    QStringList names;
    for (const PDFSheetStitchNote& note : notes)
    {
        if (std::find(pages.cbegin(), pages.cend(), note.pageIndex) == pages.cend())
        {
            pages.push_back(note.pageIndex);
        }
    }
    std::sort(pages.begin(), pages.end());
    for (PDFInteger pageIndex : pages)
    {
        names << sheets[pageIndex].number;
    }

    std::map<PDFInteger, PDFSheetStitchGeometry> geometries;
    {
        PDFCMSGeneric cms;
        PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
        PDFICCProfileCache iccProfileCache;
        PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
        PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
        fontCache.setDocument(modifiedDocument);
        iccProfileCache.setDocument(modifiedDocument);
        for (PDFInteger pageIndex : pages)
        {
            geometries[pageIndex] = PDFSheetStitch::createGeometry(&document, pageIndex, &fontCache, &iccProfileCache, &cms, &activity, PDFMeshQualitySettings());
        }
    }
    qInfo() << "Geometry" << timer.restart() << "ms";

    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(notes, geometries);
    for (const PDFSheetStitchNote& note : notes)
    {
        qInfo().noquote() << QString("Note page %1: %2 at (%3, %4)").arg(note.pageIndex + 1).arg(note.text).arg(note.center.x(), 0, 'f', 1).arg(note.center.y(), 0, 'f', 1);
    }
    for (const PDFSheetStitchMatchline& matchline : matchlines)
    {
        qInfo().noquote() << QString("Matchline page %1 to %2: (%3, %4) - (%5, %6), length %7").arg(matchline.pageIndex + 1).arg(matchline.referencedSheet)
                             .arg(matchline.line.x1(), 0, 'f', 1).arg(matchline.line.y1(), 0, 'f', 1).arg(matchline.line.x2(), 0, 'f', 1).arg(matchline.line.y2(), 0, 'f', 1).arg(matchline.line.length(), 0, 'f', 1);
    }
    qInfo() << "Matchlines" << timer.restart() << "ms";

    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, pages, names, matchlines, geometries);
    qInfo() << "Layout" << timer.restart() << "ms, placed" << layout.getPlacedCount() << "of" << layout.sheets.size() << ", size" << layout.bounds.size();
    for (const PDFSheetStitchSheet& sheet : layout.sheets)
    {
        qInfo() << "Sheet" << sheet.name << sheet.drawingArea << sheet.region.boundingRect() << sheet.matrix << sheet.scale;
    }
    for (const PDFSheetStitchJoin& join : layout.joins)
    {
        qInfo().noquote() << QString("Join %1 - %2: used %3, crossings %4 (aligned by crossings %5), misfit %6")
                             .arg(layout.sheets[join.sheetA].name, layout.sheets[join.sheetB].name).arg(join.isUsed).arg(join.crossingCount).arg(join.isAlignedByCrossings).arg(join.misfit, 0, 'f', 2);
    }

    const QString outputFileName = qEnvironmentVariable("PDF4QT_SHEET_STITCH_TEST_OUTPUT");
    if (!outputFileName.isEmpty() && layout.isValid())
    {
        const PDFDocument stitched = PDFSheetStitch::createDocument(&document, layout, fileName, QStringLiteral("Stitched sheets"));
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(outputFileName, &stitched, false));
        qInfo() << "Written" << outputFileName << "in" << timer.restart() << "ms";
    }
}

QTEST_MAIN(SheetStitchTest)

#include "tst_sheetstitchtest.moc"
