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

#include "fixturecount.h"
#include "multiplycontroller.h"
#include "multiplydialog.h"
#include "multiplytool.h"

#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfmarkupmultiplier.h"
#include "pdfsequence.h"
#include "pdfprogress.h"
#include "pdfrenderer.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTimer>

#include <cmath>
#include <set>

using namespace pdf;
using namespace pdfplugin;

class MarkupMultiplierTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void pathLength();
    void pathPositionsBySpacing();
    void pathPositionsByCount();
    void pathPositionsInvalid();
    void pathPositionsTruncated();
    void gridOffsets();
    void createCopies();
    void groupedMarkupsCopiedOnce();
    void numberedTagsCountUp();
    void copiesWrittenAndRead();

    void selection();
    void planPath();
    void planGrid();
    void screenDirections();
    void dialog();
    void settingsRemembered();

    void contextMenu();
    void multiplyGrid();
    void multiplyAlongSelectedLine();
    void multiplyAlongDrawnLine();
    void drawnLineOnOtherPage();

private:
    static bool isNear(const QPointF& a, const QPointF& b, PDFReal tolerance = 1e-6)
    {
        return QLineF(a, b).length() <= tolerance;
    }

    static FixtureType fixtureType(const QString& name)
    {
        FixtureType type;
        type.name = name;
        type.color = Qt::red;
        type.shape = FixtureMarkerShape::Circle;
        return type;
    }

    static QRectF rectangle(const PDFDocument* document, PDFObjectReference annotation)
    {
        PDFDocumentDataLoaderDecorator loader(document);
        const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotation));
        return dictionary ? loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized() : QRectF();
    }

    QString m_organizationName;
};

void MarkupMultiplierTest::initTestCase()
{
    // The remembered settings of the dialog must not touch the settings of the user
    m_organizationName = QCoreApplication::organizationName();
    QCoreApplication::setOrganizationName(QString("PDF4QT-UnitTests-%1").arg(QCoreApplication::applicationPid()));
}

void MarkupMultiplierTest::cleanupTestCase()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    const QString fileName = settings.fileName();
    settings.clear();
    settings.sync();
    QFile::remove(fileName);
    QDir().rmdir(QFileInfo(fileName).absolutePath());
    QCoreApplication::setOrganizationName(m_organizationName);
}

void MarkupMultiplierTest::pathLength()
{
    const QPolygonF path({ QPointF(0, 0), QPointF(300, 0), QPointF(300, 400) });
    QCOMPARE(PDFMarkupMultiplier::getLength(path), 700.0);
    QCOMPARE(PDFMarkupMultiplier::getLength(QPolygonF()), 0.0);
    QCOMPARE(PDFMarkupMultiplier::getLength(QPolygonF({ QPointF(5, 5) })), 0.0);

    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(path, -10), QPointF(0, 0)));
    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(path, 150), QPointF(150, 0)));
    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(path, 300), QPointF(300, 0)));
    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(path, 500), QPointF(300, 200)));
    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(path, 5000), QPointF(300, 400)));
    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(QPolygonF(), 10), QPointF()));

    // Repeated points (zero length segments) are skipped
    const QPolygonF repeated({ QPointF(0, 0), QPointF(0, 0), QPointF(100, 0) });
    QVERIFY(isNear(PDFMarkupMultiplier::getPointAtDistance(repeated, 40), QPointF(40, 0)));
}

void MarkupMultiplierTest::pathPositionsBySpacing()
{
    PDFMarkupMultiplier::PathSettings settings;
    settings.distribution = PDFMarkupMultiplier::Distribution::Spacing;
    settings.spacing = 120.0;

    // A pole every 120 units along a 1000 units long drive, the start is the original
    const QPolygonF drive({ QPointF(0, 0), QPointF(1000, 0) });
    bool isTruncated = true;
    std::vector<QPointF> positions = PDFMarkupMultiplier::getPathPositions(drive, settings, &isTruncated);
    QVERIFY(!isTruncated);
    QCOMPARE(positions.size(), size_t(8));
    for (size_t i = 0; i < positions.size(); ++i)
    {
        QVERIFY(isNear(positions[i], QPointF(120.0 * (i + 1), 0)));
    }

    settings.includeStart = true;
    positions = PDFMarkupMultiplier::getPathPositions(drive, settings);
    QCOMPARE(positions.size(), size_t(9));
    QVERIFY(isNear(positions.front(), QPointF(0, 0)));

    // A path of exactly 10 spacings ends with a copy at its end despite rounding errors
    settings.includeStart = false;
    settings.spacing = 0.1;
    positions = PDFMarkupMultiplier::getPathPositions(QPolygonF({ QPointF(0, 0), QPointF(0.3, 0.4) }), settings);
    QCOMPARE(positions.size(), size_t(5));
    QVERIFY(isNear(positions.back(), QPointF(0.3, 0.4), 1e-9));

    // Copies go around the corners of a polyline, measured along the line
    settings.spacing = 100.0;
    positions = PDFMarkupMultiplier::getPathPositions(QPolygonF({ QPointF(0, 0), QPointF(250, 0), QPointF(250, 250) }), settings);
    QCOMPARE(positions.size(), size_t(5));
    QVERIFY(isNear(positions[0], QPointF(100, 0)));
    QVERIFY(isNear(positions[1], QPointF(200, 0)));
    QVERIFY(isNear(positions[2], QPointF(250, 50)));
    QVERIFY(isNear(positions[3], QPointF(250, 150)));
    QVERIFY(isNear(positions[4], QPointF(250, 250)));

    // Line shorter than the spacing
    positions = PDFMarkupMultiplier::getPathPositions(QPolygonF({ QPointF(0, 0), QPointF(50, 0) }), settings);
    QVERIFY(positions.empty());
    settings.includeStart = true;
    positions = PDFMarkupMultiplier::getPathPositions(QPolygonF({ QPointF(0, 0), QPointF(50, 0) }), settings);
    QCOMPARE(positions.size(), size_t(1));
}

