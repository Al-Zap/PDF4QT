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
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfpageorganizer.h"
#include "pdfmarkupcolumns.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffruns.h"

#ifdef PDF4QT_SHEET_STITCH_DIALOG_TESTS
#include "pdfsheetstitchdialog.h"
#include "pdfsheetstitchpickdialog.h"

#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#endif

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
    void clipPolyline();
    void writeBack();
    void writeBackOfMovedSheets_data();
    void writeBackOfMovedSheets();
    void writeBackOfSplitQuantities();
    void pickedJoins();
    void pickDialog();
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
    /// Markup written back to a sheet
    struct WrittenMarkup
    {
        AnnotationType type = AnnotationType::Invalid;
        QRectF rectangle;
        std::vector<QPointF> points;
        QString contents;
        PDFReal unitsPerPoint = 0.0;
    };

    static std::vector<WrittenMarkup> getWrittenMarkups(const PDFDocument& document, PDFInteger pageIndex);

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

    // Clicked between a short line and the dashed matchline (a click in a zoomed out view, large
    // tolerance): the long dashed line wins over the nearer short line
    geometry.addSegment(QPointF(185, 140), QPointF(190, 160));
    line = PDFSheetStitch::findLineAt(geometry, QPointF(193, 150), 15.0);
    QVERIFY(line.has_value());
    QVERIFY(line->length() > 500.0);
    QVERIFY(std::abs(line->p1().x() - 200) < 0.1);

    // The short line is picked, when it is clicked in a zoomed in view
    line = PDFSheetStitch::findLineAt(geometry, QPointF(187.5, 150), 1.0);
    QVERIFY(line.has_value());
    QVERIFY(line->length() < 30.0);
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

void SheetStitchTest::clipPolyline()
{
    const QPolygonF region(QRectF(0, 0, 100, 100));

    // Polyline entering the region and leaving it
    std::vector<std::vector<QPointF>> parts = PDFSheetStitch::clipPolyline({ QPointF(-50, 50), QPointF(50, 50), QPointF(50, 150), QPointF(150, 150) }, region, false);
    QCOMPARE(parts.size(), size_t(1));
    QCOMPARE(parts[0].size(), size_t(3));
    QVERIFY(QLineF(parts[0][0], QPointF(0, 50)).length() < 1e-6);
    QVERIFY(QLineF(parts[0][1], QPointF(50, 50)).length() < 1e-6);
    QVERIFY(QLineF(parts[0][2], QPointF(50, 100)).length() < 1e-6);

    // Polyline crossing the region twice gives two parts
    parts = PDFSheetStitch::clipPolyline({ QPointF(-10, 10), QPointF(110, 10), QPointF(110, 90), QPointF(-10, 90) }, region, false);
    QCOMPARE(parts.size(), size_t(2));
    QVERIFY(QLineF(parts[0].front(), QPointF(0, 10)).length() < 1e-6 && QLineF(parts[0].back(), QPointF(100, 10)).length() < 1e-6);
    QVERIFY(QLineF(parts[1].front(), QPointF(100, 90)).length() < 1e-6 && QLineF(parts[1].back(), QPointF(0, 90)).length() < 1e-6);

    // Polyline inside is kept, polyline outside gives nothing
    parts = PDFSheetStitch::clipPolyline({ QPointF(10, 10), QPointF(20, 30), QPointF(40, 30) }, region, false);
    QCOMPARE(parts.size(), size_t(1));
    QCOMPARE(parts[0].size(), size_t(3));
    QVERIFY(PDFSheetStitch::clipPolyline({ QPointF(200, 10), QPointF(300, 30) }, region, false).empty());

    // Closed polyline starting inside: the part across the start is one part
    parts = PDFSheetStitch::clipPolyline({ QPointF(50, 50), QPointF(150, 50), QPointF(150, 80), QPointF(50, 80) }, region, true);
    QCOMPARE(parts.size(), size_t(1));
    QVERIFY(QLineF(parts[0].front(), QPointF(100, 80)).length() < 1e-6);
    QVERIFY(QLineF(parts[0].back(), QPointF(100, 50)).length() < 1e-6);
}

std::vector<SheetStitchTest::WrittenMarkup> SheetStitchTest::getWrittenMarkups(const PDFDocument& document, PDFInteger pageIndex)
{
    std::vector<WrittenMarkup> markups;
    const PDFPage* page = document.getCatalog()->getPage(pageIndex);
    PDFDocumentDataLoaderDecorator loader(&document);
    for (const PDFObjectReference& reference : page->getAnnotations())
    {
        const PDFDictionary* dictionary = document.getDictionaryFromObject(document.getObjectByReference(reference));
        PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), reference);
        if (!dictionary || !annotation || !dictionary->hasKey(PDFSheetStitch::STITCH_ORIGIN_KEY))
        {
            continue;
        }

        WrittenMarkup markup;
        markup.type = annotation->getType();
        markup.rectangle = annotation->getRectangle();
        markup.points = PDFAnnotationManipulator::getEditablePoints(annotation.get()).points;
        markup.contents = annotation->getContents();
        if (const PDFDictionary* measure = document.getDictionaryFromObject(dictionary->get("Measure")))
        {
            const PDFObject& formats = document.getObject(measure->get("X"));
            if (formats.isArray() && formats.getArray()->getCount() > 0)
            {
                markup.unitsPerPoint = loader.readNumberFromDictionary(document.getDictionaryFromObject(formats.getArray()->getItem(0)), "C", 0.0);
            }
        }
        markups.push_back(std::move(markup));
    }
    return markups;
}

