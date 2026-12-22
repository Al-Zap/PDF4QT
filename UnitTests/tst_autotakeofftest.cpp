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

#include "pdfautotakeoff.h"
#include "pdfannotation.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfeditormainwindow.h"
#include "pdfprogramcontroller.h"
#include "pdfribbon.h"
#include "pdftakeoffitems.h"
#include "pdfexecutionpolicy.h"
#include "pdfoperationcontrol.h"

#include <QtTest>
#include <QAction>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

using namespace pdf;

class AutoTakeoffTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }

        // The editor window saves the library of the user, it goes into the test directories
        QStandardPaths::setTestModeEnabled(true);
    }

private slots:
    void initTestCase();
    void joinTouchingLines();
    void joinDashedLine();
    void dashesOfOtherDirectionsNotJoined();
    void junctionsSplitRuns();
    void closedRuns();
    void overlappingLinesTakenOnce();
    void openingsNotBridged();
    void secondLines();
    void measuredPieces();
    void uniteTriangles();
    void uniteWithHoles();
    void hatchOfDots();
    void hatchOfLines();
    void hatchLikeElements();
    void layerNames();
    void colorNames();
    void proposalsOfPage();
    void proposalsWithoutLayers();
    void frameLeftOut();
    void cancellation();
    void editorWindow();
    void screenshot();

    void realDocument();

private:
    QTemporaryDir m_temporaryDirectory;
};

/// Helpers of the test
class AutoTakeoffTestHelper
{
public:
    AutoTakeoffTestHelper() = delete;