void MarkupMultiplierTest::pathPositionsByCount()
{
    PDFMarkupMultiplier::PathSettings settings;
    settings.distribution = PDFMarkupMultiplier::Distribution::Count;
    settings.count = 4;
    settings.spacing = 0.0; // Not used

    const QPolygonF path({ QPointF(0, 0), QPointF(0, 400) });
    std::vector<QPointF> positions = PDFMarkupMultiplier::getPathPositions(path, settings);
    QCOMPARE(positions.size(), size_t(4));
    QVERIFY(isNear(positions[0], QPointF(0, 100)));
    QVERIFY(isNear(positions[3], QPointF(0, 400)));

    settings.includeStart = true;
    positions = PDFMarkupMultiplier::getPathPositions(path, settings);
    QCOMPARE(positions.size(), size_t(4));
    QVERIFY(isNear(positions[0], QPointF(0, 0)));
    QVERIFY(isNear(positions[1], QPointF(0, 400.0 / 3.0)));
    QVERIFY(isNear(positions[3], QPointF(0, 400)));

    settings.count = 1;
    positions = PDFMarkupMultiplier::getPathPositions(path, settings);
    QCOMPARE(positions.size(), size_t(1));
    QVERIFY(isNear(positions[0], QPointF(0, 0)));

    settings.includeStart = false;
    positions = PDFMarkupMultiplier::getPathPositions(path, settings);
    QCOMPARE(positions.size(), size_t(1));
    QVERIFY(isNear(positions[0], QPointF(0, 400)));
}

void MarkupMultiplierTest::pathPositionsInvalid()
{
    PDFMarkupMultiplier::PathSettings settings;
    settings.spacing = 10.0;

    QVERIFY(PDFMarkupMultiplier::getPathPositions(QPolygonF(), settings).empty());
    QVERIFY(PDFMarkupMultiplier::getPathPositions(QPolygonF({ QPointF(1, 1) }), settings).empty());
    QVERIFY(PDFMarkupMultiplier::getPathPositions(QPolygonF({ QPointF(1, 1), QPointF(1, 1) }), settings).empty());

    const QPolygonF path({ QPointF(0, 0), QPointF(100, 0) });
    settings.spacing = 0.0;
    QVERIFY(PDFMarkupMultiplier::getPathPositions(path, settings).empty());
    settings.spacing = -10.0;
    QVERIFY(PDFMarkupMultiplier::getPathPositions(path, settings).empty());
    settings.spacing = std::numeric_limits<PDFReal>::quiet_NaN();
    QVERIFY(PDFMarkupMultiplier::getPathPositions(path, settings).empty());
    settings.spacing = std::numeric_limits<PDFReal>::infinity();
    QVERIFY(PDFMarkupMultiplier::getPathPositions(path, settings).empty());

    settings.distribution = PDFMarkupMultiplier::Distribution::Count;
    settings.count = 0;
    QVERIFY(PDFMarkupMultiplier::getPathPositions(path, settings).empty());
    settings.count = -3;
    QVERIFY(PDFMarkupMultiplier::getPathPositions(path, settings).empty());
}

void MarkupMultiplierTest::pathPositionsTruncated()
{
    // A wrong spacing (1 ft instead of 100 ft) does not fill the sheet with markups
    PDFMarkupMultiplier::PathSettings settings;
    settings.spacing = 0.001;

    bool isTruncated = false;
    const QPolygonF path({ QPointF(0, 0), QPointF(1000, 0) });
    std::vector<QPointF> positions = PDFMarkupMultiplier::getPathPositions(path, settings, &isTruncated);
    QVERIFY(isTruncated);
    QCOMPARE(positions.size(), PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
    QVERIFY(isNear(positions.front(), QPointF(0.001, 0), 1e-9));

    settings.distribution = PDFMarkupMultiplier::Distribution::Count;
    settings.count = 5000;
    isTruncated = false;
    positions = PDFMarkupMultiplier::getPathPositions(path, settings, &isTruncated);
    QVERIFY(isTruncated);
    QCOMPARE(positions.size(), PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);

    settings.count = int(PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
    positions = PDFMarkupMultiplier::getPathPositions(path, settings, &isTruncated);
    QVERIFY(!isTruncated);
    QCOMPARE(positions.size(), PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
}

void MarkupMultiplierTest::gridOffsets()
{
    PDFMarkupMultiplier::GridSettings settings;
    settings.rows = 2;
    settings.columns = 3;
    settings.columnStep = QPointF(50, 0);
    settings.rowStep = QPointF(0, -40);

    bool isTruncated = true;
    std::vector<QPointF> offsets = PDFMarkupMultiplier::getGridOffsets(settings, &isTruncated);
    QVERIFY(!isTruncated);
    const std::vector<QPointF> expected = { QPointF(50, 0), QPointF(100, 0), QPointF(0, -40), QPointF(50, -40), QPointF(100, -40) };
    QCOMPARE(offsets.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i)
    {
        QVERIFY(isNear(offsets[i], expected[i]));
    }

    settings.rows = 1;
    settings.columns = 1;
    QVERIFY(PDFMarkupMultiplier::getGridOffsets(settings).empty());
    settings.rows = 0;
    settings.columns = 5;
    QVERIFY(PDFMarkupMultiplier::getGridOffsets(settings).empty());

    settings.rows = 100;
    settings.columns = 100;
    offsets = PDFMarkupMultiplier::getGridOffsets(settings, &isTruncated);
    QVERIFY(isTruncated);
    QCOMPARE(offsets.size(), PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);

    const std::vector<QPointF> shifts = PDFMarkupMultiplier::getOffsets({ QPointF(10, 10), QPointF(30, 5) }, QPointF(10, 5));
    QCOMPARE(shifts.size(), size_t(2));
    QVERIFY(isNear(shifts[0], QPointF(0, 5)));
    QVERIFY(isNear(shifts[1], QPointF(20, 0)));
}

void MarkupMultiplierTest::createCopies()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 2592, 1728));
    const PDFObjectReference marker = FixtureCountEditor::createMarker(&builder, page, QPointF(100, 1000), 12.0, fixtureType("SA"));
    const PDFObjectReference stamp = builder.createAnnotationStamp(page, QRectF(80, 900, 60, 30), Stamp::Approved, "Author", "Pole", "Pole base");
    const PDFObjectReference link = builder.createAnnotationLink(page, QRectF(500, 500, 40, 10), "https://example.com", LinkHighlightMode::Invert);
    PDFDocument document = builder.build();

    QVERIFY(PDFMarkupMultiplier::canMultiply(&document.getStorage(), marker));
    QVERIFY(PDFMarkupMultiplier::canMultiply(&document.getStorage(), stamp));
    QVERIFY(!PDFMarkupMultiplier::canMultiply(&document.getStorage(), link));
    QVERIFY(!PDFMarkupMultiplier::canMultiply(&document.getStorage(), PDFObjectReference()));
    QVERIFY(!PDFMarkupMultiplier::canMultiply(nullptr, marker));
    QVERIFY(PDFMarkupMultiplier::getBoundingRectangle(nullptr, { marker }).isNull());

    const QRectF markerRectangle = rectangle(&document, marker);
    const QRectF stampRectangle = rectangle(&document, stamp);
    QCOMPARE(PDFMarkupMultiplier::getBoundingRectangle(&document.getStorage(), { marker, stamp, PDFObjectReference() }), markerRectangle.united(stampRectangle));

    // Pole symbol (marker and stamp together) every 120 units along a line from the pole
    PDFMarkupMultiplier::PathSettings settings;
    settings.spacing = 120.0;
    const QPointF anchor = markerRectangle.center();
    const std::vector<QPointF> positions = PDFMarkupMultiplier::getPathPositions(QPolygonF({ anchor, anchor + QPointF(600, 0) }), settings);
    QCOMPARE(positions.size(), size_t(5));
    const std::vector<QPointF> offsets = PDFMarkupMultiplier::getOffsets(positions, anchor);

    PDFDocumentModifier modifier(&document);
    modifier.markAnnotationsChanged();
    const std::vector<PDFObjectReference> copies = PDFMarkupMultiplier::createCopies(modifier.getBuilder(), page, { marker, stamp, link }, offsets);
    QCOMPARE(copies.size(), size_t(10)); // The link is skipped
    QVERIFY(modifier.finalize());
    document = *modifier.getDocument();

    // Copies of the count markers are counted as the markers placed by hand
    const FixtureCountData data = FixtureCountData::scan(&document);
    QCOMPARE(data.getCount("SA"), 6);
    QCOMPARE(data.getCount("SA", 0), 6);

    std::set<QString> names;
    for (size_t i = 0; i < copies.size(); ++i)
    {
        const QPointF offset = offsets[i / 2];
        const QRectF expected = (i % 2 == 0 ? markerRectangle : stampRectangle).translated(offset);
        const QRectF actual = rectangle(&document, copies[i]);
        QVERIFY2(isNear(actual.topLeft(), expected.topLeft(), 1e-3) && isNear(actual.bottomRight(), expected.bottomRight(), 1e-3), qPrintable(QString::number(i)));

        const PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), copies[i]);
        QVERIFY(annotation);
        QCOMPARE(annotation->getType(), i % 2 == 0 ? AnnotationType::Circle : AnnotationType::Stamp);
        if (!annotation->getName().isEmpty())
        {
            QVERIFY(names.insert(annotation->getName()).second);
        }
    }

    // The originals stay at their place
    QCOMPARE(rectangle(&document, marker), markerRectangle);
    QCOMPARE(rectangle(&document, stamp), stampRectangle);

    // Nothing is made without a builder, a page or a position
    QVERIFY(PDFMarkupMultiplier::createCopies(nullptr, page, { marker }, offsets).empty());
    PDFDocumentModifier emptyModifier(&document);
    QVERIFY(PDFMarkupMultiplier::createCopies(emptyModifier.getBuilder(), PDFObjectReference(), { marker }, offsets).empty());
    QVERIFY(PDFMarkupMultiplier::createCopies(emptyModifier.getBuilder(), page, { marker }, { }).empty());

    // A zero offset copies the markup in place (the first copy of a grid is the original, it is never asked for)
    const std::vector<PDFObjectReference> inPlace = PDFMarkupMultiplier::createCopies(emptyModifier.getBuilder(), page, { marker }, { QPointF() });
    QCOMPARE(inPlace.size(), size_t(1));
}