void SheetStitchTest::writeBack()
{
    // Second sheet drawn at a half size and turned by 90 degrees
    const PDFDocument document = createTwoSheets(0.5);
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, geometries);
    QVERIFY(layout.isValid());

    const PDFDocument stitched = writeAndRead(PDFSheetStitch::createDocument(&document, layout, QStringLiteral("site.pdf"), QStringLiteral("Stitched")));
    const PDFSheetStitchInfo info = PDFSheetStitch::getStitchInfo(&stitched);
    QVERIFY(info.isValid());
    QCOMPARE(info.sourceFileName, QString("site.pdf"));
    QVERIFY(!info.id.isEmpty());
    QCOMPARE(info.sheets.size(), size_t(2));
    QCOMPARE(info.sheets[1].pageIndex, PDFInteger(1));
    QVERIFY(std::abs(info.sheets[1].scale - 2.0) < 1e-6);
    QVERIFY(!PDFSheetStitch::getStitchInfo(&document).isValid());
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFSheetStitch::writeBack(&document, &document));

    const QTransform modelToStitchedA = getFirstSheet().modelToPage * layout.sheets[0].matrix;
    const QTransform modelToStitchedB = getSecondSheet(0.5, true).modelToPage * layout.sheets[1].matrix;

    // Markups of the stitched page: a measured polyline across the matchline (model 900 400 - 1100 400 -
    // 1100 300), a count marker on the second sheet (model 1200 300) and a note outside of the sheets
    PDFDocumentModifier modifier(&stitched);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const PDFObjectReference stitchedPage = stitched.getCatalog()->getPage(0)->getPageReference();
    QPolygonF polyline;
    polyline << modelToStitchedA.map(QPointF(900, 400)) << modelToStitchedB.map(QPointF(1100, 400)) << modelToStitchedB.map(QPointF(1100, 300));
    const PDFObjectReference length = builder->createAnnotationPolyline(stitchedPage, polyline, 1.0, Qt::transparent, Qt::red, QStringLiteral("Estimator"), QStringLiteral("Trench"), QStringLiteral("150 ft"),
                                                                        AnnotationLineEnding::None, AnnotationLineEnding::None);
    builder->mergeTo(length, createDictionary({ { "IT", PDFObject::createName("PolyLineDimension") },
                                                { PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY, PDFObject::createName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH) },
                                                { "Measure", createMeasure(0.5) } }));

    // Measured area across the matchline (model 950 500 - 1050 600)
    QPolygonF area;
    area << modelToStitchedA.map(QPointF(950, 500)) << modelToStitchedB.map(QPointF(1050, 500)) << modelToStitchedB.map(QPointF(1050, 600)) << modelToStitchedA.map(QPointF(950, 600));
    const PDFObjectReference areaReference = builder->createAnnotationPolygon(stitchedPage, area, 1.0, Qt::green, Qt::green, QStringLiteral("Estimator"), QStringLiteral("Paving"), QStringLiteral("2500 sq ft"));
    builder->mergeTo(areaReference, createDictionary({ { "IT", PDFObject::createName("PolygonDimension") }, { "Measure", createMeasure(0.5) } }));

    const QPointF markerCenter = modelToStitchedB.map(QPointF(1200, 300));
    builder->createAnnotationSquare(stitchedPage, QRectF(markerCenter - QPointF(5, 5), QSizeF(10, 10)), 1.0, Qt::blue, Qt::blue, QStringLiteral("Estimator"), QStringLiteral("A1"), QString());
    builder->createAnnotationSquare(stitchedPage, QRectF(layout.bounds.topLeft() - QPointF(500, 500), QSizeF(10, 10)), 1.0, Qt::blue, Qt::blue, QStringLiteral("Estimator"), QStringLiteral("Outside"), QString());
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    const PDFDocument marked = writeAndRead(*modifier.getDocument());

    const PDFSheetStitchWriteBack result = PDFSheetStitch::writeBack(&marked, &document);
    QVERIFY(result.document);
    QCOMPARE(result.markupCount, 3);
    QCOMPARE(result.createdCount, 5);
    QCOMPARE(result.splitCount, 2);
    QCOMPARE(result.skippedCount, 1);
    QCOMPARE(result.removedCount, 0);
    QCOMPARE(result.pageIndices, std::vector<PDFInteger>({ 0, 1 }));

    const PDFDocument written = writeAndRead(*result.document);
    const QTransform modelToPageA = getFirstSheet().modelToPage;
    const QTransform modelToPageB = getSecondSheet(0.5, true).modelToPage;
    auto isNear = [](QPointF a, QPointF b) { return QLineF(a, b).length() < 1.0; };

    // First sheet: the part of the polyline up to the matchline, measure of the first sheet
    std::vector<WrittenMarkup> markupsA = getWrittenMarkups(written, 0);
    QCOMPARE(markupsA.size(), size_t(2));
    std::sort(markupsA.begin(), markupsA.end(), [](const WrittenMarkup& l, const WrittenMarkup& r) { return l.type == AnnotationType::Polyline && r.type != AnnotationType::Polyline; });
    QCOMPARE(markupsA[0].type, AnnotationType::Polyline);
    QCOMPARE(markupsA[0].points.size(), size_t(2));
    QVERIFY(isNear(markupsA[0].points[0], modelToPageA.map(QPointF(900, 400))));
    QVERIFY(isNear(markupsA[0].points[1], modelToPageA.map(QPointF(1000, 400))));
    QVERIFY(std::abs(markupsA[0].unitsPerPoint - 0.5) < 1e-6);
    QVERIFY(markupsA[0].contents.startsWith(QStringLiteral("50")));

    // Half of the area on the first sheet: 50 x 100 points at 0.5 ft per point
    QCOMPARE(markupsA[1].type, AnnotationType::Polygon);
    QCOMPARE(markupsA[1].points.size(), size_t(4));
    QVERIFY(std::abs(QPolygonF(markupsA[1].points.begin(), markupsA[1].points.end()).boundingRect().width() - 50.0) < 1.0);
    QVERIFY(markupsA[1].contents.startsWith(QStringLiteral("1250")));

    // Second sheet: the rest of the polyline with the measure of the second sheet (1 ft per point,
    // the sheet is drawn at a half size) and the count marker
    const std::vector<WrittenMarkup> markupsB = getWrittenMarkups(written, 1);
    QCOMPARE(markupsB.size(), size_t(3));
    const auto lengthB = std::find_if(markupsB.begin(), markupsB.end(), [](const WrittenMarkup& markup) { return markup.type == AnnotationType::Polyline; });
    const auto markerB = std::find_if(markupsB.begin(), markupsB.end(), [](const WrittenMarkup& markup) { return markup.type == AnnotationType::Square; });
    QVERIFY(lengthB != markupsB.end() && markerB != markupsB.end());
    QCOMPARE(lengthB->points.size(), size_t(3));
    QVERIFY(isNear(lengthB->points[0], modelToPageB.map(QPointF(1000, 400))));
    QVERIFY(isNear(lengthB->points[1], modelToPageB.map(QPointF(1100, 400))));
    QVERIFY(isNear(lengthB->points[2], modelToPageB.map(QPointF(1100, 300))));
    QVERIFY(std::abs(lengthB->unitsPerPoint - 1.0) < 1e-6);
    QVERIFY(lengthB->contents.startsWith(QStringLiteral("100")));
    QVERIFY(isNear(markerB->rectangle.center(), modelToPageB.map(QPointF(1200, 300))));
    const auto areaB = std::find_if(markupsB.begin(), markupsB.end(), [](const WrittenMarkup& markup) { return markup.type == AnnotationType::Polygon; });
    QVERIFY(areaB != markupsB.end());
    QVERIFY(areaB->contents.startsWith(QStringLiteral("1250")));

    // Repeated write back replaces the markups written before
    const PDFSheetStitchWriteBack repeated = PDFSheetStitch::writeBack(&marked, &written);
    QVERIFY(repeated.document);
    QCOMPARE(repeated.removedCount, 5);
    QCOMPARE(repeated.createdCount, 5);
    QCOMPARE(getWrittenMarkups(*repeated.document, 0).size(), size_t(2));
    QCOMPARE(getWrittenMarkups(*repeated.document, 1).size(), size_t(3));

    // Markups removed from the stitched page are removed from the sheets
    const PDFSheetStitchWriteBack emptied = PDFSheetStitch::writeBack(&stitched, &written);
    QVERIFY(emptied.document);
    QCOMPARE(emptied.removedCount, 5);
    QCOMPARE(emptied.createdCount, 0);
    QVERIFY(getWrittenMarkups(*emptied.document, 0).empty());
    QVERIFY(getWrittenMarkups(*emptied.document, 1).empty());
}