    /// Creates a one page document (page 0 0 1224 792) with the content and
    /// the layers (names of the optional content groups, used in the content
    /// as /L0, /L1, ...)
    static PDFDocument createDocument(const QByteArray& content, const QStringList& layers = QStringList())
    {
        std::vector<QByteArray> objects;
        const int layerBase = 5;

        QByteArray ocProperties;
        QByteArray properties;
        if (!layers.isEmpty())
        {
            QByteArray groups;
            for (int i = 0; i < layers.size(); ++i)
            {
                groups += QByteArray::number(layerBase + i) + " 0 R ";
                properties += "/L" + QByteArray::number(i) + " " + QByteArray::number(layerBase + i) + " 0 R ";
            }
            ocProperties = "/OCProperties << /OCGs [" + groups + "] /D << /Order [" + groups + "] >> >>";
            properties = "/Properties << " + properties + ">>";
        }

        objects.push_back("<< /Type /Catalog /Pages 2 0 R " + ocProperties + " >>");
        objects.push_back("<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
        objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 1224 792] /Contents 4 0 R /Resources << " + properties + " >> >>");
        objects.push_back("<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "\nendstream");
        for (const QString& layer : layers)
        {
            objects.push_back("<< /Type /OCG /Name (" + layer.toLatin1() + ") >>");
        }

        QByteArray data = "%PDF-1.7\n";
        std::vector<int> offsets;
        for (size_t i = 0; i < objects.size(); ++i)
        {
            offsets.push_back(data.size());
            data += QByteArray::number(int(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
        }

        const int xref = data.size();
        data += "xref\n0 " + QByteArray::number(int(objects.size() + 1)) + "\n0000000000 65535 f \n";
        for (int offset : offsets)
        {
            data += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
        }
        data += "trailer\n<< /Size " + QByteArray::number(int(objects.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";

        PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
        PDFDocument document = reader.readFromBuffer(data);
        if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
        {
            qWarning() << reader.getErrorMessage();
        }
        return document;
    }

    /// Content of a dashed line from a to b written as separate dashes
    static QByteArray dashedLine(QPointF a, QPointF b, PDFReal dash, PDFReal gap)
    {
        QByteArray content;
        const QPointF direction = (b - a) / QLineF(a, b).length();
        const PDFReal length = QLineF(a, b).length();
        for (PDFReal position = 0.0; position < length; position += dash + gap)
        {
            const QPointF start = a + direction * position;
            const QPointF end = a + direction * qMin(position + dash, length);
            content += QByteArray::number(start.x()) + " " + QByteArray::number(start.y()) + " m " +
                       QByteArray::number(end.x()) + " " + QByteArray::number(end.y()) + " l S\n";
        }
        return content;
    }

    /// Content of a hatch of dots (short strokes) in the rectangle
    static QByteArray dotHatch(const QRectF& rect, PDFReal spacing)
    {
        QByteArray content;
        for (PDFReal y = rect.top(); y <= rect.bottom() + 1e-6; y += spacing)
        {
            for (PDFReal x = rect.left(); x <= rect.right() + 1e-6; x += spacing)
            {
                content += QByteArray::number(x) + " " + QByteArray::number(y) + " m " + QByteArray::number(x + 0.5) + " " + QByteArray::number(y) + " l S\n";
            }
        }
        return content;
    }

    static const PDFAutoTakeoffProposal* find(const PDFAutoTakeoffProposals& proposals, PDFAutoTakeoffKind kind, const QString& layer)
    {
        for (const PDFAutoTakeoffProposal& proposal : proposals)
        {
            if (proposal.kind == kind && proposal.layer == layer)
            {
                return &proposal;
            }
        }
        return nullptr;
    }
};

void AutoTakeoffTest::joinTouchingLines()
{
    // Three lines of a path written in any order and direction, one repeated
    const std::vector<std::vector<QPointF>> lines = { { QPointF(100, 0), QPointF(100, 50) },
                                                      { QPointF(0, 0), QPointF(50, 0) },
                                                      { QPointF(100, 0), QPointF(50.3, 0.2) },
                                                      { QPointF(50, 0), QPointF(0, 0) } };

    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines(lines, 0.75, 0.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY(!pieces.front().isClosed);
    QCOMPARE(pieces.front().gapCount, 0);
    QVERIFY(std::abs(pieces.front().value - 150.0) < 0.5);
    QCOMPARE(pieces.front().points.size(), size_t(4));
}

void AutoTakeoffTest::joinDashedLine()
{
    // Dashes of 10 with gaps of 5 along an L shaped line, the gaps are counted in the length
    std::vector<std::vector<QPointF>> lines;
    for (PDFReal x = 0.0; x < 200.0; x += 15.0)
    {
        lines.push_back({ QPointF(x, 100), QPointF(qMin(x + 10.0, 200.0), 100) });
    }

    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines(lines, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    const PDFAutoTakeoffPiece& piece = pieces.front();
    QCOMPARE(piece.gapCount, int(lines.size()) - 1);
    QVERIFY(std::abs(piece.value - 200.0) < 1e-6);
    QVERIFY(std::abs(piece.gapLength - 5.0 * (lines.size() - 1)) < 1e-6);

    // Gaps larger than the tolerance are not bridged
    QCOMPARE(PDFAutoTakeoff::joinLines(lines, 0.75, 4.0).size(), lines.size());

    // Dashes along a circle (direction changes slowly)
    std::vector<std::vector<QPointF>> arc;
    for (int i = 0; i < 36; ++i)
    {
        const PDFReal a1 = qDegreesToRadians(i * 10.0);
        const PDFReal a2 = qDegreesToRadians(i * 10.0 + 6.0);
        arc.push_back({ QPointF(100 * std::cos(a1), 100 * std::sin(a1)), QPointF(100 * std::cos(a2), 100 * std::sin(a2)) });
    }
    const std::vector<PDFAutoTakeoffPiece> circle = PDFAutoTakeoff::joinLines(arc, 0.75, 14.0);
    QCOMPARE(circle.size(), size_t(1));
    QVERIFY(circle.front().isClosed);
    QCOMPARE(circle.front().gapCount, 36);
}

void AutoTakeoffTest::dashesOfOtherDirectionsNotJoined()
{
    // Parallel lines side by side and a perpendicular line near the end are not a gap
    const std::vector<std::vector<QPointF>> lines = { { QPointF(0, 0), QPointF(50, 0) },
                                                      { QPointF(0, 5), QPointF(50, 5) },
                                                      { QPointF(55, -20), QPointF(55, 20) } };
    QCOMPARE(PDFAutoTakeoff::joinLines(lines, 0.75, 14.0).size(), size_t(3));
}

void AutoTakeoffTest::junctionsSplitRuns()
{
    // A T junction: three runs meeting at one point, the stub is not joined across the junction
    const std::vector<std::vector<QPointF>> lines = { { QPointF(0, 0), QPointF(100, 0) },
                                                      { QPointF(100, 0), QPointF(200, 0) },
                                                      { QPointF(100, 0), QPointF(100, 80) } };
    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines(lines, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(3));

    PDFReal total = 0.0;
    for (const PDFAutoTakeoffPiece& piece : pieces)
    {
        total += piece.value;
    }
    QVERIFY(std::abs(total - 280.0) < 1e-6);
}

void AutoTakeoffTest::closedRuns()
{
    // Rectangle written as four separate lines
    const std::vector<std::vector<QPointF>> lines = { { QPointF(0, 0), QPointF(100, 0) },
                                                      { QPointF(100, 0), QPointF(100, 50) },
                                                      { QPointF(100, 50), QPointF(0, 50) },
                                                      { QPointF(0, 50), QPointF(0, 0) } };
    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines(lines, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY(pieces.front().isClosed);
    QCOMPARE(pieces.front().points.size(), size_t(4));
    QVERIFY(std::abs(pieces.front().value - 300.0) < 1e-6);
}

void AutoTakeoffTest::overlappingLinesTakenOnce()
{
    auto getTotal = [](const std::vector<PDFAutoTakeoffPiece>& pieces)
    {
        PDFReal total = 0.0;
        for (const PDFAutoTakeoffPiece& piece : pieces)
        {
            total += piece.value;
        }
        return total;
    };

    // A line drawn once whole and once as its two halves is 100 pt, not 200 pt
    std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(100, 0) },
                                                                          { QPointF(0, 0), QPointF(50, 0) },
                                                                          { QPointF(50, 0), QPointF(100, 0) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY(std::abs(pieces.front().value - 100.0) < 1e-6);

    // Lines overlapping in a part of their length: 0 - 100 and 60 - 150 are 150 pt
    pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(100, 0) }, { QPointF(150, 0.2), QPointF(60, 0.1) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY2(std::abs(pieces.front().value - 150.0) < 0.5, qPrintable(QString::number(pieces.front().value)));

    // A short line drawn over the middle of a long oblique one, and a third one over both
    pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(300, 400) },
                                         { QPointF(60, 80), QPointF(180, 240) },
                                         { QPointF(120, 160), QPointF(240, 320) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY2(std::abs(pieces.front().value - 500.0) < 0.5, qPrintable(QString::number(pieces.front().value)));

    // Lines crossing or touching a line do not split it: the stub ends at the line,
    // the line stays one run (and a parallel line next to it is another run)
    pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(100, 0) },
                                         { QPointF(50, 0), QPointF(50, 40) },
                                         { QPointF(20, -30), QPointF(80, 30) },
                                         { QPointF(0, 3), QPointF(100, 3) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(4));
    QVERIFY(std::abs(getTotal(pieces) - (100.0 + 40.0 + std::hypot(60.0, 60.0) + 100.0)) < 1e-6);
}

void AutoTakeoffTest::openingsNotBridged()
{
    // A curb with a driveway opening of 8.6 pt (12 ft at 1 in = 100 ft): two runs,
    // the opening is not a part of the length
    std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(100, 0) }, { QPointF(108.6, 0), QPointF(200, 0) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(2));
    QCOMPARE(pieces[0].gapCount, 0);
    QCOMPARE(pieces[1].gapCount, 0);
    QVERIFY(std::abs(pieces[0].value + pieces[1].value - 191.4) < 1e-6);

    // A long curb with three openings
    pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(200, 0) },
                                         { QPointF(210, 0), QPointF(420, 0) },
                                         { QPointF(430, 0), QPointF(600, 0) },
                                         { QPointF(612, 0), QPointF(900, 0) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(4));

    // Two dashes of a dashed line are one run with the gap
    pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(36, 0) }, { QPointF(48, 0), QPointF(84, 0) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    QCOMPARE(pieces.front().gapCount, 1);
    QVERIFY(std::abs(pieces.front().value - 84.0) < 1e-6);

    // A center line (long dash, gap, short dash, gap) is one run
    std::vector<std::vector<QPointF>> centerLine;
    for (PDFReal x = 0.0; x < 400.0; x += 60.0)
    {
        centerLine.push_back({ QPointF(x, 0), QPointF(x + 40.0, 0) });
        centerLine.push_back({ QPointF(x + 46.0, 0), QPointF(x + 54.0, 0) });
    }
    pieces = PDFAutoTakeoff::joinLines(centerLine, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY(PDFAutoTakeoff::isDashedRun(pieces.front()));

    PDFAutoTakeoffPiece piece;
    piece.value = 200.0;
    piece.gapCount = 1;
    piece.gapLength = 8.6;
    QVERIFY(!PDFAutoTakeoff::isDashedRun(piece));
    piece.gapCount = 0;
    piece.gapLength = 0.0;
    QVERIFY(!PDFAutoTakeoff::isDashedRun(piece));
}

void AutoTakeoffTest::secondLines()
{
    using Helper = AutoTakeoffTestHelper;

    // A curb drawn by its two faces 1.2 pt apart (a 6 in curb at 1 in = 30 ft) with
    // a corner, another curb 30 pt away, and a short line crossing the curb
    std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::joinLines({ { QPointF(0, 0), QPointF(200, 0), QPointF(200, 100) },
                                                                          { QPointF(0, 1.2), QPointF(198.8, 1.2), QPointF(198.8, 100) },
                                                                          { QPointF(0, 30), QPointF(150, 30) },
                                                                          { QPointF(100, -20), QPointF(100, 20) } }, 0.75, 14.0);
    QCOMPARE(pieces.size(), size_t(4));
    QCOMPARE(PDFAutoTakeoff::markSecondLines(pieces, 4.0), 1);

    PDFReal total = 0.0;
    for (const PDFAutoTakeoffPiece& piece : pieces)
    {
        if (piece.isSecondLine)
        {
            // The shorter (inner) face
            QVERIFY(std::abs(piece.value - 297.6) < 1e-6);
        }
        else
        {
            total += piece.value;
        }
    }
    QVERIFY(std::abs(total - (300.0 + 150.0 + 40.0)) < 1e-6);

    // Lines farther than the distance are both runs
    QCOMPARE(PDFAutoTakeoff::markSecondLines(pieces, 1.0), 0);
    QVERIFY(PDFAutoTakeoff::isAlong({ QPointF(10, 2), QPointF(90, 2) }, false, { QPointF(0, 0), QPointF(100, 0) }, false, 3.0));
    QVERIFY(!PDFAutoTakeoff::isAlong({ QPointF(10, 2), QPointF(190, 2) }, false, { QPointF(0, 0), QPointF(100, 0) }, false, 3.0));
    QVERIFY(!PDFAutoTakeoff::isAlong({ QPointF(50, -40), QPointF(50, 40) }, false, { QPointF(0, 0), QPointF(100, 0) }, false, 3.0));

    // The proposal of a page: the second face is marked, the proposal is one curb
    QByteArray content = "/OC /L0 BDC 0 G 0.5 w 100 100 m 500 100 l S 100 101.5 m 500 101.5 l S EMC\n";
    const PDFDocument document = Helper::createDocument(content, { "C-CURB" });
    const PDFAutoTakeoffProposals proposals = PDFAutoTakeoff::findProposals(&document, 0, PDFAutoTakeoffSettings());
    QCOMPARE(proposals.size(), size_t(1));
    QCOMPARE(proposals.front().pieces.size(), size_t(2));
    QCOMPARE(proposals.front().getSecondLineCount(), 1);
    QVERIFY(!proposals.front().pieces[0].isSecondLine);
    QVERIFY(proposals.front().pieces[1].isSecondLine);

    PDFAutoTakeoffSettings settings;
    settings.doubleLineDistance = 0.0;
    QCOMPARE(PDFAutoTakeoff::findProposals(&document, 0, settings).front().getSecondLineCount(), 0);
}

void AutoTakeoffTest::measuredPieces()
{
    using Helper = AutoTakeoffTestHelper;

    // Three conduits and a filled pad, two conduits and the pad are measured by markups already
    QByteArray content = "/OC /L0 BDC 1 0 0 RG 1 w 100 100 m 400 100 l 400 300 l S 100 500 m 400 500 l S 100 600 m 400 600 l S EMC\n";
    content += "/OC /L1 BDC 0 0.6 0 rg 600 100 200 150 re f EMC\n";
    PDFDocument document = Helper::createDocument(content, { "E-CONDUIT", "P-CONCRETE" });

    PDFAutoTakeoffProposals proposals = PDFAutoTakeoff::findProposals(&document, 0, PDFAutoTakeoffSettings());
    QCOMPARE(proposals.size(), size_t(2));
    QCOMPARE(PDFAutoTakeoff::markMeasuredPieces(proposals, &document), 0);

    {
        PDFDocumentBuilder builder(&document);
        const PDFObjectReference page = document.getCatalog()->getPage(0)->getPageReference();
        builder.createAnnotationPolyline(page, QPolygonF({ QPointF(100.1, 100), QPointF(400, 100.2), QPointF(400, 300) }), 1.0, QColor(), Qt::red, "Author", "Conduit", "500 ft",
                                         AnnotationLineEnding::None, AnnotationLineEnding::None);
        builder.createAnnotationPolygon(page, QPolygonF({ QPointF(600, 100), QPointF(800, 100), QPointF(800, 250), QPointF(600, 250) }), 1.0, Qt::green, Qt::green, "Author", "Pad", "30000 sq ft");

        // A straight run is measured by a longer polyline along it
        builder.createAnnotationPolyline(page, QPolygonF({ QPointF(90, 600.3), QPointF(400, 600) }), 1.0, QColor(), Qt::red, "Author", "Conduit", "300 ft",
                                         AnnotationLineEnding::None, AnnotationLineEnding::None);

        // A markup next to the other conduit, and a line crossing it, do not measure it
        builder.createAnnotationPolyline(page, QPolygonF({ QPointF(100, 510), QPointF(400, 510) }), 1.0, QColor(), Qt::red, "Author", "Note", QString(),
                                         AnnotationLineEnding::None, AnnotationLineEnding::None);
        builder.createAnnotationPolyline(page, QPolygonF({ QPointF(250, 450), QPointF(250, 550) }), 1.0, QColor(), Qt::red, "Author", "Note", QString(),
                                         AnnotationLineEnding::None, AnnotationLineEnding::None);
        document = builder.build();
    }

    QCOMPARE(PDFAutoTakeoff::markMeasuredPieces(proposals, &document), 3);
    for (const PDFAutoTakeoffProposal& proposal : proposals)
    {
        const bool isRun = proposal.kind == PDFAutoTakeoffKind::Run;
        QCOMPARE(proposal.pieces.size(), size_t(isRun ? 3 : 1));
        QCOMPARE(proposal.getMeasuredCount(), isRun ? 2 : 1);
        for (const PDFAutoTakeoffPiece& piece : proposal.pieces)
        {
            // The conduit at y = 500 has only a markup next to it
            QCOMPARE(piece.isMeasured, !isRun || piece.points.front().y() != 500.0);
        }
    }

    // Marked again for the document without the markups
    const PDFDocument plainDocument = Helper::createDocument(content, { "E-CONDUIT", "P-CONCRETE" });
    QCOMPARE(PDFAutoTakeoff::markMeasuredPieces(proposals, &plainDocument), 0);
    QCOMPARE(proposals.front().getMeasuredCount(), 0);
}

void AutoTakeoffTest::uniteTriangles()
{
    // A solid hatch written as triangles (CAD), another square far away and a tiny symbol
    std::vector<std::vector<QPolygonF>> fills;
    fills.push_back({ QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 100) }) });
    fills.push_back({ QPolygonF({ QPointF(0, 0), QPointF(0, 100), QPointF(100, 100) }) });     // other orientation
    fills.push_back({ QPolygonF({ QPointF(100, 0), QPointF(160, 0), QPointF(160, 100), QPointF(100, 100) }) });
    fills.push_back({ QPolygonF({ QPointF(500, 500), QPointF(550, 500), QPointF(550, 550), QPointF(500, 550) }) });
    fills.push_back({ QPolygonF({ QPointF(900, 900), QPointF(903, 900), QPointF(903, 903) }) });

    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::uniteFills(fills, { }, 100.0);
    QCOMPARE(pieces.size(), size_t(2));
    QVERIFY(std::abs(pieces[0].value - 16000.0) < 5.0);
    QVERIFY(pieces[0].holes.empty());
    QVERIFY(std::abs(pieces[1].value - 2500.0) < 5.0);
}

void AutoTakeoffTest::uniteWithHoles()
{
    // A path of two subpaths filled by the even-odd rule: a square with a hole (island in the paving)
    std::vector<std::vector<QPolygonF>> fills;
    fills.push_back({ QPolygonF({ QPointF(0, 0), QPointF(200, 0), QPointF(200, 200), QPointF(0, 200) }),
                      QPolygonF({ QPointF(50, 50), QPointF(150, 50), QPointF(150, 150), QPointF(50, 150) }) });

    std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::uniteFills(fills, { Qt::OddEvenFill }, 100.0);
    QCOMPARE(pieces.size(), size_t(1));
    QCOMPARE(pieces.front().holes.size(), size_t(1));
    QVERIFY(std::abs(pieces.front().value - 30000.0) < 5.0);

    // The same subpaths of the same direction by the nonzero rule are filled completely
    pieces = PDFAutoTakeoff::uniteFills(fills, { Qt::WindingFill }, 100.0);
    QCOMPARE(pieces.size(), size_t(1));
    QVERIFY(pieces.front().holes.empty());
    QVERIFY(std::abs(pieces.front().value - 40000.0) < 5.0);
}

void AutoTakeoffTest::hatchOfDots()
{
    // Dots of a spacing 4 in a rectangle 100 x 60 and in a rectangle 40 x 40 far away
    std::vector<std::vector<QPointF>> elements;
    for (PDFReal y = 0.0; y <= 60.0; y += 4.0)
    {
        for (PDFReal x = 0.0; x <= 100.0; x += 4.0)
        {
            elements.push_back({ QPointF(x, y) });
        }
    }
    for (PDFReal y = 300.0; y <= 340.0; y += 4.0)
    {
        for (PDFReal x = 300.0; x <= 340.0; x += 4.0)
        {
            elements.push_back({ QPointF(x, y), QPointF(x + 0.3, y) });
        }
    }

    QVERIFY(PDFAutoTakeoff::isHatchLike(elements, 30));
    const PDFReal spacing = PDFAutoTakeoff::estimateHatchSpacing(elements);
    QVERIFY2(spacing > 3.5 && spacing < 4.5, qPrintable(QString::number(spacing)));

    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::closeHatch(elements, { }, 0.6 * spacing, 200.0);
    QCOMPARE(pieces.size(), size_t(2));
    QVERIFY2(std::abs(pieces[0].value - 6000.0) < 300.0, qPrintable(QString::number(pieces[0].value)));
    QVERIFY(pieces[0].holes.empty());
    QVERIFY2(std::abs(pieces[1].value - 1600.0 - 12.0) < 150.0, qPrintable(QString::number(pieces[1].value)));

    // Too small a distance does not join the dots
    QVERIFY(PDFAutoTakeoff::closeHatch(elements, { }, 1.0, 200.0).empty());

    // Small filled squares of a pattern (dots written as fills)
    std::vector<QPolygonF> polygons;
    for (PDFReal y = 0.0; y <= 60.0; y += 4.0)
    {
        for (PDFReal x = 0.0; x <= 100.0; x += 4.0)
        {
            polygons.push_back(QPolygonF(QRectF(x, y, 0.5, 0.5)));
        }
    }
    const std::vector<PDFAutoTakeoffPiece> filledDots = PDFAutoTakeoff::closeHatch({ }, polygons, 2.4, 200.0);
    QCOMPARE(filledDots.size(), size_t(1));
    QVERIFY2(std::abs(filledDots[0].value - 6030.0) < 300.0, qPrintable(QString::number(filledDots[0].value)));
}

void AutoTakeoffTest::hatchOfLines()
{
    // Diagonal lines of a hatch clipped by a square 100 x 100 with a square hole 30 x 30 in the middle
    QPainterPath area;
    area.addRect(0, 0, 100, 100);
    QPainterPath hole;
    hole.addRect(35, 35, 30, 30);
    area = area.subtracted(hole);

    std::vector<std::vector<QPointF>> elements;
    for (PDFReal offset = -100.0; offset <= 100.0; offset += 5.0)
    {
        // Sample the diagonal line and keep the parts inside of the area
        std::vector<QPointF> part;
        for (PDFReal t = 0.0; t <= 100.0; t += 0.25)
        {
            const QPointF point(t, t + offset);
            if (area.contains(point))
            {
                part.push_back(point);
            }
            else if (!part.empty())
            {
                elements.push_back({ part.front(), part.back() });
                part.clear();
            }
        }
        if (!part.empty())
        {
            elements.push_back({ part.front(), part.back() });
        }
    }

    QVERIFY(PDFAutoTakeoff::isHatchLike(elements, 30));
    const PDFReal spacing = PDFAutoTakeoff::estimateHatchSpacing(elements);
    QVERIFY2(spacing > 3.0 && spacing < 7.5, qPrintable(QString::number(spacing)));

    const std::vector<PDFAutoTakeoffPiece> pieces = PDFAutoTakeoff::closeHatch(elements, { }, 0.6 * spacing, 100.0);
    QCOMPARE(pieces.size(), size_t(1));
    QCOMPARE(pieces.front().holes.size(), size_t(1));
    QVERIFY2(std::abs(pieces.front().value - 9100.0) < 600.0, qPrintable(QString::number(pieces.front().value)));
}

void AutoTakeoffTest::hatchLikeElements()
{
    // Letters of a text drawn by lines: lengths and directions vary
    std::vector<std::vector<QPointF>> text;
    for (int i = 0; i < 60; ++i)
    {
        const PDFReal x = i * 7.0;
        text.push_back({ QPointF(x, 0), QPointF(x + 2.0 + (i % 5), 9.0 - (i % 7)) });
        text.push_back({ QPointF(x, 0), QPointF(x, 3.0 + (i % 4) * 2.0), QPointF(x + 4.0, 9.0) });
    }
    QVERIFY(!PDFAutoTakeoff::isHatchLike(text, 30));

    // Too few elements
    std::vector<std::vector<QPointF>> dots;
    for (int i = 0; i < 10; ++i)
    {
        dots.push_back({ QPointF(i * 4.0, 0) });
    }
    QVERIFY(!PDFAutoTakeoff::isHatchLike(dots, 30));
}

void AutoTakeoffTest::layerNames()
{
    QVERIFY(PDFAutoTakeoff::isHatchLayer("P-DRIVEWAY-HATCH"));
    QVERIFY(PDFAutoTakeoff::isHatchLayer("C-PAVE-PATT"));
    QVERIFY(!PDFAutoTakeoff::isHatchLayer("P-HATCHERY"));
    QVERIFY(!PDFAutoTakeoff::isHatchLayer("P-DRIVEWAY"));

    QVERIFY(PDFAutoTakeoff::isSuggestedLayer("E-CONDUIT", PDFAutoTakeoffKind::Run));
    QVERIFY(PDFAutoTakeoff::isSuggestedLayer("X-UTILITY-ELECTRIC", PDFAutoTakeoffKind::Run));
    QVERIFY(PDFAutoTakeoff::isSuggestedLayer("E-UG", PDFAutoTakeoffKind::Run));
    QVERIFY(PDFAutoTakeoff::isSuggestedLayer("P-CURB", PDFAutoTakeoffKind::Run));
    QVERIFY(!PDFAutoTakeoff::isSuggestedLayer("P-BUILDING", PDFAutoTakeoffKind::Run));
    QVERIFY(!PDFAutoTakeoff::isSuggestedLayer("E-CONDUIT", PDFAutoTakeoffKind::Area));
    QVERIFY(PDFAutoTakeoff::isSuggestedLayer("P-DRIVEWAY-HATCH", PDFAutoTakeoffKind::Area));
    QVERIFY(PDFAutoTakeoff::isSuggestedLayer("C-ASPHALT", PDFAutoTakeoffKind::Area));
    QVERIFY(!PDFAutoTakeoff::isSuggestedLayer(QString(), PDFAutoTakeoffKind::Area));

    PDFAutoTakeoffProposal proposal;
    proposal.kind = PDFAutoTakeoffKind::Area;
    proposal.source = PDFAutoTakeoffSource::Hatch;
    proposal.layer = "P-DRIVEWAY-HATCH";
    QCOMPARE(proposal.getSuggestedName(), QString("Driveway"));
    proposal.layer = "Lighting Plan-4-23-25 Revised$0$EX-UTILITY_ELECTRIC";
    QCOMPARE(proposal.getSuggestedName(), QString("Utility Electric"));
    proposal.layer = "E-CONDUIT-UG";
    QCOMPARE(proposal.getSuggestedName(), QString("Conduit Ug"));
    proposal.layer = "LK-TREE-050M";
    QCOMPARE(proposal.getSuggestedName(), QString("Tree 050m"));
    proposal.color = QColor(128, 128, 128);
    proposal.layer = "0";
    QCOMPARE(proposal.getSuggestedName(), QString("Gray Hatch Area"));

    proposal.layer.clear();
    proposal.kind = PDFAutoTakeoffKind::Run;
    proposal.source = PDFAutoTakeoffSource::Lines;
    proposal.lineStyle = PDFAutoTakeoffLineStyle::Dashed;
    proposal.color = Qt::red;
    proposal.lineWidth = 1.44;
    QCOMPARE(proposal.getSuggestedName(), QString("Dashed Red Line"));
    QCOMPARE(proposal.getDescription(), QString("red dashed line, 1.44 pt"));

    // Keys differ by the line style and the width, not by the page
    PDFAutoTakeoffProposal other = proposal;
    other.pageIndex = 5;
    QCOMPARE(other.getKey(), proposal.getKey());
    other.lineStyle = PDFAutoTakeoffLineStyle::Continuous;
    QVERIFY(other.getKey() != proposal.getKey());
    other = proposal;
    other.lineWidth = 0.72;
    QVERIFY(other.getKey() != proposal.getKey());
}

void AutoTakeoffTest::colorNames()
{
    QCOMPARE(PDFAutoTakeoff::getColorName(Qt::black), QString("black"));
    QCOMPARE(PDFAutoTakeoff::getColorName(QColor(128, 128, 128)), QString("gray"));
    QCOMPARE(PDFAutoTakeoff::getColorName(QColor(255, 0, 0)), QString("red"));
    QCOMPARE(PDFAutoTakeoff::getColorName(QColor(0, 0, 255)), QString("blue"));
    QCOMPARE(PDFAutoTakeoff::getColorName(QColor(0, 180, 0)), QString("green"));
    QCOMPARE(PDFAutoTakeoff::getColorName(QColor(255, 128, 0)), QString("orange"));
    QCOMPARE(PDFAutoTakeoff::getColorName(QColor(0, 0, 90)), QString("dark blue"));
}

void AutoTakeoffTest::proposalsOfPage()
{
    using Helper = AutoTakeoffTestHelper;

    QByteArray content;

    // Conduit: red dashed polyline of separate dashes on layer E-CONDUIT, 200 + 150 pt long
    content += "/OC /L0 BDC 1 0 0 RG 1.5 w\n";
    content += Helper::dashedLine(QPointF(100, 100), QPointF(300, 100), 10, 4);
    content += Helper::dashedLine(QPointF(300, 100), QPointF(300, 250), 10, 4);
    content += "EMC\n";

    // Paving: dot hatch on layer P-PAVING-HATCH, 200 x 100, and its outline on layer P-PAVING
    content += "/OC /L1 BDC 0.5 G 0 w\n";
    content += Helper::dotHatch(QRectF(500, 300, 200, 100), 4.0);
    content += "EMC\n/OC /L2 BDC 0 G 0.7 w 500 300 200 100 re S EMC\n";

    // A solid green fill in the default layer (no layer), written as two triangles
    content += "0 0.6 0 rg 800 100 m 900 100 l 900 180 l f 800 100 m 800 180 l 900 180 l f\n";

    // A small symbol and white masks are not proposed
    content += "0 g 50 50 3 3 re f 1 1 1 rg 600 600 50 50 re f\n";

    // Text drawn by lines of the layer of annotations
    content += "/OC /L3 BDC 0 G 0.3 w 700 700 m 702 709 l 704 700 l S 706 700 m 706 709 l S EMC\n";

    const PDFDocument document = Helper::createDocument(content, { "E-CONDUIT", "P-PAVING-HATCH", "P-PAVING", "G-ANNO-TEXT" });
    QVERIFY(document.getCatalog()->getPageCount() == 1);

    PDFAutoTakeoffSettings settings;
    const PDFAutoTakeoffProposals proposals = PDFAutoTakeoff::findProposals(&document, 0, settings);

    const PDFAutoTakeoffProposal* conduit = Helper::find(proposals, PDFAutoTakeoffKind::Run, "E-CONDUIT");
    QVERIFY(conduit);
    QVERIFY(conduit->isSuggested);
    QCOMPARE(conduit->lineStyle, PDFAutoTakeoffLineStyle::Dashed);
    QCOMPARE(conduit->pieces.size(), size_t(1));
    QVERIFY2(std::abs(conduit->getTotal() - 350.0) < 2.0, qPrintable(QString::number(conduit->getTotal())));
    QCOMPARE(conduit->color, QColor(Qt::red));
    QVERIFY(std::abs(conduit->lineWidth - 1.5) < 0.01);
    QCOMPARE(conduit->getSuggestedName(), QString("Conduit"));

    // Suggested proposals come first
    QCOMPARE(&proposals.front(), conduit);

    const PDFAutoTakeoffProposal* paving = Helper::find(proposals, PDFAutoTakeoffKind::Area, "P-PAVING-HATCH");
    QVERIFY(paving);
    QVERIFY(paving->isSuggested);
    QCOMPARE(paving->source, PDFAutoTakeoffSource::Hatch);
    QCOMPARE(paving->pieces.size(), size_t(1));
    QVERIFY2(std::abs(paving->getTotal() - 20000.0) < 1000.0, qPrintable(QString::number(paving->getTotal())));
    QVERIFY(!Helper::find(proposals, PDFAutoTakeoffKind::Run, "P-PAVING-HATCH"));

    // The outline of the paving is a closed run
    const PDFAutoTakeoffProposal* outline = Helper::find(proposals, PDFAutoTakeoffKind::Run, "P-PAVING");
    QVERIFY(outline);
    QVERIFY(!outline->isSuggested);
    QCOMPARE(outline->pieces.size(), size_t(1));
    QVERIFY(outline->pieces.front().isClosed);
    QVERIFY(std::abs(outline->getTotal() - 600.0) < 1e-3);

    const PDFAutoTakeoffProposal* fill = Helper::find(proposals, PDFAutoTakeoffKind::Area, QString());
    QVERIFY(fill);
    QCOMPARE(fill->source, PDFAutoTakeoffSource::Fill);
    QCOMPARE(fill->pieces.size(), size_t(1));
    QVERIFY(std::abs(fill->getTotal() - 8000.0) < 5.0);
    QCOMPARE(fill->getSuggestedName(), QString("Green Area"));

    // Nothing else (the symbol, the white mask and the text)
    QCOMPARE(proposals.size(), size_t(4));

    // Only runs
    settings.findAreas = false;
    for (const PDFAutoTakeoffProposal& proposal : PDFAutoTakeoff::findProposals(&document, 0, settings))
    {
        QCOMPARE(proposal.kind, PDFAutoTakeoffKind::Run);
    }

    // Longer minimal run
    settings = PDFAutoTakeoffSettings();
    settings.minimalRunLength = 400.0;
    QVERIFY(!Helper::find(PDFAutoTakeoff::findProposals(&document, 0, settings), PDFAutoTakeoffKind::Run, "E-CONDUIT"));

    // Invalid page
    QVERIFY(PDFAutoTakeoff::findProposals(&document, 1, settings).empty());
    QVERIFY(PDFAutoTakeoff::findProposals(nullptr, 0, settings).empty());
}

void AutoTakeoffTest::proposalsWithoutLayers()
{
    using Helper = AutoTakeoffTestHelper;

    // Two runs of the same color and width, one blue run, all continuous; a dashed red run
    QByteArray content = "1 0 0 RG 1 w 100 100 m 400 100 l S 100 200 m 250 200 l 250 300 l S\n";
    content += "0 0 1 RG 1 w 100 400 m 300 400 l S\n";
    content += "1 0 0 RG 1 w\n" + Helper::dashedLine(QPointF(500, 500), QPointF(800, 500), 12, 6);

    const PDFDocument document = Helper::createDocument(content);
    const PDFAutoTakeoffProposals proposals = PDFAutoTakeoff::findProposals(&document, 0, PDFAutoTakeoffSettings());
    QCOMPARE(proposals.size(), size_t(3));

    // Sorted by the total (no layer suggests anything)
    QCOMPARE(proposals[0].color, QColor(Qt::red));
    QCOMPARE(proposals[0].lineStyle, PDFAutoTakeoffLineStyle::Continuous);
    QCOMPARE(proposals[0].pieces.size(), size_t(2));
    QVERIFY(std::abs(proposals[0].getTotal() - 550.0) < 1e-3);
    QVERIFY(proposals[0].pathCount >= 2);

    QCOMPARE(proposals[1].lineStyle, PDFAutoTakeoffLineStyle::Dashed);
    QVERIFY(std::abs(proposals[1].getTotal() - 300.0) < 1.0);
    QVERIFY(proposals[1].getKey() != proposals[0].getKey());

    QCOMPARE(proposals[2].color, QColor(Qt::blue));
    QVERIFY(std::abs(proposals[2].getTotal() - 200.0) < 1e-3);
}

void AutoTakeoffTest::frameLeftOut()
{
    using Helper = AutoTakeoffTestHelper;

    // The frame of the sheet and a gray background are not a takeoff
    const QByteArray content = "0.9 g 0 0 1224 792 re f 0 G 2 w 20 20 1184 752 re S 0 G 1 w 100 100 m 300 100 l S\n";
    const PDFDocument document = Helper::createDocument(content);
    const PDFAutoTakeoffProposals proposals = PDFAutoTakeoff::findProposals(&document, 0, PDFAutoTakeoffSettings());
    QCOMPARE(proposals.size(), size_t(1));
    QVERIFY(std::abs(proposals.front().getTotal() - 200.0) < 1e-3);
}

void AutoTakeoffTest::cancellation()
{
    class Cancelled : public PDFOperationControl
    {
    public:
        virtual bool isOperationCancelled() const override { return true; }
    } cancelled;

    const PDFDocument document = AutoTakeoffTestHelper::createDocument("0 G 1 w 100 100 m 300 100 l S\n");
    QVERIFY(!PDFAutoTakeoff::findProposals(&document, 0, PDFAutoTakeoffSettings()).empty());
    QVERIFY(PDFAutoTakeoff::findProposals(&document, 0, PDFAutoTakeoffSettings(), &cancelled).empty());
}

void AutoTakeoffTest::realDocument()
{
    // PDF4QT_AUTO_TAKEOFF_TEST_FILE = plan set, the proposals of each sheet are printed with the timings,
    // PDF4QT_AUTO_TAKEOFF_TEST_IMAGE = image file name with %1 (page number), the proposals are drawn,
    // PDF4QT_AUTO_TAKEOFF_TEST_FILTER = only the proposals, whose description contains the text, are drawn
    const QString fileName = qEnvironmentVariable("PDF4QT_AUTO_TAKEOFF_TEST_FILE");
    if (fileName.isEmpty())
    {
        QSKIP("PDF4QT_AUTO_TAKEOFF_TEST_FILE is not set");
    }

    PDFDocumentReader reader(nullptr, [](bool* ok) { *ok = false; return QString(); }, true, false);
    const PDFDocument document = reader.readFromFile(fileName);
    QVERIFY2(reader.getReadingResult() == PDFDocumentReader::Result::OK, qPrintable(fileName));

    const QString imageFileName = qEnvironmentVariable("PDF4QT_AUTO_TAKEOFF_TEST_IMAGE");
    const QString filter = qEnvironmentVariable("PDF4QT_AUTO_TAKEOFF_TEST_FILTER");
    for (size_t pageIndex = 0; pageIndex < document.getCatalog()->getPageCount(); ++pageIndex)
    {
        QElapsedTimer timer;
        timer.start();
        const std::vector<PDFAutoTakeoff::DrawnPath> paths = PDFAutoTakeoff::readPaths(&document, PDFInteger(pageIndex));
        const qint64 readTime = timer.restart();
        const QRectF mediaBox = document.getCatalog()->getPage(pageIndex)->getMediaBox();
        const PDFAutoTakeoffProposals proposals = PDFAutoTakeoff::createProposals(paths, mediaBox, PDFInteger(pageIndex), PDFAutoTakeoffSettings());
        const qint64 proposalTime = timer.elapsed();

        qInfo().noquote() << QString("Page %1: %2 paths read in %3 ms, %4 proposals in %5 ms").arg(pageIndex + 1).arg(paths.size()).arg(readTime).arg(proposals.size()).arg(proposalTime);
        for (const PDFAutoTakeoffProposal& proposal : proposals)
        {
            qInfo().noquote() << QString("  %1 %2 [%3] pieces %4 total %5 (paths %6) %7")
                                 .arg(proposal.kind == PDFAutoTakeoffKind::Run ? "RUN " : "AREA")
                                 .arg(proposal.isSuggested ? "*" : " ")
                                 .arg(proposal.getDescription())
                                 .arg(proposal.pieces.size())
                                 .arg(proposal.getTotal(), 0, 'f', 0)
                                 .arg(proposal.pathCount)
                                 .arg(proposal.getSuggestedName());
        }

        if (!imageFileName.isEmpty())
        {
            // Proposals drawn on a white page, 1 pt = 0.5 px (PDF4QT_AUTO_TAKEOFF_TEST_SCALE)
            const qreal scale = qEnvironmentVariableIsSet("PDF4QT_AUTO_TAKEOFF_TEST_SCALE") ? qEnvironmentVariable("PDF4QT_AUTO_TAKEOFF_TEST_SCALE").toDouble() : 0.5;
            QImage image(QSize(int(mediaBox.width() * scale), int(mediaBox.height() * scale)), QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setTransform(QTransform(scale, 0, 0, -scale, -mediaBox.left() * scale, mediaBox.bottom() * scale));
            for (const PDFAutoTakeoff::DrawnPath& path : paths)
            {
                painter.setPen(QPen(QColor(220, 220, 220), 0));
                for (const QPolygonF& subpath : path.subpaths)
                {
                    painter.drawPolyline(subpath);
                }
            }

            for (const PDFAutoTakeoffProposal& proposal : proposals)
            {
                if (!filter.isEmpty() && !proposal.getDescription().contains(filter))
                {
                    continue;
                }

                QColor color = proposal.isSuggested ? QColor(Qt::red) : QColor(Qt::blue);
                for (const PDFAutoTakeoffPiece& piece : proposal.pieces)
                {
                    if (proposal.kind == PDFAutoTakeoffKind::Area)
                    {
                        QPainterPath path;
                        path.addPolygon(QPolygonF(piece.points.begin(), piece.points.end()));
                        path.closeSubpath();
                        for (const auto& hole : piece.holes)
                        {
                            path.addPolygon(QPolygonF(hole.begin(), hole.end()));
                            path.closeSubpath();
                        }
                        color.setAlpha(90);
                        painter.setPen(QPen(Qt::darkMagenta, 1.0));
                        painter.setBrush(color);
                        painter.drawPath(path);
                    }
                    else
                    {
                        color.setAlpha(255);
                        painter.setPen(QPen(color, 2.0));
                        painter.setBrush(Qt::NoBrush);
                        QPolygonF polyline(piece.points.begin(), piece.points.end());
                        if (piece.isClosed)
                        {
                            polyline << piece.points.front();
                        }
                        painter.drawPolyline(polyline);
                    }
                }
            }
            painter.end();
            image.save(imageFileName.arg(pageIndex + 1));
        }
    }
}

void AutoTakeoffTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("AutoTakeoff");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());

    // The library of the user, which the editor window uses, starts empty
    QFile::remove(PDFTakeoffItemLibrary::getDefaultFileName());
}

void AutoTakeoffTest::editorWindow()
{
    using Helper = AutoTakeoffTestHelper;

    // Conduit (suggested dashed run), paving hatch (suggested area) and its outline (not suggested)
    QByteArray content;
    content += "/OC /L0 BDC 1 0 0 RG 1.5 w\n";
    content += Helper::dashedLine(QPointF(100, 100), QPointF(300, 100), 10, 4);
    content += Helper::dashedLine(QPointF(300, 100), QPointF(300, 250), 10, 4);
    content += "EMC\n/OC /L1 BDC 0.5 G 0 w\n";
    content += Helper::dotHatch(QRectF(500, 300, 200, 100), 4.0);
    content += "EMC\n/OC /L2 BDC 0 G 0.7 w 500 300 200 100 re S EMC\n";

    const QString fileName = m_temporaryDirectory.filePath("auto-takeoff.pdf");
    {
        PDFDocument document = Helper::createDocument(content, { "E-CONDUIT", "P-PAVING-HATCH", "P-PAVING" });
        PDFDocumentWriter writer(nullptr);
        QVERIFY(writer.write(fileName, &document, false));
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 10000);

    // Ribbon Measure > Takeoff > Auto Takeoff (the action belongs to the Dimensions plugin)
    QAction* autoTakeoffAction = nullptr;
    for (pdfviewer::PDFRibbonButton* button : window.findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() && button->getAction()->objectName() == QLatin1String("dimensiontool_AutoTakeoffAction"))
        {
            autoTakeoffAction = button->getAction();
            if (window.getRibbon())
            {
                pdfviewer::PDFRibbonGroup* group = window.getRibbon()->getPage("measure")->findGroup("takeoff");
                QVERIFY(group && group->isAncestorOf(button));
            }
        }
    }
    QVERIFY(autoTakeoffAction);
    QVERIFY(autoTakeoffAction->isEnabled());
    autoTakeoffAction->trigger();

    QDialog* dialog = window.findChild<QDialog*>("AutoTakeoffDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->isVisible());

    QTreeWidget* treeWidget = dialog->findChild<QTreeWidget*>("proposalsTreeWidget");
    QPushButton* createButton = dialog->findChild<QPushButton*>("createButton");
    QLabel* scaleLabel = dialog->findChild<QLabel*>("scaleLabel");
    QVERIFY(treeWidget && createButton && scaleLabel);
    dialog->findChild<QComboBox*>("scopeComboBox")->setCurrentIndex(0);
    dialog->findChild<QDoubleSpinBox*>("minimalLengthSpinBox")->setValue(0.0);
    dialog->findChild<QDoubleSpinBox*>("minimalAreaSpinBox")->setValue(0.0);
    dialog->findChild<QPushButton*>("findButton")->click();

    auto findRow = [treeWidget](const QString& kind, const QString& layer) -> QTreeWidgetItem*
    {
        for (int i = 0; i < treeWidget->topLevelItemCount(); ++i)
        {
            QTreeWidgetItem* item = treeWidget->topLevelItem(i);
            if (item->text(0).startsWith(kind) && item->text(0).contains(layer + QLatin1String(",")))
            {
                return item;
            }
        }
        return nullptr;
    };

    QTreeWidgetItem* conduitRow = findRow("Run", "E-CONDUIT");
    QTreeWidgetItem* pavingRow = findRow("Area", "P-PAVING-HATCH");
    QTreeWidgetItem* outlineRow = findRow("Run", "P-PAVING");
    QVERIFY2(conduitRow && pavingRow && outlineRow, qPrintable(QString::number(treeWidget->topLevelItemCount())));
    QCOMPARE(conduitRow->checkState(0), Qt::Checked);
    QCOMPARE(pavingRow->checkState(0), Qt::Checked);
    QCOMPARE(outlineRow->checkState(0), Qt::Unchecked);
    QCOMPARE(conduitRow->text(4), QString("New: Conduit"));
    QCOMPARE(pavingRow->text(4), QString("New: Paving"));
    QCOMPARE(conduitRow->childCount(), 1);

    // The editor has no scale of the sheet, the dialog says so
    QVERIFY(!scaleLabel->isHidden());

    // Selected row: its item can be changed, the sheet shows it
    treeWidget->setCurrentItem(conduitRow);
    QVERIFY(dialog->findChild<QComboBox*>("itemComboBox")->isEnabled());

    // Create: two new items in the library, the measured markups belong to them (one step of undo)
    createButton->click();
    const PDFTakeoffItemLibrary library = PDFTakeoffItemLibrary::load();
    const PDFTakeoffItem* conduit = library.findItemByName("Conduit");
    const PDFTakeoffItem* paving = library.findItemByName("Paving");
    QVERIFY(conduit && paving);
    QCOMPARE(conduit->kind, PDFTakeoffItemKind::Length);
    QCOMPARE(paving->kind, PDFTakeoffItemKind::Area);
    QCOMPARE(conduit->folder, QString("Auto Takeoff"));

    const PDFDocument* document = controller->getDocument();
    const std::vector<PDFObjectReference> conduitMarkups = PDFTakeoffItems::getItemAnnotations(document, conduit->id);
    const std::vector<PDFObjectReference> pavingMarkups = PDFTakeoffItems::getItemAnnotations(document, paving->id);
    QCOMPARE(conduitMarkups.size(), size_t(1));
    QCOMPARE(pavingMarkups.size(), size_t(1));

    PDFAnnotationPtr conduitAnnotation = PDFAnnotation::parse(&document->getStorage(), conduitMarkups.front());
    PDFAnnotationPtr pavingAnnotation = PDFAnnotation::parse(&document->getStorage(), pavingMarkups.front());
    QVERIFY(conduitAnnotation && pavingAnnotation);
    QCOMPARE(conduitAnnotation->getType(), AnnotationType::Polyline);
    QCOMPARE(pavingAnnotation->getType(), AnnotationType::Polygon);
    QCOMPARE(static_cast<const PDFMarkupAnnotation*>(conduitAnnotation.get())->getSubject(), QString("Conduit"));
    QVERIFY(!conduitAnnotation->getContents().isEmpty());

    // The polyline follows the conduit: 3 points, 350 pt
    const std::vector<QPointF> conduitPoints = static_cast<const PDFPolygonalGeometryAnnotation*>(conduitAnnotation.get())->getVertices();
    QCOMPARE(conduitPoints.size(), size_t(3));
    QVERIFY(QLineF(conduitPoints.front(), QPointF(100, 100)).length() < 6.0 || QLineF(conduitPoints.back(), QPointF(100, 100)).length() < 6.0);

    // Created rows leave the list, the outline stays
    QVERIFY(!findRow("Run", "E-CONDUIT"));
    QVERIFY(!findRow("Area", "P-PAVING-HATCH"));
    QVERIFY(findRow("Run", "P-PAVING"));

    // Found again with the markups on the sheet (the dialog asks for it after the
    // scale is set): the measured pieces are listed, but not checked, and nothing
    // is created twice
    QLabel* noteLabel = dialog->findChild<QLabel*>("noteLabel");
    QVERIFY(noteLabel && noteLabel->isHidden());
    dialog->findChild<QPushButton*>("findButton")->click();
    conduitRow = findRow("Run", "E-CONDUIT");
    pavingRow = findRow("Area", "P-PAVING-HATCH");
    QVERIFY(conduitRow && pavingRow);
    QCOMPARE(conduitRow->checkState(0), Qt::Unchecked);
    QCOMPARE(pavingRow->checkState(0), Qt::Unchecked);
    QVERIFY2(conduitRow->child(0)->text(0).contains("already measured"), qPrintable(conduitRow->child(0)->text(0)));
    QVERIFY(pavingRow->child(0)->text(0).contains("already measured"));
    QVERIFY(!noteLabel->isHidden());
    QVERIFY(noteLabel->text().contains("measured by a markup already"));
    QVERIFY(!createButton->isEnabled());
    QCOMPARE(PDFTakeoffItems::getItemAnnotations(controller->getDocument(), conduit->id).size(), size_t(1));

    // Undo removes the markups
    QAction* undoAction = window.findChild<QAction*>("actionUndo");
    QVERIFY(undoAction && undoAction->isEnabled());
    undoAction->trigger();
    QVERIFY(PDFTakeoffItems::getItemAnnotations(controller->getDocument(), conduit->id).empty());
    QVERIFY(PDFTakeoffItems::getItemAnnotations(controller->getDocument(), paving->id).empty());

    // Found again: the items used last time are offered for the proposals drawn the same way
    dialog->findChild<QPushButton*>("findButton")->click();
    conduitRow = findRow("Run", "E-CONDUIT");
    QVERIFY(conduitRow);
    QCOMPARE(conduitRow->text(4), conduit->getPath());
    QCOMPARE(conduitRow->checkState(0), Qt::Checked);
    QVERIFY(noteLabel->isHidden());

    // Unchecked pieces are not created
    conduitRow->setCheckState(0, Qt::Unchecked);
    findRow("Area", "P-PAVING-HATCH")->setCheckState(0, Qt::Unchecked);
    createButton->click();
    QVERIFY(PDFTakeoffItems::getItemAnnotations(controller->getDocument(), conduit->id).empty());

    dialog->close();
}

void AutoTakeoffTest::screenshot()
{
    // PDF4QT_AUTO_TAKEOFF_SCREENSHOT_FILE = file, PDF4QT_AUTO_TAKEOFF_SCREENSHOT = image of the window
    // (the dialog goes to <image>-dialog.png), PDF4QT_AUTO_TAKEOFF_SCREENSHOT_PAGE = page index,
    // PDF4QT_AUTO_TAKEOFF_SCREENSHOT_ROW = selected row (its pieces are shown on the sheet)
    const QString fileName = qEnvironmentVariable("PDF4QT_AUTO_TAKEOFF_SCREENSHOT_FILE");
    const QString imageFileName = qEnvironmentVariable("PDF4QT_AUTO_TAKEOFF_SCREENSHOT");
    if (fileName.isEmpty() || imageFileName.isEmpty())
    {
        QSKIP("PDF4QT_AUTO_TAKEOFF_SCREENSHOT_FILE and PDF4QT_AUTO_TAKEOFF_SCREENSHOT are not set");
    }

    pdfviewer::PDFEditorMainWindow window;
    window.resize(1600, 1000);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    pdfviewer::PDFProgramController* controller = window.getProgramController();
    controller->openDocument(fileName);
    QTRY_VERIFY_WITH_TIMEOUT(controller->getDocument() != nullptr, 60000);
    controller->getPdfWidget()->getDrawWidgetProxy()->goToPage(qEnvironmentVariableIntValue("PDF4QT_AUTO_TAKEOFF_SCREENSHOT_PAGE"));
    QTest::qWait(500);

    QAction* autoTakeoffAction = nullptr;
    for (pdfviewer::PDFRibbonButton* button : window.findChildren<pdfviewer::PDFRibbonButton*>())
    {
        if (button->getAction() && button->getAction()->objectName() == QLatin1String("dimensiontool_AutoTakeoffAction"))
        {
            autoTakeoffAction = button->getAction();
        }
    }
    QVERIFY(autoTakeoffAction);
    autoTakeoffAction->trigger();

    QDialog* dialog = window.findChild<QDialog*>("AutoTakeoffDialog");
    QVERIFY(dialog);
    dialog->findChild<QComboBox*>("scopeComboBox")->setCurrentIndex(0);
    dialog->findChild<QPushButton*>("findButton")->click();

    QTreeWidget* treeWidget = dialog->findChild<QTreeWidget*>("proposalsTreeWidget");
    const int row = qEnvironmentVariableIntValue("PDF4QT_AUTO_TAKEOFF_SCREENSHOT_ROW");
    if (row < treeWidget->topLevelItemCount())
    {
        treeWidget->setCurrentItem(treeWidget->topLevelItem(row));
    }

    for (int i = 0; i < treeWidget->topLevelItemCount(); ++i)
    {
        QTreeWidgetItem* item = treeWidget->topLevelItem(i);
        qInfo().noquote() << QString("%1 | %2 | %3 | %4 | %5").arg(item->checkState(0) == Qt::Checked ? "x" : " ", item->text(0), item->text(2), item->text(3), item->text(4));
    }

    // PDF4QT_AUTO_TAKEOFF_SCREENSHOT_CREATE=1 creates the markups of the checked rows
    if (qEnvironmentVariableIntValue("PDF4QT_AUTO_TAKEOFF_SCREENSHOT_CREATE"))
    {
        QElapsedTimer timer;
        timer.start();
        dialog->findChild<QPushButton*>("createButton")->click();
        qInfo().noquote() << dialog->findChild<QLabel*>("summaryLabel")->text() << timer.elapsed() << "ms";
        controller->getPdfWidget()->getDrawWidgetProxy()->goToPage(qEnvironmentVariableIntValue("PDF4QT_AUTO_TAKEOFF_SCREENSHOT_PAGE"));
    }

    QTest::qWait(4000);
    QVERIFY(window.grab().save(imageFileName));
    QString dialogImageFileName = imageFileName;
    dialogImageFileName.replace(".png", "-dialog.png");
    QVERIFY(dialog->grab().save(dialogImageFileName));
    dialog->close();
}

QTEST_MAIN(AutoTakeoffTest)

#include "tst_autotakeofftest.moc"