void MarkupMultiplierTest::numberedTagsCountUp()
{
    // The tags offered to a new user are used, not the file of the user
    QStandardPaths::setTestModeEnabled(true);
    QFile::remove(PDFSequenceLibrary::getDefaultFileName());
    const PDFSequence sequence = PDFSequenceLibrary::load().front();

    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
    const PDFObjectReference tag = PDFSequenceLibrary::createAnnotation(&builder, page, QPointF(50, 50), sequence, sequence.start, "Author");
    PDFMarkupMultiplier::createCopies(&builder, page, { tag }, { QPointF(100, 0), QPointF(200, 0), QPointF(300, 0) });

    // The numbers follow the copies along the row
    const PDFDocument document = builder.build();
    const std::vector<PDFSequenceLibrary::Tag> tags = PDFSequenceLibrary::findTags(&document, sequence.id);
    QCOMPARE(tags.size(), size_t(4));
    for (size_t i = 0; i < tags.size(); ++i)
    {
        QCOMPARE(tags[i].number, sequence.start + PDFInteger(i) * sequence.step);
        QVERIFY(isNear(tags[i].rectangle.center(), QPointF(50.0 + 100.0 * i, 50.0), 0.01));
    }
    QStandardPaths::setTestModeEnabled(false);
}

void MarkupMultiplierTest::groupedMarkupsCopiedOnce()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
    const PDFObjectReference square = builder.createAnnotationSquare(page, QRectF(50, 50, 40, 40), 1.0, QColor(), Qt::red, "Author", "Pole", "");
    const PDFObjectReference circle = builder.createAnnotationCircle(page, QRectF(100, 50, 40, 40), 1.0, QColor(), Qt::red, "Author", "Base", "");

    // The circle is grouped with the square
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("IRT");
    factory << square;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("RT");
    factory << WrapName("Group");
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(circle, factory.takeObject());
    const PDFDocument original = builder.build();
    const size_t originalCount = original.getCatalog()->getPage(0)->getAnnotations().size();
    const QRectF circleRectangle = rectangle(&original, circle);

    PDFDocumentBuilder copyBuilder(&original);
    const std::vector<PDFObjectReference> copies = PDFMarkupMultiplier::createCopies(&copyBuilder, page, { square, circle }, { QPointF(0, 100), QPointF(0, 200) });
    QCOMPARE(copies.size(), size_t(2));
    const PDFDocument document = copyBuilder.build();
    const std::vector<PDFObjectReference> annotations = document.getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(annotations.size(), originalCount * 3);
    for (const PDFReal offset : { 100.0, 200.0 })
    {
        const QRectF expected = circleRectangle.translated(0, offset);
        QCOMPARE(std::count_if(annotations.cbegin(), annotations.cend(), [&](PDFObjectReference annotation) { return isNear(rectangle(&document, annotation).center(), expected.center(), 0.01); }), 1);
    }
}