void SheetStitchTest::writeBackOfMovedSheets_data()
{
    QTest::addColumn<bool>("isNamed");

    QTest::newRow("sheets with names") << true;
    QTest::newRow("sheets without names") << false;
}

void SheetStitchTest::writeBackOfMovedSheets()
{
    // The pages of the plan are moved, inserted and deleted after the sheets were stitched
    QFETCH(bool, isNamed);

    PDFDocument document = createTwoSheets();
    if (isNamed)
    {
        PDFDocumentBuilder builder(&document);
        PDFArrayBuilder labels;
        labels.appendItem(PDFObject::createInteger(0));
        labels.appendItem(createDictionary({ { "P", PDFObject::createString("E-101") } }));
        labels.appendItem(PDFObject::createInteger(1));
        labels.appendItem(createDictionary({ { "P", PDFObject::createString("E-102") } }));
        builder.mergeTo(builder.getCatalogReference(), createDictionary({ { "PageLabels", createDictionary({ { "Nums", PDFObject::createArray(std::move(labels)) } }) } }));
        document = builder.build();
        QCOMPARE(PDFMarkupsList::getSheetNames(&document), QStringList({ "E-101", "E-102" }));
    }

    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, geometries);
    QVERIFY(layout.isValid());

    const PDFDocument stitched = writeAndRead(PDFSheetStitch::createDocument(&document, layout, QStringLiteral("site.pdf"), QStringLiteral("Stitched")));
    const PDFSheetStitchInfo info = PDFSheetStitch::getStitchInfo(&stitched);
    QCOMPARE(info.sheets.size(), size_t(2));
    QCOMPARE(info.sheets[1].sheetName, isNamed ? QString("E-102") : QString());

    // A count marker on the second sheet
    PDFDocumentBuilder builder(&stitched);
    const QPointF center = (getSecondSheet(1.0, true).modelToPage * layout.sheets[1].matrix).map(QPointF(1200, 300));
    builder.createAnnotationSquare(stitched.getCatalog()->getPage(0)->getPageReference(), QRectF(center - QPointF(5, 5), QSizeF(10, 10)), 1.0, Qt::blue, Qt::blue, QStringLiteral("Estimator"), QStringLiteral("A1"), QString());
    const PDFDocument marked = writeAndRead(builder.build());

    auto getCounts = [](const PDFDocument& plan)
    {
        std::vector<size_t> counts;
        for (PDFInteger i = 0; i < PDFInteger(plan.getCatalog()->getPageCount()); ++i)
        {
            counts.push_back(getWrittenMarkups(plan, i).size());
        }
        return counts;
    };

    PDFSheetStitchWriteBack result = PDFSheetStitch::writeBack(&marked, &document);
    QVERIFY(result.document);
    PDFDocument plan = writeAndRead(*result.document);
    QCOMPARE(getCounts(plan), std::vector<size_t>({ 0, 1 }));

    // The second sheet is moved to the beginning
    QVERIFY(PDFPageOrganizer::movePages(&plan, { 1 }, 0));
    plan = writeAndRead(plan);
    QCOMPARE(getCounts(plan), std::vector<size_t>({ 1, 0 }));
    result = PDFSheetStitch::writeBack(&marked, &plan);
    QVERIFY(result.document);
    QCOMPARE(result.removedCount, 1);
    QCOMPARE(result.pageIndices, std::vector<PDFInteger>({ 0 }));
    plan = writeAndRead(*result.document);
    QCOMPARE(getCounts(plan), std::vector<size_t>({ 1, 0 }));

    // A cover is inserted before the sheets
    QVERIFY(PDFPageOrganizer::insertBlankPages(&plan, 0, 1));
    result = PDFSheetStitch::writeBack(&marked, &plan);
    QVERIFY(result.document);
    QCOMPARE(result.pageIndices, std::vector<PDFInteger>({ 1 }));
    plan = *result.document;
    QCOMPARE(getCounts(plan), std::vector<size_t>({ 0, 1, 0 }));

    // The second sheet is deleted, its markups are not written to another sheet
    QVERIFY(PDFPageOrganizer::deletePages(&plan, { 1 }));
    QVERIFY_THROWS_EXCEPTION(PDFException, PDFSheetStitch::writeBack(&marked, &plan));
}

void SheetStitchTest::writeBackOfSplitQuantities()
{
    // An area and a run crossing the matchline are written back as two markups each.
    // What the markup has once - the islands cut out of the area, the homerun and the
    // extra drops of the run, a number typed into a summed column - must not be taken
    // with each of the parts.
    const PDFDocument document = createTwoSheets(0.5);
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayout(&document, { 0, 1 }, { "C1", "C2" }, matchlines, geometries);
    QVERIFY(layout.isValid());

    const PDFDocument stitched = writeAndRead(PDFSheetStitch::createDocument(&document, layout, QStringLiteral("site.pdf"), QStringLiteral("Stitched")));
    const QTransform modelToStitchedA = getFirstSheet().modelToPage * layout.sheets[0].matrix;
    const QTransform modelToStitchedB = getSecondSheet(0.5, true).modelToPage * layout.sheets[1].matrix;

    // The matchline is at the model x = 1000, the stitched page has 0.5 ft per point
    auto toStitched = [&](qreal x, qreal y) { return (x <= 1000.0 ? modelToStitchedA : modelToStitchedB).map(QPointF(x, y)); };
    auto createCutout = [&](PDFObjectFactory& factory, qreal left, qreal bottom, qreal size)
    {
        std::vector<PDFReal> coordinates;
        for (const QPointF& point : { toStitched(left, bottom), toStitched(left + size, bottom), toStitched(left + size, bottom + size), toStitched(left, bottom + size) })
        {
            coordinates.push_back(point.x());
            coordinates.push_back(point.y());
        }
        factory << coordinates;
    };

    PDFDocumentModifier modifier(&stitched);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const PDFObjectReference stitchedPage = stitched.getCatalog()->getPage(0)->getPageReference();

    // Paving 100 x 50 ft = 5000 sq ft, a half on each sheet, with two islands of 100 sq ft:
    // one on the first sheet, one in the middle of the matchline. Net 4800 sq ft.
    QPolygonF area;
    area << toStitched(900, 500) << toStitched(1100, 500) << toStitched(1100, 600) << toStitched(900, 600);
    const PDFObjectReference areaReference = builder->createAnnotationPolygon(stitchedPage, area, 1.0, Qt::green, Qt::green, QStringLiteral("Estimator"), QStringLiteral("Paving"), QStringLiteral("4800 sq ft"));
    PDFObjectFactory cutoutsFactory;
    cutoutsFactory.beginArray();
    createCutout(cutoutsFactory, 920, 520, 20);
    createCutout(cutoutsFactory, 990, 560, 20);
    cutoutsFactory.endArray();
    builder->mergeTo(areaReference, createDictionary({ { "IT", PDFObject::createName("PolygonDimension") },
                                                       { "Measure", createMeasure(0.5) },
                                                       { PDFPolygonalGeometryAnnotation::CUTOUTS_KEY, cutoutsFactory.takeObject() } }));

    // Conduit run of 100 ft, a half on each sheet
    QPolygonF polyline;
    polyline << toStitched(900, 400) << toStitched(1100, 400);
    const PDFObjectReference runReference = builder->createAnnotationPolyline(stitchedPage, polyline, 1.0, Qt::transparent, Qt::red, QStringLiteral("Estimator"), QStringLiteral("Conduit"), QStringLiteral("100 ft"),
                                                                              AnnotationLineEnding::None, AnnotationLineEnding::None);
    builder->mergeTo(runReference, createDictionary({ { "IT", PDFObject::createName("PolyLineDimension") },
                                                      { PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY, PDFObject::createName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH) },
                                                      { "Measure", createMeasure(0.5) } }));

    // Summed column of typed numbers and a column of a value used with each foot
    PDFMarkupColumn extraColumn;
    extraColumn.id = QStringLiteral("C1");
    extraColumn.name = QStringLiteral("Extra Feet");
    extraColumn.type = PDFMarkupColumnType::Number;
    extraColumn.total = PDFMarkupColumnTotal::Sum;
    PDFMarkupColumn depthColumn;
    depthColumn.id = QStringLiteral("C2");
    depthColumn.name = QStringLiteral("Depth");
    depthColumn.type = PDFMarkupColumnType::Number;
    PDFMarkupColumnSet::setColumns(builder, { extraColumn, depthColumn });
    PDFMarkupColumnSet::setValue(builder, runReference, extraColumn.id, QStringLiteral("10"));
    PDFMarkupColumnSet::setValue(builder, runReference, depthColumn.id, QStringLiteral("24"));
    modifier.markAnnotationsChanged();
    QVERIFY(modifier.finalize());
    PDFDocument marked = writeAndRead(*modifier.getDocument());

    // The run is a conduit run with a homerun of 50 ft and two extra drops: 150 ft of conduit
    {
        PDFDocumentBuilder itemBuilder(&marked);
        QCOMPARE(PDFTakeoffItems::assignItem(&itemBuilder, &marked, { runReference }, PDFTakeoffRuns::createRunItem("Conduit", QString())).size(), size_t(1));
        marked = itemBuilder.build();
    }
    {
        PDFDocumentBuilder inputsBuilder(&marked);
        QCOMPARE(PDFTakeoffItems::setInputs(&inputsBuilder, &marked, { runReference }, { { "Homerun", "1", QString(), QStringList() },
                                                                                        { "Homerun Length", "50", QString(), QStringList() },
                                                                                        { "Extra Drops", "2", QString(), QStringList() },
                                                                                        { "Circuit", "7", QString(), QStringList() } }), 1);
        marked = writeAndRead(inputsBuilder.build());
    }

    auto isNear = [](PDFReal value, PDFReal expected) { return std::abs(value - expected) < 0.5; };

    struct Quantities
    {
        std::vector<PDFReal> areas;
        std::vector<size_t> cutoutCounts;
        std::vector<PDFTakeoffRuns::RunValues> runs;
        std::vector<QString> extraFeet;
        std::vector<QString> depths;
    };
    auto getQuantities = [&](const PDFDocument& quantitiesDocument, PDFInteger pageIndex)
    {
        Quantities quantities;
        for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&quantitiesDocument))
        {
            if (item.pageIndex != pageIndex)
            {
                continue;
            }

            if (item.hasArea())
            {
                const PDFAnnotationPtr annotation = PDFAnnotation::parse(&quantitiesDocument.getStorage(), item.annotation);
                const PDFPolygonalGeometryAnnotation* polygon = dynamic_cast<const PDFPolygonalGeometryAnnotation*>(annotation.get());
                quantities.areas.push_back(item.area);
                quantities.cutoutCounts.push_back(polygon ? polygon->getCutouts().size() : 0);
            }
            else
            {
                const PDFMarkupColumnSet::Values values = PDFMarkupColumnSet::getValues(&quantitiesDocument.getStorage(), item.annotation);
                quantities.runs.push_back(PDFTakeoffRuns::getRunValues(item));
                quantities.extraFeet.push_back(values.count("C1") ? values.at("C1") : QString());
                quantities.depths.push_back(values.count("C2") ? values.at("C2") : QString());
            }
        }
        return quantities;
    };

    // The stitched page
    const Quantities stitchedQuantities = getQuantities(marked, 0);
    QCOMPARE(stitchedQuantities.areas.size(), size_t(1));
    QVERIFY2(isNear(stitchedQuantities.areas[0], 4800.0), qPrintable(QString::number(stitchedQuantities.areas[0])));
    QCOMPARE(stitchedQuantities.runs.size(), size_t(1));
    QVERIFY(stitchedQuantities.runs[0].error.isEmpty());
    QVERIFY(stitchedQuantities.runs[0].homerun);
    QCOMPARE(stitchedQuantities.runs[0].drops, 2);
    QVERIFY2(isNear(stitchedQuantities.runs[0].conduitLength, 150.0), qPrintable(QString::number(stitchedQuantities.runs[0].conduitLength)));

    const PDFSheetStitchWriteBack result = PDFSheetStitch::writeBack(&marked, &document);
    QVERIFY(result.document);
    QCOMPARE(result.markupCount, 2);
    QCOMPARE(result.createdCount, 4);
    QCOMPARE(result.splitCount, 2);
    const PDFDocument written = writeAndRead(*result.document);

    // First sheet: 2500 sq ft without the island (100 sq ft) and a half of the island
    // of the matchline (50 sq ft); the run with the homerun and the extra drops
    const Quantities quantitiesA = getQuantities(written, 0);
    QCOMPARE(quantitiesA.areas.size(), size_t(1));
    QCOMPARE(quantitiesA.cutoutCounts[0], size_t(2));
    QVERIFY2(isNear(quantitiesA.areas[0], 2350.0), qPrintable(QString::number(quantitiesA.areas[0])));
    QCOMPARE(quantitiesA.runs.size(), size_t(1));
    QVERIFY(quantitiesA.runs[0].error.isEmpty());
    QVERIFY(quantitiesA.runs[0].homerun);
    QCOMPARE(quantitiesA.runs[0].drops, 2);
    QCOMPARE(quantitiesA.runs[0].circuit, QString("7"));
    QVERIFY2(isNear(quantitiesA.runs[0].measuredLength, 50.0), qPrintable(QString::number(quantitiesA.runs[0].measuredLength)));
    QVERIFY2(isNear(quantitiesA.runs[0].conduitLength, 100.0), qPrintable(QString::number(quantitiesA.runs[0].conduitLength)));
    QCOMPARE(quantitiesA.extraFeet[0], QString("10"));
    QCOMPARE(quantitiesA.depths[0], QString("24"));

    // Second sheet: 2500 sq ft without the other half of the island of the matchline; the rest
    // of the run without a homerun and extra drops, the circuit and the depth are kept
    const Quantities quantitiesB = getQuantities(written, 1);
    QCOMPARE(quantitiesB.areas.size(), size_t(1));
    QCOMPARE(quantitiesB.cutoutCounts[0], size_t(1));
    QVERIFY2(isNear(quantitiesB.areas[0], 2450.0), qPrintable(QString::number(quantitiesB.areas[0])));
    QCOMPARE(quantitiesB.runs.size(), size_t(1));
    QVERIFY(quantitiesB.runs[0].error.isEmpty());
    QVERIFY(!quantitiesB.runs[0].homerun);
    QCOMPARE(quantitiesB.runs[0].drops, 0);
    QCOMPARE(quantitiesB.runs[0].circuit, QString("7"));
    QVERIFY2(isNear(quantitiesB.runs[0].conduitLength, 50.0), qPrintable(QString::number(quantitiesB.runs[0].conduitLength)));
    QCOMPARE(quantitiesB.extraFeet[0], QString("0"));
    QCOMPARE(quantitiesB.depths[0], QString("24"));

    // The sheets together have the quantities of the stitched page
    QVERIFY(isNear(quantitiesA.areas[0] + quantitiesB.areas[0], stitchedQuantities.areas[0]));
    QVERIFY(isNear(quantitiesA.runs[0].conduitLength + quantitiesB.runs[0].conduitLength, stitchedQuantities.runs[0].conduitLength));

    // The texts of the areas show their own values
    for (const PDFInteger pageIndex : { PDFInteger(0), PDFInteger(1) })
    {
        for (const WrittenMarkup& markup : getWrittenMarkups(written, pageIndex))
        {
            if (markup.type == AnnotationType::Polygon)
            {
                QVERIFY2(markup.contents.startsWith(pageIndex == 0 ? QStringLiteral("2350") : QStringLiteral("2450")), qPrintable(markup.contents));
            }
        }
    }
}