void MarkupMultiplierTest::copiesWrittenAndRead()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 1224, 792));
    const PDFObjectReference marker = FixtureCountEditor::createMarker(&builder, page, QPointF(100, 100), 10.0, fixtureType("B"));
    PDFDocument document = builder.build();

    PDFMarkupMultiplier::GridSettings grid;
    grid.rows = 3;
    grid.columns = 4;
    grid.columnStep = QPointF(60, 0);
    grid.rowStep = QPointF(0, 60);

    PDFDocumentModifier modifier(&document);
    modifier.markAnnotationsChanged();
    QCOMPARE(PDFMarkupMultiplier::createCopies(modifier.getBuilder(), page, { marker }, PDFMarkupMultiplier::getGridOffsets(grid)).size(), size_t(11));
    QVERIFY(modifier.finalize());

    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    PDFDocumentWriter writer(nullptr);
    QVERIFY(writer.write(&buffer, modifier.getDocument().data()));
    buffer.close();

    PDFDocumentReader reader(nullptr, nullptr, false, false);
    const PDFDocument reopened = reader.readFromBuffer(buffer.data());
    QCOMPARE(reader.getReadingResult(), PDFDocumentReader::Result::OK);
    QCOMPARE(FixtureCountData::scan(&reopened).getCount("B"), 12);
    QCOMPARE(reopened.getCatalog()->getPage(0)->getAnnotations().size(), size_t(12));
}