void SheetStitchTest::pickedJoins()
{
    // The second sheet has no note referring back, the sheets are joined by the picked lines
    const PDFDocument document = createTwoSheets(1.0, false);
    const PDFTextLayoutStorage storage = getTextLayouts(document);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);
    const std::vector<PDFSheetStitchMatchline> matchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(storage), geometries);
    QVERIFY(PDFSheetStitch::getLineJoins({ 0, 1 }, { "C1", "C2" }, matchlines).empty());

    std::optional<QLineF> lineA = PDFSheetStitch::findLineAt(geometries.at(0), QPointF(1101, 600), 5.0);
    std::optional<QLineF> lineB = PDFSheetStitch::findLineAt(geometries.at(1), QPointF(150, 99), 5.0);
    QVERIFY(lineA && lineB);
    const PDFSheetStitch::LineJoin picked{ 1, *lineB, 0, *lineA };
    const std::vector<PDFSheetStitch::LineJoin> joins = PDFSheetStitch::mergeLineJoins(PDFSheetStitch::getLineJoins({ 0, 1 }, { "C1", "C2" }, matchlines), { picked });
    QCOMPARE(joins.size(), size_t(1));
    const PDFSheetStitchLayout layout = PDFSheetStitch::createLayoutFromLines(&document, { 0, 1 }, { "C1", "C2" }, joins, geometries);
    QVERIFY(layout.isValid());
    checkModelPoints(layout, 0, getFirstSheet().modelToPage, 1, getSecondSheet(1.0, true).modelToPage);

    // A picked join replaces the join of the notes of the same sheets, other joins are kept
    const PDFDocument referringDocument = createTwoSheets();
    const std::map<PDFInteger, PDFSheetStitchGeometry> referringGeometries = getGeometries(referringDocument);
    const std::vector<PDFSheetStitchMatchline> referringMatchlines = PDFSheetStitch::findMatchlines(PDFSheetStitch::findNotes(getTextLayouts(referringDocument)), referringGeometries);
    const std::vector<PDFSheetStitch::LineJoin> noteJoins = PDFSheetStitch::getLineJoins({ 0, 1 }, { "C1", "C2" }, referringMatchlines);
    QCOMPARE(noteJoins.size(), size_t(1));
    const PDFSheetStitch::LineJoin otherJoin{ 2, QLineF(0, 0, 0, 100), 3, QLineF(0, 0, 100, 0) };
    const std::vector<PDFSheetStitch::LineJoin> merged = PDFSheetStitch::mergeLineJoins(noteJoins, { picked, otherJoin });
    QCOMPARE(merged.size(), size_t(2));
    QCOMPARE(merged[0].pageA, PDFInteger(1));
    QCOMPARE(merged[0].lineB, *lineA);
    QCOMPARE(merged[1].pageA, PDFInteger(2));

    // Layout of the joins of the notes is the layout of createLayout
    const PDFSheetStitchLayout layoutOfNotes = PDFSheetStitch::createLayoutFromLines(&referringDocument, { 0, 1 }, { "C1", "C2" }, noteJoins, referringGeometries);
    const PDFSheetStitchLayout layoutOfMatchlines = PDFSheetStitch::createLayout(&referringDocument, { 0, 1 }, { "C1", "C2" }, referringMatchlines, referringGeometries);
    QVERIFY(layoutOfNotes.isValid() && layoutOfMatchlines.isValid());
    QCOMPARE(layoutOfNotes.sheets[1].matrix, layoutOfMatchlines.sheets[1].matrix);
}