void MarkupMultiplierTest::selection()
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page1 = builder.appendPage(QRectF(0, 0, 1224, 792));
    const PDFObjectReference page2 = builder.appendPage(QRectF(0, 0, 1224, 792));
    const PDFObjectReference marker = FixtureCountEditor::createMarker(&builder, page1, QPointF(100, 100), 10.0, fixtureType("A"));
    const PDFObjectReference square = builder.createAnnotationSquare(page1, QRectF(200, 200, 20, 20), 1.0, QColor(), Qt::red, "Author", "Box", "");
    const PDFObjectReference line = builder.createAnnotationLine(page1, QRectF(100, 100, 400, 0), QPointF(100, 100), QPointF(500, 100), 1.0, QColor(), Qt::blue, "Author", "Drive", "", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference polyline = builder.createAnnotationPolyline(page1, QPolygonF({ QPointF(100, 300), QPointF(300, 300), QPointF(300, 500) }), 1.0, QColor(), Qt::blue, "Author", "Road", "", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference otherPageMarker = FixtureCountEditor::createMarker(&builder, page2, QPointF(100, 100), 10.0, fixtureType("A"));
    const PDFObjectReference link = builder.createAnnotationLink(page1, QRectF(600, 600, 40, 10), "https://example.com", LinkHighlightMode::Invert);
    const PDFDocument document = builder.build();

    QString error;
    MultiplyController::Selection selection = MultiplyController::createSelection(&document, { marker }, &error);
    QVERIFY(selection.isValid());
    QVERIFY(error.isEmpty());
    QCOMPARE(selection.pageIndex, PDFInteger(0));
    QCOMPARE(selection.markups, (std::vector<PDFObjectReference>{ marker }));
    QVERIFY(selection.path.isEmpty());
    QCOMPARE(selection.rectangle, rectangle(&document, marker));

    // A single line among other markups is the path, it is not copied
    selection = MultiplyController::createSelection(&document, { line, marker, square }, &error);
    QVERIFY(selection.isValid());
    QCOMPARE(selection.markups, (std::vector<PDFObjectReference>{ marker, square }));
    QCOMPARE(selection.pathAnnotation, line);
    QCOMPARE(selection.path.size(), qsizetype(2));
    QVERIFY(isNear(selection.path.front(), QPointF(100, 100)));
    QVERIFY(isNear(selection.path.back(), QPointF(500, 100)));

    selection = MultiplyController::createSelection(&document, { marker, polyline }, &error);
    QCOMPARE(selection.pathAnnotation, polyline);
    QCOMPARE(selection.path.size(), qsizetype(3));

    // Two lines, or lines alone, are copied as markups
    selection = MultiplyController::createSelection(&document, { marker, line, polyline }, &error);
    QVERIFY(!selection.pathAnnotation.isValid());
    QCOMPARE(selection.markups.size(), size_t(3));
    selection = MultiplyController::createSelection(&document, { line }, &error);
    QVERIFY(selection.isValid());
    QVERIFY(selection.path.isEmpty());
    QCOMPARE(selection.markups, (std::vector<PDFObjectReference>{ line }));

    // Links are not markups
    selection = MultiplyController::createSelection(&document, { marker, link }, &error);
    QCOMPARE(selection.markups, (std::vector<PDFObjectReference>{ marker }));
    selection = MultiplyController::createSelection(&document, { link }, &error);
    QVERIFY(!selection.isValid());
    QVERIFY(!error.isEmpty());

    selection = MultiplyController::createSelection(&document, { marker, otherPageMarker }, &error);
    QVERIFY(!selection.isValid());
    QVERIFY(error.contains("several pages"));

    selection = MultiplyController::createSelection(&document, { }, &error);
    QVERIFY(!selection.isValid());
    QVERIFY(error.contains("Select the markup"));
    selection = MultiplyController::createSelection(nullptr, { marker }, nullptr);
    QVERIFY(!selection.isValid());
}

void MarkupMultiplierTest::planPath()
{
    // 1 in = 40 ft, i.e. one point is 40 / 72 ft
    MultiplyController::ScaleInfo scale;
    scale.realPerPageUnit = 40.0 / 72.0;
    scale.unitSymbol = "ft";

    MultiplySettings settings;
    settings.distribution = PDFMarkupMultiplier::Distribution::Spacing;
    settings.spacing = 120.0; // 216 points

    const QPolygonF path({ QPointF(100, 100), QPointF(100 + 1000, 100) }); // 555.6 ft
    MultiplyController::Plan plan = MultiplyController::planPath(path, QPointF(100, 100), settings, scale);
    QCOMPARE(plan.offsets.size(), size_t(4));
    QVERIFY(isNear(plan.offsets.front(), QPointF(216, 0), 1e-6));
    QVERIFY(isNear(plan.offsets.back(), QPointF(864, 0), 1e-6));
    QVERIFY(plan.summary.contains("4 copies"));
    QVERIFY(plan.summary.contains("120"));
    QVERIFY(plan.summary.contains("555"));

    // The anchor (center of the markups) away from the start of the line
    plan = MultiplyController::planPath(path, QPointF(50, 80), settings, scale);
    QVERIFY(isNear(plan.offsets.front(), QPointF(266, 20), 1e-6));

    settings.distribution = PDFMarkupMultiplier::Distribution::Count;
    settings.count = 5;
    plan = MultiplyController::planPath(path, QPointF(100, 100), settings, scale);
    QCOMPARE(plan.offsets.size(), size_t(5));
    QVERIFY(isNear(plan.offsets.back(), QPointF(1000, 0), 1e-6));
    QVERIFY(plan.summary.contains("111")); // 555.6 / 5 ft apart

    settings.includeStart = true;
    plan = MultiplyController::planPath(path, QPointF(100, 100), settings, scale);
    QVERIFY(plan.summary.contains("138")); // 555.6 / 4 ft apart

    // Too short line, missing scale, truncation
    settings.distribution = PDFMarkupMultiplier::Distribution::Spacing;
    settings.includeStart = false;
    settings.spacing = 1000.0;
    plan = MultiplyController::planPath(path, QPointF(100, 100), settings, scale);
    QVERIFY(plan.offsets.empty());
    QVERIFY(plan.summary.contains("shorter"));

    MultiplyController::ScaleInfo noScale;
    plan = MultiplyController::planPath(path, QPointF(100, 100), settings, noScale);
    QVERIFY(plan.offsets.empty());
    QVERIFY(plan.summary.contains("no scale"));

    settings.spacing = 0.1;
    plan = MultiplyController::planPath(path, QPointF(100, 100), settings, scale);
    QCOMPARE(plan.offsets.size(), PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
    QVERIFY(plan.summary.contains("Only the first"));

    settings.distribution = PDFMarkupMultiplier::Distribution::Count;
    plan = MultiplyController::planPath(QPolygonF({ QPointF(1, 1) }), QPointF(1, 1), settings, scale);
    QVERIFY(plan.offsets.empty());
    QVERIFY(!plan.summary.isEmpty());
}

void MarkupMultiplierTest::planGrid()
{
    MultiplyController::ScaleInfo scale;
    scale.realPerPageUnit = 0.5; // 1 point = 0.5 ft
    scale.unitSymbol = "ft";

    MultiplySettings settings;
    settings.layout = MultiplySettings::Layout::Grid;
    settings.rows = 2;
    settings.columns = 3;
    settings.columnSpacing = 50.0;
    settings.rowSpacing = -20.0;

    MultiplyController::Plan plan = MultiplyController::planGrid(QPointF(1, 0), QPointF(0, -1), settings, scale);
    QCOMPARE(plan.offsets.size(), size_t(5));
    QVERIFY(isNear(plan.offsets[0], QPointF(100, 0)));
    QVERIFY(isNear(plan.offsets[1], QPointF(200, 0)));
    QVERIFY(isNear(plan.offsets[2], QPointF(0, 40)));   // Negative distance of the rows goes up
    QVERIFY(plan.summary.contains("5 copies"));

    settings.rowSpacing = 0.0;
    plan = MultiplyController::planGrid(QPointF(1, 0), QPointF(0, -1), settings, scale);
    QVERIFY(plan.offsets.empty());
    QVERIFY(plan.summary.contains("zero"));

    // A single row needs no distance of the rows
    settings.rows = 1;
    plan = MultiplyController::planGrid(QPointF(1, 0), QPointF(0, -1), settings, scale);
    QCOMPARE(plan.offsets.size(), size_t(2));

    settings.columns = 1;
    plan = MultiplyController::planGrid(QPointF(1, 0), QPointF(0, -1), settings, scale);
    QVERIFY(plan.offsets.empty());

    plan = MultiplyController::planGrid(QPointF(1, 0), QPointF(0, -1), settings, MultiplyController::ScaleInfo());
    QVERIFY(plan.offsets.empty());
    QVERIFY(plan.summary.contains("no scale"));

    settings.rows = 50;
    settings.columns = 50;
    settings.rowSpacing = 10.0;
    plan = MultiplyController::planGrid(QPointF(1, 0), QPointF(0, -1), settings, scale);
    QCOMPARE(plan.offsets.size(), PDFMarkupMultiplier::MAXIMAL_COPY_COUNT);
    QVERIFY(plan.summary.contains("Only the first"));
}

void MarkupMultiplierTest::screenDirections()
{
    // The directions must agree with the matrix, by which the renderer displays a rotated page
    for (PageRotation rotation : { PageRotation::None, PageRotation::Rotate90, PageRotation::Rotate180, PageRotation::Rotate270 })
    {
        QPointF right;
        QPointF down;
        MultiplyController::getScreenDirections(rotation, &right, &down);

        const QRectF mediaBox(0, 0, 1000, 600);
        const QTransform pageToDevice = PDFRenderer::createMediaBoxToDevicePointMatrix(mediaBox, QRectF(0, 0, 1000, 1000), rotation);
        const QPointF origin = pageToDevice.map(QPointF(0, 0));
        const QPointF screenRight = pageToDevice.map(right) - origin;
        const QPointF screenDown = pageToDevice.map(down) - origin;
        QVERIFY2(screenRight.x() > 0.0 && qFuzzyIsNull(screenRight.y()), qPrintable(QString::number(int(rotation))));
        QVERIFY2(screenDown.y() > 0.0 && qFuzzyIsNull(screenDown.x()), qPrintable(QString::number(int(rotation))));
    }
}

void MarkupMultiplierTest::dialog()
{
    MultiplySettings settings;
    settings.layout = MultiplySettings::Layout::DrawnPath;
    settings.spacing = 120.0;
    settings.count = 7;

    {
        MultiplyDialog dialog(settings, "ft", "1\" = 40'", false, 1, nullptr);
        QRadioButton* selectedLineButton = dialog.findChild<QRadioButton*>("multiply_SelectedLineButton");
        QVERIFY(selectedLineButton);
        QVERIFY(!selectedLineButton->isEnabled());
        QCOMPARE(dialog.getSettings().layout, MultiplySettings::Layout::DrawnPath);
        QCOMPARE(dialog.getSettings().spacing, 120.0);
        QCOMPARE(dialog.getSettings().count, 7);
        QVERIFY(dialog.findChild<QLabel*>("multiply_ScaleLabel")->text().contains("40'"));
        QCOMPARE(dialog.findChild<QDoubleSpinBox*>("multiply_SpacingEdit")->suffix(), QString(" ft"));
        QVERIFY(!dialog.findChild<QSpinBox*>("multiply_CountEdit")->isEnabled());

        QSignalSpy spy(&dialog, &MultiplyDialog::settingsChanged);
        dialog.findChild<QRadioButton*>("multiply_CountButton")->setChecked(true);
        QVERIFY(dialog.findChild<QSpinBox*>("multiply_CountEdit")->isEnabled());
        QVERIFY(!dialog.findChild<QDoubleSpinBox*>("multiply_SpacingEdit")->isEnabled());
        dialog.findChild<QSpinBox*>("multiply_CountEdit")->setValue(3);
        dialog.findChild<QCheckBox*>("multiply_IncludeStartCheckBox")->setChecked(true);
        QCOMPARE(spy.count(), 3);
        QCOMPARE(dialog.getSettings().distribution, PDFMarkupMultiplier::Distribution::Count);
        QCOMPARE(dialog.getSettings().count, 3);
        QVERIFY(dialog.getSettings().includeStart);

        dialog.findChild<QRadioButton*>("multiply_GridButton")->setChecked(true);
        dialog.findChild<QSpinBox*>("multiply_RowsEdit")->setValue(2);
        dialog.findChild<QSpinBox*>("multiply_ColumnsEdit")->setValue(4);
        dialog.findChild<QDoubleSpinBox*>("multiply_ColumnSpacingEdit")->setValue(30);
        dialog.findChild<QDoubleSpinBox*>("multiply_RowSpacingEdit")->setValue(-25);
        const MultiplySettings gridSettings = dialog.getSettings();
        QCOMPARE(gridSettings.layout, MultiplySettings::Layout::Grid);
        QCOMPARE(gridSettings.rows, 2);
        QCOMPARE(gridSettings.columns, 4);
        QCOMPARE(gridSettings.columnSpacing, 30.0);
        QCOMPARE(gridSettings.rowSpacing, -25.0);

        // The summary of invalid settings disables OK
        QLabel* summaryLabel = dialog.findChild<QLabel*>("multiply_SummaryLabel");
        QPushButton* okButton = nullptr;
        for (QPushButton* button : dialog.findChildren<QPushButton*>())
        {
            if (button->text().contains("OK", Qt::CaseInsensitive))
            {
                okButton = button;
            }
        }
        QVERIFY(okButton);
        dialog.setSummary("No copy", false);
        QCOMPARE(summaryLabel->text(), QString("No copy"));
        QVERIFY(!okButton->isEnabled());
        dialog.setSummary("7 copies", true);
        QVERIFY(okButton->isEnabled());
    }

    {
        // A selected line is the purpose of the selection
        MultiplyDialog dialog(settings, "m", "1 : 500", true, 2, nullptr);
        QVERIFY(dialog.findChild<QRadioButton*>("multiply_SelectedLineButton")->isEnabled());
        QCOMPARE(dialog.getSettings().layout, MultiplySettings::Layout::SelectedLine);
    }

    {
        // Selected line remembered, but no line is selected now
        settings.layout = MultiplySettings::Layout::SelectedLine;
        MultiplyDialog dialog(settings, "m", "1 : 500", false, 1, nullptr);
        QCOMPARE(dialog.getSettings().layout, MultiplySettings::Layout::DrawnPath);
    }

    // Conversion of the spacing to the page
    settings.spacing = 120.0;
    const PDFMarkupMultiplier::PathSettings pathSettings = settings.getPathSettings(0.5);
    QCOMPARE(pathSettings.spacing, 240.0);
    QCOMPARE(settings.getPathSettings(0.0).spacing, 0.0);
}

void MarkupMultiplierTest::settingsRemembered()
{
    MultiplySettings settings;
    settings.layout = MultiplySettings::Layout::Grid;
    settings.distribution = PDFMarkupMultiplier::Distribution::Count;
    settings.spacing = 75.5;
    settings.count = 9;
    settings.includeStart = true;
    settings.rows = 3;
    settings.columns = 6;
    settings.columnSpacing = -12.0;
    settings.rowSpacing = 8.0;
    settings.save();

    const MultiplySettings loaded = MultiplySettings::load();
    QCOMPARE(loaded.layout, settings.layout);
    QCOMPARE(loaded.distribution, settings.distribution);
    QCOMPARE(loaded.spacing, settings.spacing);
    QCOMPARE(loaded.count, settings.count);
    QCOMPARE(loaded.includeStart, settings.includeStart);
    QCOMPARE(loaded.rows, settings.rows);
    QCOMPARE(loaded.columns, settings.columns);
    QCOMPARE(loaded.columnSpacing, settings.columnSpacing);
    QCOMPARE(loaded.rowSpacing, settings.rowSpacing);

    // Broken values are replaced
    settings.spacing = -5.0;
    settings.count = 0;
    settings.rows = -1;
    settings.columns = 100000;
    settings.save();
    const MultiplySettings repaired = MultiplySettings::load();
    QCOMPARE(repaired.spacing, MultiplySettings().spacing);
    QCOMPARE(repaired.count, 1);
    QCOMPARE(repaired.rows, 1);
    QCOMPARE(repaired.columns, int(PDFMarkupMultiplier::MAXIMAL_COPY_COUNT));
}

/// Draw widget with the annotation manager, the tool manager and Multiply
struct MultiplyFixture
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
    MultiplyController* controller = nullptr;
    int modificationCount = 0;

    /// \param realPerPageUnit Scale of the sheet (feet per point)
    explicit MultiplyFixture(PDFDocument initialDocument, PDFReal realPerPageUnit, bool withController = true) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);

        if (withController)
        {
            controller = new MultiplyController(&widget, [realPerPageUnit](PDFInteger, const QPointF&)
            {
                MultiplyController::ScaleInfo info;
                info.realPerPageUnit = realPerPageUnit;
                info.unitSymbol = "ft";
                info.scaleText = "test";
                return info;
            }, &widget);
            controller->setSnapToDrawing(false);
        }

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

    ~MultiplyFixture()
    {
        tools.setActiveTool(nullptr);
        if (controller)
        {
            controller->setDocument(PDFModifiedDocument());
        }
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
        if (controller)
        {
            controller->setDocument(modified);
        }
    }

    QTransform pageToDevice(PDFInteger pageIndex = 0) const
    {
        const PDFWidgetSnapshot snapshot = widget.getDrawWidgetProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex);
        return item ? item->pageToDeviceMatrix : QTransform();
    }

    QPoint device(const QPointF& pagePoint, PDFInteger pageIndex = 0) const
    {
        return pageToDevice(pageIndex).map(pagePoint).toPoint();
    }

    QPointF page(const QPoint& devicePoint, PDFInteger pageIndex = 0) const
    {
        return pageToDevice(pageIndex).inverted().map(QPointF(devicePoint));
    }

    /// Picks a point by the active tool (move, press, release)
    void pick(QPoint position)
    {
        QMouseEvent moveEvent(QEvent::MouseMove, position, widget.mapToGlobal(position), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        tools.mouseMoveEvent(&widget, &moveEvent);
        QMouseEvent pressEvent(QEvent::MouseButtonPress, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        tools.mousePressEvent(&widget, &pressEvent);
        QMouseEvent releaseEvent(QEvent::MouseButtonRelease, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        tools.mouseReleaseEvent(&widget, &releaseEvent);
    }

    void doubleClick(QPoint position)
    {
        pick(position);
        QMouseEvent event(QEvent::MouseButtonDblClick, position, widget.mapToGlobal(position), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        tools.mouseDoubleClickEvent(&widget, &event);
    }

    void key(int key)
    {
        QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
        event.ignore();
        tools.keyPressEvent(&widget, &event);
    }

    /// Runs Multiply, the dialog is operated by the function (it must accept or reject it)
    bool multiply(const std::function<void(MultiplyDialog*)>& onDialog)
    {
        bool isDialogShown = false;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&]()
        {
            if (MultiplyDialog* dialog = qobject_cast<MultiplyDialog*>(QApplication::activeModalWidget()))
            {
                if (!isDialogShown)
                {
                    isDialogShown = true;
                    onDialog(dialog);
                }
            }
            else if (QWidget* modalWidget = QApplication::activeModalWidget())
            {
                // Message box of an invalid selection
                modalWidget->close();
            }
        });
        timer.start(10);
        controller->multiplySelection();
        timer.stop();
        return isDialogShown;
    }

    QRectF rectangle(PDFObjectReference annotation) const
    {
        PDFDocumentDataLoaderDecorator loader(document.data());
        const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotation));
        return dictionary ? loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized() : QRectF();
    }
};

static PDFDocument createSheet(PDFObjectReference* marker, PDFObjectReference* line = nullptr, bool twoPages = false)
{
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 600, 600));
    if (twoPages)
    {
        builder.appendPage(QRectF(0, 0, 600, 600));
    }

    FixtureType type;
    type.name = "SA";
    type.color = Qt::red;
    *marker = FixtureCountEditor::createMarker(&builder, page, QPointF(100, 300), 12.0, type);
    if (line)
    {
        *line = builder.createAnnotationLine(page, QRectF(100, 300, 400, 0), QPointF(100, 300), QPointF(500, 300), 1.0, QColor(), Qt::blue,
                                             "Author", "Drive", "", AnnotationLineEnding::None, AnnotationLineEnding::None);
    }
    return builder.build();
}

void MarkupMultiplierTest::contextMenu()
{
    PDFObjectReference marker;

    auto menuTexts = [](MultiplyFixture& fixture, const QPointF& pagePoint)
    {
        QStringList texts;
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&texts]()
        {
            if (QMenu* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()))
            {
                for (QAction* action : menu->actions())
                {
                    texts << action->text();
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

    {
        MultiplyFixture fixture(createSheet(&marker), 1.0);
        fixture.annotations.setSelectedAnnotations({ marker });
        QVERIFY(fixture.controller->getAction()->isEnabled());
        QVERIFY(menuTexts(fixture, QPointF(100, 300)).contains("Multiply..."));

        fixture.annotations.clearSelection();
        QVERIFY(!fixture.controller->getAction()->isEnabled());
    }

    {
        // Without the measuring plugin (the viewer) there is no Multiply
        MultiplyFixture fixture(createSheet(&marker), 1.0, false);
        fixture.annotations.setSelectedAnnotations({ marker });
        const QStringList texts = menuTexts(fixture, QPointF(100, 300));
        QVERIFY(texts.contains("Copy"));
        QVERIFY(!texts.contains("Multiply..."));
    }
}

void MarkupMultiplierTest::multiplyGrid()
{
    PDFObjectReference marker;
    MultiplyFixture fixture(createSheet(&marker), 0.5); // 1 point = 0.5 ft
    const QRectF markerRectangle = fixture.rectangle(marker);

    // Nothing selected: a message, no dialog
    QVERIFY(!fixture.multiply([](MultiplyDialog* dialog) { dialog->reject(); }));
    QCOMPARE(fixture.modificationCount, 0);

    fixture.annotations.setSelectedAnnotations({ marker });

    // Cancelled dialog changes nothing
    QVERIFY(fixture.multiply([](MultiplyDialog* dialog) { dialog->reject(); }));
    QCOMPARE(fixture.modificationCount, 0);

    QString summary;
    QVERIFY(fixture.multiply([&summary](MultiplyDialog* dialog)
    {
        dialog->findChild<QRadioButton*>("multiply_GridButton")->setChecked(true);
        dialog->findChild<QSpinBox*>("multiply_ColumnsEdit")->setValue(4);
        dialog->findChild<QSpinBox*>("multiply_RowsEdit")->setValue(2);
        dialog->findChild<QDoubleSpinBox*>("multiply_ColumnSpacingEdit")->setValue(50.0);
        dialog->findChild<QDoubleSpinBox*>("multiply_RowSpacingEdit")->setValue(25.0);
        summary = dialog->findChild<QLabel*>("multiply_SummaryLabel")->text();
        dialog->accept();
    }));

    QVERIFY(summary.contains("7 copies"));
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(FixtureCountData::scan(fixture.document.data()).getCount("SA"), 8);

    // The copies are selected; columns go to the right, rows down on the screen
    const std::vector<PDFObjectReference> copies = fixture.annotations.getSelectedAnnotations();
    QCOMPARE(copies.size(), size_t(7));
    QVERIFY(isNear(fixture.rectangle(copies[0]).center(), markerRectangle.center() + QPointF(100, 0), 1e-3));
    QVERIFY(isNear(fixture.rectangle(copies[2]).center(), markerRectangle.center() + QPointF(300, 0), 1e-3));
    QVERIFY(isNear(fixture.rectangle(copies[3]).center(), markerRectangle.center() + QPointF(0, -50), 1e-3));
    QVERIFY(fixture.device(fixture.rectangle(copies[3]).center()).y() > fixture.device(markerRectangle.center()).y());

    // The settings are remembered
    QCOMPARE(MultiplySettings::load().layout, MultiplySettings::Layout::Grid);
    QCOMPARE(MultiplySettings::load().columns, 4);
}

void MarkupMultiplierTest::multiplyAlongSelectedLine()
{
    PDFObjectReference marker;
    PDFObjectReference line;
    MultiplyFixture fixture(createSheet(&marker, &line), 0.5);
    fixture.annotations.setSelectedAnnotations({ marker, line });

    QString summary;
    MultiplySettings::Layout initialLayout = MultiplySettings::Layout::DrawnPath;
    QVERIFY(fixture.multiply([&summary, &initialLayout](MultiplyDialog* dialog)
    {
        initialLayout = dialog->getSettings().layout;
        dialog->findChild<QRadioButton*>("multiply_SpacingButton")->setChecked(true);
        dialog->findChild<QDoubleSpinBox*>("multiply_SpacingEdit")->setValue(40.0); // 80 points
        dialog->findChild<QCheckBox*>("multiply_IncludeStartCheckBox")->setChecked(false);
        summary = dialog->findChild<QLabel*>("multiply_SummaryLabel")->text();
        dialog->accept();
    }));

    QCOMPARE(initialLayout, MultiplySettings::Layout::SelectedLine);

    // Line of 400 points = 200 ft, a copy every 40 ft from the marker at its start
    QVERIFY(summary.contains("5 copies"));
    QCOMPARE(FixtureCountData::scan(fixture.document.data()).getCount("SA"), 6);

    // The line is not copied
    QCOMPARE(fixture.document->getCatalog()->getPage(0)->getAnnotations().size(), size_t(2 + 5));
    const std::vector<PDFObjectReference> copies = fixture.annotations.getSelectedAnnotations();
    QCOMPARE(copies.size(), size_t(5));
    QVERIFY(isNear(fixture.rectangle(copies.back()).center(), QPointF(500, 300), 1e-3));
}

void MarkupMultiplierTest::multiplyAlongDrawnLine()
{
    PDFObjectReference marker;
    MultiplyFixture fixture(createSheet(&marker), 0.5);
    fixture.annotations.setSelectedAnnotations({ marker });

    QVERIFY(fixture.multiply([](MultiplyDialog* dialog)
    {
        dialog->findChild<QRadioButton*>("multiply_DrawnPathButton")->setChecked(true);
        dialog->findChild<QRadioButton*>("multiply_CountButton")->setChecked(true);
        dialog->findChild<QSpinBox*>("multiply_CountEdit")->setValue(3);
        dialog->findChild<QCheckBox*>("multiply_IncludeStartCheckBox")->setChecked(false);
        dialog->accept();
    }));

    // The line is drawn by the tool
    QCOMPARE(fixture.tools.getActiveTool(), fixture.controller->getTool());
    QCOMPARE(fixture.modificationCount, 0);

    const QPoint start = fixture.device(QPointF(100, 300));
    const QPoint corner = fixture.device(QPointF(400, 300));
    const QPoint end = fixture.device(QPointF(400, 450));
    fixture.pick(start);
    fixture.pick(corner);
    fixture.pick(fixture.device(QPointF(300, 100)));
    fixture.key(Qt::Key_Backspace); // Wrong point removed
    QCOMPARE(fixture.controller->getTool()->getPickedPoints().size(), size_t(2));

    // The preview is drawn while the line is drawn
    QImage image(800, 800, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        QList<PDFRenderError> errors;
        PDFTextLayoutGetter layoutGetter(nullptr, 0);
        fixture.controller->getTool()->drawPage(&painter, 0, nullptr, layoutGetter, fixture.pageToDevice(), PDFColorConvertor(), errors);
    }
    bool hasPreview = false;
    for (int y = 0; y < image.height() && !hasPreview; ++y)
    {
        for (int x = 0; x < image.width() && !hasPreview; ++x)
        {
            const QColor color = image.pixelColor(x, y);
            hasPreview = color.red() > 180 && color.green() < 140 && color.blue() < 110;
        }
    }
    QVERIFY(hasPreview);

    fixture.pick(end);
    std::vector<QPointF> pickedPoints = fixture.controller->getTool()->getPickedPoints();
    QCOMPARE(pickedPoints.size(), size_t(3));
    fixture.doubleClick(end); // The point picked twice is ignored
    QVERIFY(!fixture.tools.getActiveTool());
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(FixtureCountData::scan(fixture.document.data()).getCount("SA"), 4);

    // Three copies spaced evenly on the drawn line (picked at whole pixels), the last one at its end
    const std::vector<PDFObjectReference> copies = fixture.annotations.getSelectedAnnotations();
    QCOMPARE(copies.size(), size_t(3));
    const QPolygonF drawnPath({ pickedPoints[0], pickedPoints[1], pickedPoints[2] });
    QVERIFY(isNear(drawnPath.back(), fixture.page(end), 1.0));
    const PDFReal length = PDFMarkupMultiplier::getLength(drawnPath);
    for (size_t i = 0; i < copies.size(); ++i)
    {
        const QPointF expected = PDFMarkupMultiplier::getPointAtDistance(drawnPath, length * PDFReal(i + 1) / 3.0);
        const QPointF actual = fixture.rectangle(copies[i]).center();
        QVERIFY2(isNear(actual, expected, 1e-3), qPrintable(QString("%1: %2 %3 / %4 %5").arg(i).arg(actual.x()).arg(actual.y()).arg(expected.x()).arg(expected.y())));
    }

    // Escape cancels a new line, nothing is created
    fixture.annotations.setSelectedAnnotations({ marker });
    QVERIFY(fixture.multiply([](MultiplyDialog* dialog) { dialog->accept(); }));
    QCOMPARE(fixture.tools.getActiveTool(), fixture.controller->getTool());
    fixture.pick(start);
    fixture.key(Qt::Key_Escape);
    QVERIFY(!fixture.tools.getActiveTool());
    QCOMPARE(fixture.modificationCount, 1);
}

void MarkupMultiplierTest::drawnLineOnOtherPage()
{
    PDFObjectReference marker;
    MultiplyFixture fixture(createSheet(&marker, nullptr, true), 0.5);
    fixture.annotations.setSelectedAnnotations({ marker });
    QVERIFY(fixture.multiply([](MultiplyDialog* dialog)
    {
        dialog->findChild<QRadioButton*>("multiply_DrawnPathButton")->setChecked(true);
        dialog->accept();
    }));

    fixture.widget.getDrawWidgetProxy()->zoom(0.4);
    const PDFWidgetSnapshot snapshot = fixture.widget.getDrawWidgetProxy()->getSnapshot();
    if (!snapshot.hasPage(1))
    {
        QSKIP("The second page is not displayed");
    }

    // Points picked on another page are ignored
    fixture.pick(fixture.device(QPointF(100, 300), 1));
    QVERIFY(fixture.controller->getTool()->getPickedPoints().empty());
    QVERIFY(!fixture.controller->getTool()->finishPath());
    fixture.key(Qt::Key_Escape);
    QCOMPARE(fixture.modificationCount, 0);
}

QTEST_MAIN(MarkupMultiplierTest)

#include "tst_markupmultipliertest.moc"