#ifdef PDF4QT_SHEET_STITCH_DIALOG_TESTS
void SheetStitchTest::pickDialog()
{
    const PDFDocument document = createTwoSheets(1.0, false);
    const std::map<PDFInteger, PDFSheetStitchGeometry> geometries = getGeometries(document);

    PDFCMSGeneric cms;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFOptionalContentActivity activity(&document, OCUsage::View, nullptr);
    PDFModifiedDocument modifiedDocument(const_cast<PDFDocument*>(&document), &activity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);

    std::map<PDFInteger, QTransform> pageToImageMatrices;
    pdfviewer::PDFSheetStitchPickDialog::Provider provider;
    provider.renderPage = [&](PDFInteger pageIndex, int width, QTransform* pageToImage)
    {
        const PDFPage* page = document.getCatalog()->getPage(pageIndex);
        const QSizeF pageSize = page->getRotatedMediaBox().size();
        const QSize imageSize(width, qRound(width * pageSize.height() / pageSize.width()));
        QImage image(imageSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        const QTransform matrix = PDFRenderer::createPagePointToDevicePointMatrix(page, QRectF(QPointF(0, 0), QSizeF(imageSize)));
        PDFRenderer renderer(&document, &fontCache, &iccProfileCache, &cms, &activity, PDFRenderer::getDefaultFeatures(), PDFMeshQualitySettings());
        {
            QPainter painter(&image);
            renderer.render(&painter, matrix, size_t(pageIndex));
        }
        *pageToImage = matrix;
        pageToImageMatrices[pageIndex] = matrix;
        return image;
    };
    provider.findLine = [&](PDFInteger pageIndex, QPointF point, PDFReal tolerance) { return PDFSheetStitch::findLineAt(geometries.at(pageIndex), point, tolerance); };

    pdfviewer::PDFSheetStitchPickDialog dialog({ "C1", "C2" }, provider, {}, 0, 1, nullptr);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QPushButton* addButton = dialog.findChild<QPushButton*>("addJoinButton");
    QVERIFY(addButton && !addButton->isEnabled());

    // Click on the dashed matchline of the first sheet in the view
    pdfviewer::PDFSheetStitchPickView* viewA = dialog.findChild<pdfviewer::PDFSheetStitchPickView*>("sheetViewA");
    QVERIFY(viewA);
    QVERIFY(viewA->getPixelSize() > 0.0);
    const QPoint clickPosition = viewA->mapFromScene(pageToImageMatrices.at(0).map(QPointF(1100, 650)));
    QTest::mouseClick(viewA->viewport(), Qt::LeftButton, Qt::NoModifier, clickPosition);
    QVERIFY(dialog.getPickedLine(0).has_value());
    QVERIFY(std::abs(dialog.getPickedLine(0)->x1() - 1100.0) < 1.0 && std::abs(dialog.getPickedLine(0)->x2() - 1100.0) < 1.0);
    QVERIFY(dialog.getPickedLine(0)->length() > 600.0);

    // Blank paper picks nothing, the matchline of the second sheet is picked
    dialog.pickLine(1, QPointF(450, 1150));
    QVERIFY(!dialog.getPickedLine(1).has_value());
    QVERIFY(!addButton->isEnabled());
    dialog.pickLine(1, QPointF(150, 99));
    QVERIFY(dialog.getPickedLine(1).has_value());
    QVERIFY(addButton->isEnabled());

    // Zoom keeps the clicked point under the mouse
    const QPointF sceneBefore = viewA->mapToScene(clickPosition);
    viewA->zoom(2.0, clickPosition);
    QVERIFY(QLineF(viewA->mapToScene(clickPosition), sceneBefore).length() < 2.0);

    QTest::mouseClick(addButton, Qt::LeftButton);
    QCOMPARE(dialog.getJoins().size(), size_t(1));
    QCOMPARE(dialog.getJoins().front().pageA, PDFInteger(0));
    QCOMPARE(dialog.getJoins().front().pageB, PDFInteger(1));

    // The same sheets again replace the join
    dialog.addJoin();
    QCOMPARE(dialog.getJoins().size(), size_t(1));
    QCOMPARE(dialog.findChild<QListWidget*>("joinsList")->count(), 1);

    // Stitch dialog: the sheets of the picked joins are checked and the joins are listed
    pdfviewer::PDFSheetStitchDialog stitchDialog({ "C1", "C2", "C3" }, { "C1", "C2", "C3" }, { QStringList(), QStringList(), QStringList() }, 0, QStringLiteral("stitched.pdf"), QString(), provider, nullptr);
    QPushButton* pickButton = stitchDialog.findChild<QPushButton*>("pickMatchlinesButton");
    QVERIFY(pickButton && !pickButton->isHidden());
    QVERIFY(stitchDialog.getPages().empty());
    stitchDialog.setPickedJoins(dialog.getJoins());
    QCOMPARE(stitchDialog.getPages(), std::vector<PDFInteger>({ 0, 1 }));
    QCOMPARE(stitchDialog.getPickedJoins().size(), size_t(1));
    QTableWidget* table = stitchDialog.findChild<QTableWidget*>("sheetStitchTable");
    QVERIFY(table->item(0, 2)->text().contains(QStringLiteral("C2")));
    QVERIFY(stitchDialog.findChild<QLabel*>("summaryLabel")->text().contains(QStringLiteral("picked")));

    // Without the pages of the document the matchlines can't be picked
    pdfviewer::PDFSheetStitchDialog plainDialog({ "C1", "C2" }, { "C1", "C2" }, { QStringList(), QStringList() }, 0, QString(), QString(), pdfviewer::PDFSheetStitchPickDialog::Provider(), nullptr);
    QVERIFY(plainDialog.findChild<QPushButton*>("pickMatchlinesButton")->isHidden());
}
#else
void SheetStitchTest::pickDialog()
{
    QSKIP("The application shell is not built");
}
#endif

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
        const PDFDocument stitched = writeAndRead(PDFSheetStitch::createDocument(&document, layout, fileName, QStringLiteral("Stitched sheets")));
        qInfo() << "Stitched page created in" << timer.restart() << "ms";

        // Markups across each join: measured polyline across the matchline (150 points to each side and 100 points
        // along it) and a count marker, measure of the viewport of the stitched page at the matchline
        const PDFPage* stitchedPage = stitched.getCatalog()->getPage(0);
        const PDFDictionary* stitchedPageDictionary = stitched.getDictionaryFromObject(PDFObject::createReference(stitchedPage->getPageReference()));
        const PDFObject& viewportsObject = stitched.getObject(stitchedPageDictionary->get("VP"));
        PDFDocumentModifier modifier(&stitched);
        PDFDocumentBuilder* builder = modifier.getBuilder();
        for (const PDFSheetStitchJoin& join : layout.joins)
        {
            if (!join.isUsed)
            {
                continue;
            }

            const QTransform& matrix = layout.sheets[join.sheetA].matrix;
            const QLineF line(matrix.map(join.lineA.p1()), matrix.map(join.lineA.p2()));
            const QPointF center = line.center();
            const QPointF direction = (line.p2() - line.p1()) / line.length();
            const QPointF normal(-direction.y(), direction.x());

            PDFObject measure;
            for (size_t i = 0; viewportsObject.isArray() && i < viewportsObject.getArray()->getCount(); ++i)
            {
                const PDFDictionary* viewport = stitched.getDictionaryFromObject(viewportsObject.getArray()->getItem(i));
                const std::vector<PDFReal> box = PDFDocumentDataLoaderDecorator(&stitched).readNumberArrayFromDictionary(viewport, "BBox");
                if (box.size() == 4 && QRectF(QPointF(box[0], box[1]), QPointF(box[2], box[3])).normalized().contains(center))
                {
                    measure = stitched.getObject(viewport->get("Measure"));
                }
            }

            QPolygonF polyline;
            polyline << center - 150.0 * normal << center + 150.0 * normal << center + 150.0 * normal + 100.0 * direction;
            const PDFObjectReference length = builder->createAnnotationPolyline(stitchedPage->getPageReference(), polyline, 1.0, Qt::transparent, Qt::red, QStringLiteral("Test"), QStringLiteral("Trench"),
                                                                                QStringLiteral("0 ft"), AnnotationLineEnding::None, AnnotationLineEnding::None);
            builder->mergeTo(length, createDictionary({ { "IT", PDFObject::createName("PolyLineDimension") },
                                                        { PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY, PDFObject::createName(PDFPolygonalGeometryAnnotation::MEASURED_LENGTH) },
                                                        { "Measure", measure } }));
            PDFAnnotationManipulator::setEditablePoints(builder, length, { polyline[0], polyline[1], polyline[2] });
            const QPointF marker = center - 80.0 * normal;
            builder->createAnnotationSquare(stitchedPage->getPageReference(), QRectF(marker - QPointF(4, 4), QSizeF(8, 8)), 1.0, Qt::blue, Qt::blue, QStringLiteral("Test"), QStringLiteral("A1"), QString());
        }
        modifier.markAnnotationsChanged();
        QVERIFY(modifier.finalize());
        const PDFDocument marked = writeAndRead(*modifier.getDocument());
        for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&marked))
        {
            if (item.kind == PDFMarkupKind::Length)
            {
                qInfo().noquote() << "Stitched length" << item.length << item.lengthUnit;
            }
        }

        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(outputFileName, &marked, false));
        qInfo() << "Written" << outputFileName << "in" << timer.restart() << "ms";

        const PDFSheetStitchWriteBack writeBack = PDFSheetStitch::writeBack(&marked, &document);
        qInfo() << "Write back" << timer.restart() << "ms:" << writeBack.markupCount << "markups," << writeBack.createdCount << "created," << writeBack.splitCount << "split," << writeBack.skippedCount << "skipped";
        QVERIFY(writeBack.document);
        const PDFDocument written = writeAndRead(*writeBack.document);
        for (const PDFMarkupsListItem& item : PDFMarkupsList::collect(&written))
        {
            const PDFDictionary* dictionary = written.getDictionaryFromObject(written.getObjectByReference(item.annotation));
            if (dictionary && dictionary->hasKey(PDFSheetStitch::STITCH_ORIGIN_KEY))
            {
                qInfo().noquote() << QString("Sheet %1: %2 %3 %4 at (%5, %6)").arg(item.sheet, PDFMarkupsList::getKindName(item.kind), item.subject)
                                     .arg(item.length, 0, 'f', 1).arg(item.rectangle.center().x(), 0, 'f', 1).arg(item.rectangle.center().y(), 0, 'f', 1);
            }
        }

        const QString writeBackFileName = qEnvironmentVariable("PDF4QT_SHEET_STITCH_TEST_WRITE_BACK");
        if (!writeBackFileName.isEmpty())
        {
            QVERIFY(QFileInfo(writeBackFileName).canonicalFilePath() != QFileInfo(fileName).canonicalFilePath());
            QVERIFY(writer.write(writeBackFileName, &written, false));
        }
    }
}

QTEST_MAIN(SheetStitchTest)

#include "tst_sheetstitchtest.moc"
