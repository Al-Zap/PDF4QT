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

#include "earthworkcontroller.h"
#include "pdfannotation.h"
#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfearthwork.h"
#include "pdfmarkupslist.h"
#include "pdfprogress.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>

#include <cmath>

using namespace pdf;
using namespace pdfplugin;

class EarthworkTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void flatPad();
    void slopedSite();
    void stripShrinkSwell();
    void cutoutsAndLargeAreas();
    void invalidInput();
    void surfaceElevations();
    void contoursOfHill();
    void guessedElevations();
    void unitsAndColors();
    void documentData();
    void controllerApply();
    void controllerSelection();
    void controllerDialog();
    void elevationLabels();
    void overlappingCutouts();
    void markupsWithNumbers();
    void siteAreaWithNumber();
    void invalidTypedElevation();
    void curvedAndFreehandContours();
};

class EarthworkTestHelper
{
public:
    EarthworkTestHelper() = delete;

    static QPolygonF square(PDFReal size)
    {
        return QPolygonF({ QPointF(0, 0), QPointF(size, 0), QPointF(size, size), QPointF(0, size) });
    }

    static PDFEarthworkSurfaceData flat(PDFReal elevation)
    {
        PDFEarthworkSurfaceData surface;
        surface.flat = true;
        surface.flatElevation = elevation;
        return surface;
    }

    static PDFEarthworkSurfaceData spot(PDFReal elevation)
    {
        PDFEarthworkSurfaceData surface;
        surface.spots.push_back(PDFEarthworkSurfaceData::Spot{ QPointF(50, 50), elevation });
        return surface;
    }

    static PDFDocument writeAndRead(const PDFDocument& document)
    {
        QBuffer buffer;
        buffer.open(QBuffer::ReadWrite);
        PDFDocumentWriter writer(nullptr);
        if (!writer.write(&buffer, &document))
        {
            return PDFDocument();
        }
        buffer.close();

        PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
        return reader.readFromBuffer(buffer.data());
    }

    struct Sheet
    {
        PDFDocument document;
        PDFObjectReference page;
        PDFObjectReference area;
        PDFObjectReference low;
        PDFObjectReference high;
        PDFObjectReference spot;
        PDFObjectReference note;
    };

    /// Site 100..300 x 100..200 (20 x 10 ft at 0.1 ft per point), existing contours EG 100 at x = 100
    /// and EG 110 at x = 300 (a plane rising 0.5 ft per ft), a spot FG 105 in the middle
    static Sheet createSheet()
    {
        Sheet sheet;
        PDFDocumentBuilder builder;
        sheet.page = builder.appendPage(QRectF(0, 0, 612, 792));
        sheet.area = builder.createAnnotationPolygon(sheet.page, QPolygonF({ QPointF(100, 100), QPointF(300, 100), QPointF(300, 200), QPointF(100, 200) }),
                                                     1.0, QColor(), Qt::blue, "Alice", "Site", QString());
        sheet.low = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(100, 50), QPointF(100, 250) }), 1.0, QColor(), Qt::gray, "Alice",
                                                     "Contour", "EG 100", AnnotationLineEnding::None, AnnotationLineEnding::None);
        sheet.high = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(300, 50), QPointF(300, 250) }), 1.0, QColor(), Qt::gray, "Alice",
                                                      "Contour", "EG 110", AnnotationLineEnding::None, AnnotationLineEnding::None);
        sheet.spot = builder.createAnnotationText(sheet.page, QRectF(190, 140, 20, 20), TextAnnotationIcon::Note, "Alice", "Spot", "FG 105", false);
        sheet.note = builder.createAnnotationText(sheet.page, QRectF(400, 400, 20, 20), TextAnnotationIcon::Note, "Alice", "Note", "Check the drainage", false);
        sheet.document = builder.build();
        return sheet;
    }
};

struct EarthworkFixture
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
    EarthworkController* controller = nullptr;
    int modificationCount = 0;

    explicit EarthworkFixture(PDFDocument initialDocument, PDFReal realPerPageUnit) :
        document(new PDFDocument(std::move(initialDocument)))
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);

        controller = new EarthworkController(&widget, [realPerPageUnit](PDFInteger, const QPointF&)
        {
            EarthworkController::ScaleInfo info;
            info.realPerPageUnit = realPerPageUnit;
            info.unitSymbol = "ft";
            info.scaleText = "test";
            return info;
        }, &widget);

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

    ~EarthworkFixture()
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

    const PDFDictionary* dictionary(PDFObjectReference reference) const
    {
        return document->getDictionaryFromObject(document->getObjectByReference(reference));
    }

    std::vector<PDFObjectReference> maps() const
    {
        std::vector<PDFObjectReference> result;
        for (const PDFObjectReference& reference : document->getCatalog()->getPage(0)->getAnnotations())
        {
            const PDFDictionary* annotation = dictionary(reference);
            if (annotation && annotation->hasKey(PDFEarthwork::MAP_KEY))
            {
                result.push_back(reference);
            }
        }
        return result;
    }
};

void EarthworkTest::initTestCase()
{
    QLocale::setDefault(QLocale::c());
}

void EarthworkTest::flatPad()
{
    using Helper = EarthworkTestHelper;

    // 100 x 100 ft, existing 100, pad 102 = 2 ft of fill everywhere
    PDFEarthworkSettings settings;
    const PDFEarthworkResult result = PDFEarthwork::calculate(Helper::square(100), { }, Helper::spot(100.0), Helper::flat(102.0), settings, 1.0);
    QVERIFY2(result.isValid(), qPrintable(result.errorMessage));
    QCOMPARE(result.cells.size(), size_t(400));
    QCOMPARE(result.gridSpacing, 5.0);
    QVERIFY(qFuzzyCompare(result.area, 10000.0));
    QVERIFY(qFuzzyCompare(result.fillVolume, 20000.0));
    QVERIFY(qFuzzyCompare(result.fillArea, 10000.0));
    QCOMPARE(result.cutVolume, 0.0);
    QVERIFY(qFuzzyCompare(result.netVolume, -20000.0));
    QCOMPARE(result.haulVolume, 0.0);
    QVERIFY(qFuzzyCompare(result.maxFill, 2.0));

    // Scale: 1 point = 2 ft, the area is 4 times larger, the grid of 5 ft has 2.5 points
    const PDFEarthworkResult scaled = PDFEarthwork::calculate(Helper::square(100), { }, Helper::spot(100.0), Helper::flat(102.0), settings, 2.0);
    QVERIFY(qFuzzyCompare(scaled.fillVolume, 80000.0));
    QCOMPARE(scaled.cells.size(), size_t(1600));

    QCOMPARE(PDFEarthwork::getSummary(result, "ft"), QString("Cut 0 CY, Fill 741 CY, Net 741 CY import"));
}

void EarthworkTest::slopedSite()
{
    // Existing contours 100 at x = 0 and 110 at x = 100: a plane, proposed pad 105
    PDFEarthworkSurfaceData existing;
    existing.contours.push_back(PDFEarthworkSurfaceData::Contour{ { QPointF(0, -10), QPointF(0, 110) }, false, 100.0 });
    existing.contours.push_back(PDFEarthworkSurfaceData::Contour{ { QPointF(100, -10), QPointF(100, 110) }, false, 110.0 });
    QVERIFY(qFuzzyCompare(existing.getElevation(QPointF(25, 50)), 102.5));
    QVERIFY(qFuzzyCompare(existing.getElevation(QPointF(0, 50)), 100.0));

    PDFEarthworkSettings settings;
    settings.gridSpacing = 1.0;
    const PDFEarthworkResult result = PDFEarthwork::calculate(EarthworkTestHelper::square(100), { }, existing, EarthworkTestHelper::flat(105.0), settings, 1.0);
    QVERIFY(qAbs(result.fillVolume - 12500.0) < 1.0);
    QVERIFY(qAbs(result.cutVolume - 12500.0) < 1.0);
    QVERIFY(qAbs(result.cutArea - 5000.0) < 1e-6);
    QVERIFY(qAbs(result.netVolume) < 1.0);
    QVERIFY(qAbs(result.maxCut - 4.95) < 1e-9);
    QVERIFY(qAbs(result.maxFill - 4.95) < 1e-9);

    // Proposed surface by contours too: proposed = existing + 1 everywhere
    PDFEarthworkSurfaceData proposed = existing;
    proposed.contours[0].elevation = 101.0;
    proposed.contours[1].elevation = 111.0;
    const PDFEarthworkResult raised = PDFEarthwork::calculate(EarthworkTestHelper::square(100), { }, existing, proposed, settings, 1.0);
    QVERIFY(qAbs(raised.fillVolume - 10000.0) < 1e-6);
    QCOMPARE(raised.cutVolume, 0.0);
}

void EarthworkTest::stripShrinkSwell()
{
    using Helper = EarthworkTestHelper;

    // Strip 0.5 ft: the pad at the existing grade needs 0.5 ft of fill
    PDFEarthworkSettings settings;
    settings.stripDepth = 0.5;
    settings.shrinkPercent = 10.0;
    PDFEarthworkResult result = PDFEarthwork::calculate(Helper::square(100), { }, Helper::spot(100.0), Helper::flat(100.0), settings, 1.0);
    QVERIFY(qFuzzyCompare(result.stripVolume, 5000.0));
    QVERIFY(qFuzzyCompare(result.fillVolume, 5000.0));
    QVERIFY(qFuzzyCompare(result.adjustedFillVolume, 5500.0));
    QVERIFY(qFuzzyCompare(result.netVolume, -5500.0));

    // Excess cut hauled away loose
    settings = PDFEarthworkSettings();
    settings.swellPercent = 25.0;
    result = PDFEarthwork::calculate(Helper::square(100), { }, Helper::spot(100.0), Helper::flat(98.0), settings, 1.0);
    QVERIFY(qFuzzyCompare(result.cutVolume, 20000.0));
    QVERIFY(qFuzzyCompare(result.netVolume, 20000.0));
    QVERIFY(qFuzzyCompare(result.haulVolume, 25000.0));
    QVERIFY(qFuzzyCompare(result.maxCut, 2.0));

    // Settings
    settings.stripDepth = 0.25;
    settings.usePad = true;
    settings.padElevation = 98.5;
    QCOMPARE(PDFEarthworkSettings::fromJson(settings.toJson()), settings);
    QCOMPARE(PDFEarthworkSettings::fromJson(QJsonObject()), PDFEarthworkSettings());
    QJsonObject invalid;
    invalid["grid"] = -1.0;
    invalid["strip"] = -3.0;
    QCOMPARE(PDFEarthworkSettings::fromJson(invalid), PDFEarthworkSettings());
}

void EarthworkTest::cutoutsAndLargeAreas()
{
    using Helper = EarthworkTestHelper;

    // A building of 20 x 20 ft inside is not graded
    const QPolygonF cutout({ QPointF(40, 40), QPointF(60, 40), QPointF(60, 60), QPointF(40, 60) });
    PDFEarthworkSettings settings;
    settings.gridSpacing = 1.0;
    PDFEarthworkResult result = PDFEarthwork::calculate(Helper::square(100), { cutout }, Helper::spot(100.0), Helper::flat(101.0), settings, 1.0);
    QVERIFY(qFuzzyCompare(result.area, 9600.0));
    QVERIFY(qFuzzyCompare(result.fillVolume, 9600.0));
    QCOMPARE(result.cells.size(), size_t(9600));

    // Overlapping cutouts and a cutout over the edge are subtracted once and only inside of the area
    const QPolygonF second({ QPointF(50, 40), QPointF(70, 40), QPointF(70, 60), QPointF(50, 60) });
    const QPolygonF overhanging({ QPointF(-10, 0), QPointF(-10, 10), QPointF(10, 10), QPointF(10, 0) });
    result = PDFEarthwork::calculate(Helper::square(100), { cutout, second, overhanging }, Helper::spot(100.0), Helper::flat(101.0), settings, 1.0);
    QVERIFY2(qAbs(result.area - 9300.0) < 1e-3, qPrintable(QString::number(result.area)));
    QVERIFY2(qAbs(result.fillVolume - 9300.0) < 1e-3, qPrintable(QString::number(result.fillVolume)));

    // Triangle: the cells are scaled to the exact area
    const QPolygonF triangle({ QPointF(0, 0), QPointF(100, 0), QPointF(0, 100) });
    settings.gridSpacing = 7.0;
    result = PDFEarthwork::calculate(triangle, { }, Helper::spot(100.0), Helper::flat(101.0), settings, 1.0);
    QVERIFY(qFuzzyCompare(result.fillVolume, 5000.0));

    // Huge area: the grid is enlarged
    settings.gridSpacing = 0.1;
    result = PDFEarthwork::calculate(Helper::square(1000), { }, Helper::spot(100.0), Helper::flat(101.0), settings, 1.0);
    QVERIFY(result.cells.size() <= size_t(PDFEarthwork::MAX_CELLS));
    QVERIFY(result.gridSpacing > 0.1);
    QVERIFY2(qAbs(result.fillVolume - 1000000.0) < 1e-3, qPrintable(QString::number(result.fillVolume, 'f', 6)));

    // Area smaller than a cell
    settings.gridSpacing = 50.0;
    result = PDFEarthwork::calculate(QPolygonF({ QPointF(10, 10), QPointF(12, 10), QPointF(12, 12) }), { }, Helper::spot(100.0), Helper::flat(103.0), settings, 1.0);
    QVERIFY(result.isValid());
    QVERIFY(qFuzzyCompare(result.fillVolume, 6.0));
}

void EarthworkTest::invalidInput()
{
    using Helper = EarthworkTestHelper;
    const PDFEarthworkSettings settings;
    QVERIFY(!PDFEarthwork::calculate(QPolygonF(), { }, Helper::spot(100), Helper::flat(100), settings, 1.0).isValid());
    QVERIFY(!PDFEarthwork::calculate(QPolygonF({ QPointF(0, 0), QPointF(1, 1), QPointF(2, 2) }), { }, Helper::spot(100), Helper::flat(100), settings, 1.0).isValid());
    QVERIFY(!PDFEarthwork::calculate(Helper::square(10), { }, PDFEarthworkSurfaceData(), Helper::flat(100), settings, 1.0).isValid());
    QVERIFY(!PDFEarthwork::calculate(Helper::square(10), { }, Helper::spot(100), PDFEarthworkSurfaceData(), settings, 1.0).isValid());
    QVERIFY(!PDFEarthwork::calculate(Helper::square(10), { }, Helper::spot(100), Helper::flat(100), settings, 0.0).isValid());
    PDFEarthworkSettings zeroGrid;
    zeroGrid.gridSpacing = 0.0;
    QVERIFY(!PDFEarthwork::calculate(Helper::square(10), { }, Helper::spot(100), Helper::flat(100), zeroGrid, 1.0).isValid());
}

void EarthworkTest::surfaceElevations()
{
    PDFEarthworkSurfaceData surface;
    QVERIFY(std::isnan(surface.getElevation(QPointF(0, 0))));

    // Spots alone: inverse distance weighting
    surface.spots.push_back(PDFEarthworkSurfaceData::Spot{ QPointF(0, 0), 100.0 });
    surface.spots.push_back(PDFEarthworkSurfaceData::Spot{ QPointF(10, 0), 110.0 });
    QCOMPARE(surface.getElevation(QPointF(0, 0)), 100.0);
    QVERIFY(qFuzzyCompare(surface.getElevation(QPointF(5, 0)), 105.0));
    QVERIFY(surface.getElevation(QPointF(2, 0)) < 103.0);

    // A closed contour around a hill and a spot on its top
    PDFEarthworkSurfaceData hill;
    hill.contours.push_back(PDFEarthworkSurfaceData::Contour{ { QPointF(-10, -10), QPointF(10, -10), QPointF(10, 10), QPointF(-10, 10) }, true, 100.0 });
    hill.spots.push_back(PDFEarthworkSurfaceData::Spot{ QPointF(0, 0), 104.0 });
    QCOMPARE(hill.getElevation(QPointF(0, 0)), 104.0);
    QVERIFY(qFuzzyCompare(hill.getElevation(QPointF(5, 0)), 102.0));
    QCOMPARE(hill.getElevation(QPointF(-10, 3)), 100.0);    // on the closing side

    // One elevation only
    PDFEarthworkSurfaceData level;
    level.contours.push_back(PDFEarthworkSurfaceData::Contour{ { QPointF(0, 0), QPointF(10, 0) }, false, 50.0 });
    QCOMPARE(level.getElevation(QPointF(3, 30)), 50.0);
}

void EarthworkTest::contoursOfHill()
{
    auto square = [](PDFReal size, PDFReal elevation)
    {
        return PDFEarthworkSurfaceData::Contour{ { QPointF(-size, -size), QPointF(size, -size), QPointF(size, size), QPointF(-size, size) }, true, elevation };
    };

    // Hill of three contours: between them the elevations are interpolated
    PDFEarthworkSurfaceData hill;
    hill.contours = { square(50.0, 100.0), square(30.0, 101.0), square(10.0, 102.0) };
    QVERIFY(qAbs(hill.getElevation(QPointF(40, 0)) - 100.5) < 1e-9);
    QVERIFY(qAbs(hill.getElevation(QPointF(20, 0)) - 101.5) < 1e-9);
    QVERIFY(qAbs(hill.getElevation(QPointF(30, 0)) - 101.0) < 1e-9);

    // The top is level, it does not sink towards the lower contour behind the highest one
    QVERIFY2(qAbs(hill.getElevation(QPointF(0, 0)) - 102.0) < 1e-9, qPrintable(QString::number(hill.getElevation(QPointF(0, 0)))));
    QVERIFY(qAbs(hill.getElevation(QPointF(5, 3)) - 102.0) < 1e-9);

    // Neither does the ground rise again outside of the lowest contour
    QVERIFY2(qAbs(hill.getElevation(QPointF(70, 0)) - 100.0) < 1e-9, qPrintable(QString::number(hill.getElevation(QPointF(70, 0)))));

    // A spot on the top is used
    hill.spots.push_back(PDFEarthworkSurfaceData::Spot{ QPointF(0, 0), 103.0 });
    QVERIFY(qAbs(hill.getElevation(QPointF(5, 0)) - 102.5) < 1e-9);
}

void EarthworkTest::guessedElevations()
{
    PDFEarthworkSurface surface = PDFEarthworkSurface::None;
    PDFReal elevation = 0.0;
    QVERIFY(PDFEarthwork::guessElevation("EG 102.5", surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Existing);
    QCOMPARE(elevation, 102.5);
    QVERIFY(PDFEarthwork::guessElevation("FG 1,203.25", surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Proposed);
    QCOMPARE(elevation, 1203.25);
    QVERIFY(PDFEarthwork::guessElevation("tc 98.6", surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Proposed);
    QVERIFY(PDFEarthwork::guessElevation("Pad -3", surface, elevation));
    QCOMPARE(elevation, -3.0);
    QVERIFY(PDFEarthwork::guessElevation("845", surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Existing);
    QVERIFY(!PDFEarthwork::guessElevation("Check the drainage", surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::None);
    QVERIFY(!PDFEarthwork::guessElevation("C09.2", surface, elevation) || elevation != 9.2);

    // Labels of grading plans: without a space, after the number, existing and proposed grades together
    auto guess = [&](const char* text, PDFEarthworkSurface expectedSurface, PDFReal expectedElevation)
    {
        surface = PDFEarthworkSurface::None;
        elevation = 0.0;
        const bool ok = PDFEarthwork::guessElevation(QString::fromLatin1(text), surface, elevation);
        const bool expected = expectedSurface != PDFEarthworkSurface::None;
        const bool matches = ok == expected && (!ok || (surface == expectedSurface && qAbs(elevation - expectedElevation) < 1e-9));
        if (!matches)
        {
            qWarning() << text << ok << int(surface) << elevation;
        }
        return matches;
    };
    QVERIFY(guess("TC101.5", PDFEarthworkSurface::Proposed, 101.5));
    QVERIFY(guess("98.6 TC", PDFEarthworkSurface::Proposed, 98.6));
    QVERIFY(guess("EX TC 98.25", PDFEarthworkSurface::Existing, 98.25));
    QVERIFY(guess("EG 100.0 FG 102.5", PDFEarthworkSurface::Proposed, 102.5));
    QVERIFY(guess("103.25 FG 101.5 EG", PDFEarthworkSurface::Proposed, 103.25));
    QVERIFY(guess("101.5 EG 103.25 FG", PDFEarthworkSurface::Proposed, 103.25));
    QVERIFY(guess("FL1", PDFEarthworkSurface::None, 0.0));
    QVERIFY(guess("Lot 2", PDFEarthworkSurface::None, 0.0));
    QVERIFY(guess("Phase 1", PDFEarthworkSurface::None, 0.0));
}

void EarthworkTest::unitsAndColors()
{
    QString unit;
    QCOMPARE(PDFEarthwork::convertVolume(270.0, "ft", &unit), 10.0);
    QCOMPARE(unit, QString("CY"));
    QCOMPARE(PDFEarthwork::convertVolume(46656.0, "in", &unit), 1.0);
    QCOMPARE(PDFEarthwork::convertVolume(5.0, "m", &unit), 5.0);
    QCOMPARE(unit, QString("m³"));
    QCOMPARE(PDFEarthwork::convertVolume(2e6, "cm", &unit), 2.0);
    QCOMPARE(PDFEarthwork::convertVolume(3.0, "yd", &unit), 3.0);
    QCOMPARE(unit, QString("CY"));

    QCOMPARE(PDFEarthwork::getDepthColor(0.0, 2.0), QColor(Qt::white));
    const QColor cut = PDFEarthwork::getDepthColor(-2.0, 2.0);
    const QColor fill = PDFEarthwork::getDepthColor(2.0, 2.0);
    QVERIFY(cut.red() > cut.green() && cut.red() > cut.blue());
    QVERIFY(fill.green() > fill.red() && fill.green() > fill.blue());
    QVERIFY(PDFEarthwork::getDepthColor(-0.5, 2.0).green() > cut.green());
    QCOMPARE(PDFEarthwork::getDepthColor(5.0, 2.0), fill);
    QCOMPARE(PDFEarthwork::getDepthColor(1.0, 0.0), fill);

    QCOMPARE(PDFEarthwork::getSurfaceName(PDFEarthworkSurface::Existing), QString("Existing"));
    QCOMPARE(PDFEarthwork::getSurfaceName(PDFEarthworkSurface::Proposed), QString("Proposed"));
}

void EarthworkTest::documentData()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();

    PDFDocumentBuilder builder(&sheet.document);
    PDFEarthwork::writeElevation(&builder, sheet.low, PDFEarthworkSurface::Existing, 100.25);
    PDFEarthwork::writeElevation(&builder, sheet.spot, PDFEarthworkSurface::Proposed, 105.0);

    PDFEarthworkSettings settings;
    settings.gridSpacing = 2.0;
    settings.stripDepth = 0.5;
    settings.usePad = true;
    settings.padElevation = 104.0;
    PDFEarthworkResult result = PDFEarthwork::calculate(QPolygonF({ QPointF(100, 100), QPointF(300, 100), QPointF(300, 200), QPointF(100, 200) }), { },
                                                       Helper::spot(100.0), Helper::flat(101.0), settings, 0.1);
    QVERIFY(result.isValid());
    PDFEarthwork::writeCalculation(&builder, sheet.area, settings, result, "ft");
    const PDFObjectReference map = PDFEarthwork::createMap(&builder, &sheet.document, 0, sheet.area, result, "Cut 0 CY");
    QVERIFY(map.isValid());
    PDFDocument document = Helper::writeAndRead(builder.build());
    QCOMPARE(document.getCatalog()->getPageCount(), size_t(1));

    auto dictionary = [&document](PDFObjectReference reference) { return document.getDictionaryFromObject(document.getObjectByReference(reference)); };
    PDFEarthworkSurface surface = PDFEarthworkSurface::None;
    PDFReal elevation = 0.0;
    QVERIFY(PDFEarthwork::readElevation(&document.getStorage(), dictionary(sheet.low), surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Existing);
    QCOMPARE(elevation, 100.25);
    QVERIFY(PDFEarthwork::readElevation(&document.getStorage(), dictionary(sheet.spot), surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Proposed);
    QVERIFY(!PDFEarthwork::readElevation(&document.getStorage(), dictionary(sheet.high), surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::None);
    QVERIFY(!PDFEarthwork::readElevation(nullptr, nullptr, surface, elevation));

    // Settings of the calculation are read back
    QCOMPARE(PDFEarthwork::readSettings(&document.getStorage(), dictionary(sheet.area)), settings);
    QCOMPARE(PDFEarthwork::readSettings(&document.getStorage(), dictionary(sheet.low)), PDFEarthworkSettings());

    // The map is the first annotation of the page, it is no markup of the takeoff
    const std::vector<PDFObjectReference> annotations = document.getCatalog()->getPage(0)->getAnnotations();
    QCOMPARE(annotations.front(), map);
    const PDFDictionary* mapDictionary = dictionary(map);
    QVERIFY(mapDictionary && mapDictionary->hasKey(PDFEarthwork::MAP_KEY));
    PDFAnnotationPtr mapAnnotation = PDFAnnotation::parse(&document.getStorage(), map);
    QVERIFY(mapAnnotation && mapAnnotation->getType() == AnnotationType::Stamp);
    QCOMPARE(mapAnnotation->getContents(), QString("Cut 0 CY"));
    QVERIFY(qAbs(mapAnnotation->getRectangle().width() - 200.0) < 1e-6);
    const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    QVERIFY(std::none_of(items.cbegin(), items.cend(), [map](const PDFMarkupsListItem& item) { return item.annotation == map; }));
    QVERIFY(std::any_of(items.cbegin(), items.cend(), [&sheet](const PDFMarkupsListItem& item) { return item.annotation == sheet.area; }));

    // A new map of the area replaces the old one; the elevation can be removed
    PDFDocumentBuilder secondBuilder(&document);
    const PDFObjectReference secondMap = PDFEarthwork::createMap(&secondBuilder, &document, 0, sheet.area, result, "Again");
    PDFEarthwork::writeElevation(&secondBuilder, sheet.low, PDFEarthworkSurface::None, 0.0);
    document = Helper::writeAndRead(secondBuilder.build());
    int mapCount = 0;
    for (const PDFObjectReference& reference : document.getCatalog()->getPage(0)->getAnnotations())
    {
        const PDFDictionary* annotation = dictionary(reference);
        mapCount += (annotation && annotation->hasKey(PDFEarthwork::MAP_KEY)) ? 1 : 0;
    }
    QCOMPARE(mapCount, 1);
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().size(), annotations.size());
    QCOMPARE(document.getCatalog()->getPage(0)->getAnnotations().front(), secondMap);
    QVERIFY(!PDFEarthwork::readElevation(&document.getStorage(), dictionary(sheet.low), surface, elevation));

    // Nothing to draw
    PDFDocumentBuilder thirdBuilder(&document);
    QVERIFY(!PDFEarthwork::createMap(&thirdBuilder, &document, 0, sheet.area, PDFEarthworkResult(), QString()).isValid());
    QVERIFY(!PDFEarthwork::createMap(&thirdBuilder, &document, 5, sheet.area, result, QString()).isValid());
}

void EarthworkTest::controllerApply()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    EarthworkFixture fixture(std::move(sheet.document), 0.1);   // 1 point = 0.1 ft
    QVERIFY(fixture.controller->getAction()->isEnabled());

    // Roles and elevations from the selection
    std::vector<EarthworkMarkup> markups = fixture.controller->getMarkups({ sheet.low, sheet.area, sheet.high, sheet.spot, sheet.note });
    QCOMPARE(markups.size(), size_t(5));
    auto find = [&markups](PDFObjectReference reference) -> EarthworkMarkup&
    {
        return *std::find_if(markups.begin(), markups.end(), [reference](const EarthworkMarkup& markup) { return markup.annotation == reference; });
    };
    QCOMPARE(find(sheet.area).role, EarthworkMarkup::Role::SiteArea);
    QVERIFY(find(sheet.area).closed);
    QCOMPARE(find(sheet.low).role, EarthworkMarkup::Role::Existing);
    QCOMPARE(find(sheet.low).elevation, 100.0);
    QVERIFY(find(sheet.low).hasElevation);
    QCOMPARE(find(sheet.high).elevation, 110.0);
    QCOMPARE(find(sheet.spot).role, EarthworkMarkup::Role::Proposed);
    QCOMPARE(find(sheet.spot).points.size(), size_t(1));
    QVERIFY(QLineF(find(sheet.spot).points.front(), QPointF(200, 150)).length() < 10.0);   // center of the icon
    QVERIFY(!find(sheet.note).hasElevation);
    QCOMPARE(find(sheet.note).name, QString("Note: Check the drainage"));

    // The sloped site (100 at the left, 110 at the right, 20 x 10 ft) against FG 105: half cut, half fill
    PDFEarthworkSettings settings;
    settings.gridSpacing = 0.5;
    const PDFEarthworkResult result = EarthworkDialog::calculate(markups, settings, 0.1);
    QVERIFY2(result.isValid(), qPrintable(result.errorMessage));
    QVERIFY(qFuzzyCompare(result.area, 200.0));
    QVERIFY(qAbs(result.cutVolume - 250.0) < 1.0);
    QVERIFY(qAbs(result.fillVolume - 250.0) < 1.0);

    // Two site areas are refused
    std::vector<EarthworkMarkup> twoAreas = markups;
    twoAreas.push_back(find(sheet.area));
    QVERIFY(!EarthworkDialog::calculate(twoAreas, settings, 0.1).isValid());

    // Applied in one modification
    QVERIFY(fixture.controller->apply(markups, settings, true));
    QCOMPARE(fixture.modificationCount, 1);
    PDFEarthworkSurface surface = PDFEarthworkSurface::None;
    PDFReal elevation = 0.0;
    QVERIFY(PDFEarthwork::readElevation(&fixture.document->getStorage(), fixture.dictionary(sheet.high), surface, elevation));
    QCOMPARE(elevation, 110.0);
    QVERIFY(PDFEarthwork::readElevation(&fixture.document->getStorage(), fixture.dictionary(sheet.spot), surface, elevation));
    QCOMPARE(surface, PDFEarthworkSurface::Proposed);
    QVERIFY(!PDFEarthwork::readElevation(&fixture.document->getStorage(), fixture.dictionary(sheet.note), surface, elevation));
    QVERIFY(fixture.dictionary(sheet.area)->hasKey(PDFEarthwork::EARTHWORK_KEY));
    QCOMPARE(PDFEarthwork::readSettings(&fixture.document->getStorage(), fixture.dictionary(sheet.area)), settings);
    QCOMPARE(fixture.maps().size(), size_t(1));

    // Without the map the earlier one is removed, it would show the depths of another calculation
    settings.stripDepth = 0.25;
    QVERIFY(fixture.controller->apply(markups, settings, false));
    QCOMPARE(fixture.modificationCount, 2);
    QVERIFY(fixture.maps().empty());

    // Unchanged - nothing is written, also when the time has changed
    QTest::qWait(1100);
    QVERIFY(!fixture.controller->apply(markups, settings, false));
    QCOMPARE(fixture.modificationCount, 2);

    // Read again, the stored elevations win (the area with the calculation is the site)
    std::vector<EarthworkMarkup> again = fixture.controller->getMarkups({ sheet.area, sheet.high, sheet.spot });
    QCOMPARE(again.front().role, EarthworkMarkup::Role::SiteArea);
    QCOMPARE(again[1].elevation, 110.0);

    // Invalid input changes nothing
    for (EarthworkMarkup& markup : markups)
    {
        markup.role = EarthworkMarkup::Role::NotUsed;
    }
    QVERIFY(!fixture.controller->apply(markups, settings, true));
    QCOMPARE(fixture.modificationCount, 2);
}

void EarthworkTest::controllerSelection()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();

    // A contour on another sheet and a measured contour named by its elevation
    PDFDocumentBuilder builder(&sheet.document);
    const PDFObjectReference otherPage = builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference other = builder.createAnnotationPolyline(otherPage, QPolygonF({ QPointF(200, 50), QPointF(200, 250) }), 1.0, QColor(), Qt::gray, "Alice",
                                                                      "Contour", "EG 500", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference unnamed = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(150, 50), QPointF(150, 250) }), 1.0, QColor(), Qt::gray, "Alice",
                                                                        "EG 102.5", "Top of the bank", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference bare = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(170, 50), QPointF(170, 250) }), 1.0, QColor(), Qt::gray, "Alice",
                                                                     QString(), QString(), AnnotationLineEnding::None, AnnotationLineEnding::None);
    EarthworkFixture fixture(builder.build(), 0.1);

    const std::vector<EarthworkMarkup> markups = fixture.controller->getMarkups({ other, sheet.area, sheet.low, unnamed });
    QCOMPARE(markups.size(), size_t(3));
    for (const EarthworkMarkup& markup : markups)
    {
        QVERIFY(markup.annotation != other);
        if (markup.annotation == unnamed)
        {
            QVERIFY(markup.hasElevation);
            QCOMPARE(markup.elevation, 102.5);
        }
    }

    // A selected line without an elevation is reported, a note is no elevation
    QString resultText;
    fixture.controller->setDialogFunction([&](EarthworkDialog* dialog)
    {
        resultText = dialog->findChild<QLabel*>("earthworkResultLabel")->text();
        return false;
    });
    fixture.annotations.setSelectedAnnotations({ sheet.area, sheet.low, sheet.high, sheet.spot });
    fixture.controller->showDialog();
    QVERIFY2(!resultText.contains("without an elevation"), qPrintable(resultText));
    fixture.annotations.setSelectedAnnotations({ sheet.area, sheet.low, sheet.high, sheet.spot, sheet.note, bare });
    fixture.controller->showDialog();
    QVERIFY2(resultText.contains("1 markup(s) without an elevation"), qPrintable(resultText));
}

void EarthworkTest::controllerDialog()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    EarthworkFixture fixture(std::move(sheet.document), 0.1);

    fixture.annotations.setSelectedAnnotations({ sheet.area, sheet.low, sheet.high, sheet.spot });
    bool dialogShown = false;
    fixture.controller->setDialogFunction([&](EarthworkDialog* dialog)
    {
        dialogShown = true;
        QTableWidget* table = dialog->getTable();
        if (table->rowCount() != 4)
        {
            return false;
        }

        // A line can't be the site area
        for (int row = 0; row < table->rowCount(); ++row)
        {
            QComboBox* role = qobject_cast<QComboBox*>(table->cellWidget(row, 1));
            const bool closed = dialog->getMarkups()[row].closed;
            if (!role || (role->findData(int(EarthworkMarkup::Role::SiteArea)) >= 0) != closed)
            {
                return false;
            }
        }

        QLabel* resultLabel = dialog->findChild<QLabel*>("earthworkResultLabel");
        if (!resultLabel || !resultLabel->text().startsWith("Cut: 9.3 CY"))
        {
            qWarning() << resultLabel->text();
            return false;
        }

        // Proposed pad at 100: everything is cut, typed elevation of the high contour
        dialog->findChild<QCheckBox*>("earthworkPadCheckBox")->setChecked(true);
        dialog->findChild<QDoubleSpinBox*>("earthworkPadSpinBox")->setValue(100.0);
        dialog->findChild<QDoubleSpinBox*>("earthworkGridSpinBox")->setValue(0.5);
        if (!(dialog->getResult().fillVolume == 0.0 && qAbs(dialog->getResult().cutVolume - 1000.0) < 5.0))
        {
            qWarning() << dialog->getResult().cutVolume << dialog->getResult().fillVolume;
            return false;
        }
        dialog->findChild<QCheckBox*>("earthworkMapCheckBox")->setChecked(false);

        // No site area - Apply is disabled
        QComboBox* areaRole = qobject_cast<QComboBox*>(table->cellWidget(0, 1));
        areaRole->setCurrentIndex(areaRole->findData(int(EarthworkMarkup::Role::NotUsed)));
        if (dialog->findChild<QPushButton*>("earthworkApplyButton")->isEnabled() || dialog->getResult().isValid())
        {
            return false;
        }
        areaRole->setCurrentIndex(areaRole->findData(int(EarthworkMarkup::Role::SiteArea)));
        return dialog->findChild<QPushButton*>("earthworkApplyButton")->isEnabled();
    });

    fixture.controller->showDialog();
    QVERIFY(dialogShown);
    QCOMPARE(fixture.modificationCount, 1);
    QVERIFY(fixture.maps().empty());
    const PDFEarthworkSettings settings = PDFEarthwork::readSettings(&fixture.document->getStorage(), fixture.dictionary(sheet.area));
    QVERIFY(settings.usePad);
    QCOMPARE(settings.padElevation, 100.0);
    QCOMPARE(settings.gridSpacing, 0.5);

    // The dialog starts with the settings of the area; a cancelled dialog changes nothing
    PDFEarthworkSettings shownSettings;
    fixture.controller->setDialogFunction([&](EarthworkDialog* dialog) { shownSettings = dialog->getSettings(); return false; });
    fixture.controller->showDialog();
    QCOMPARE(shownSettings, settings);
    QCOMPARE(fixture.modificationCount, 1);
}

void EarthworkTest::elevationLabels()
{
    PDFEarthworkSurface surface = PDFEarthworkSurface::None;
    PDFReal elevation = 0.0;

    // Texts with a number, which are no elevation labels
    for (const char* text : { "LT-1", "Lot 12", "Verify 3 poles", "S2 - 25 ft pole", "Phase 1", "Existing 3 poles to remain",
                              "3 new poles", "100W", "12'-6\"", "125.50 sq ft", "45.00 \302\260", "CONTOUR 100,105", "2%" })
    {
        QVERIFY2(!PDFEarthwork::guessElevation(QString::fromUtf8(text), surface, elevation), text);
        QCOMPARE(surface, PDFEarthworkSurface::None);
        QCOMPARE(elevation, 0.0);
    }

    // Notations of the elevation labels
    struct Label
    {
        const char* text;
        PDFEarthworkSurface surface;
        PDFReal elevation;
    };
    for (const Label& label : { Label{ "102.5ft", PDFEarthworkSurface::Existing, 102.5 },
                                Label{ "102.5 ft", PDFEarthworkSurface::Existing, 102.5 },
                                Label{ "845'", PDFEarthworkSurface::Existing, 845.0 },
                                Label{ "T.C. 98.6", PDFEarthworkSurface::Proposed, 98.6 },
                                Label{ "F.G. 103.25", PDFEarthworkSurface::Proposed, 103.25 },
                                Label{ "98.60TC", PDFEarthworkSurface::Proposed, 98.6 },
                                Label{ "98.60 TC", PDFEarthworkSurface::Proposed, 98.6 },
                                Label{ "2% FG 103", PDFEarthworkSurface::Proposed, 103.0 },
                                Label{ "FG=103.5", PDFEarthworkSurface::Proposed, 103.5 },
                                Label{ "FG 103.5 at the corner", PDFEarthworkSurface::Proposed, 103.5 },
                                Label{ "EG-101", PDFEarthworkSurface::Existing, 101.0 },
                                Label{ "EG 102,5", PDFEarthworkSurface::Existing, 102.5 },
                                Label{ "Contour 100", PDFEarthworkSurface::Existing, 100.0 },
                                Label{ "ELEV 845.2", PDFEarthworkSurface::Existing, 845.2 },
                                Label{ "Existing 101.5", PDFEarthworkSurface::Existing, 101.5 },
                                Label{ "Proposed 104 ft", PDFEarthworkSurface::Proposed, 104.0 },
                                Label{ "Building pad 2", PDFEarthworkSurface::Proposed, 2.0 } })
    {
        QVERIFY2(PDFEarthwork::guessElevation(label.text, surface, elevation), label.text);
        QVERIFY2(surface == label.surface, label.text);
        QVERIFY2(qAbs(elevation - label.elevation) < 1e-9, label.text);
    }
}

void EarthworkTest::overlappingCutouts()
{
    using Helper = EarthworkTestHelper;

    // Two buildings overlapping by 10 x 20 ft: 400 + 400 - 200 sq ft are not graded
    const QPolygonF first({ QPointF(40, 40), QPointF(60, 40), QPointF(60, 60), QPointF(40, 60) });
    const QPolygonF second({ QPointF(50, 60), QPointF(50, 40), QPointF(70, 40), QPointF(70, 60) });   // other orientation
    PDFEarthworkSettings settings;
    settings.gridSpacing = 1.0;
    PDFEarthworkResult result = PDFEarthwork::calculate(Helper::square(100), { first, second }, Helper::spot(100.0), Helper::flat(101.0), settings, 1.0);
    QCOMPARE(result.cells.size(), size_t(9400));
    QVERIFY2(qAbs(result.area - 9400.0) < 1e-6, qPrintable(QString::number(result.area, 'f', 6)));
    QVERIFY2(qAbs(result.fillVolume - 9400.0) < 1e-6, qPrintable(QString::number(result.fillVolume, 'f', 6)));

    // A cutout reaching out of the site and the same cutout twice
    const QPolygonF outside({ QPointF(90, 0), QPointF(120, 0), QPointF(120, 100), QPointF(90, 100) });
    result = PDFEarthwork::calculate(Helper::square(100), { outside, outside }, Helper::spot(100.0), Helper::flat(101.0), settings, 1.0);
    QVERIFY2(qAbs(result.area - 9000.0) < 1e-6, qPrintable(QString::number(result.area, 'f', 6)));
    QVERIFY2(qAbs(result.fillVolume - 9000.0) < 1e-6, qPrintable(QString::number(result.fillVolume, 'f', 6)));
}

void EarthworkTest::markupsWithNumbers()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();

    // Markups of the takeoff inside of the site, whose texts hold a number: a count marker,
    // a note, a space, a marker of a takeoff item and a curved measurement
    PDFDocumentBuilder builder(&sheet.document);
    const PDFObjectReference marker = builder.createAnnotationText(sheet.page, QRectF(140, 140, 20, 20), TextAnnotationIcon::Note, "Alice", "Fixture LT-1", "LT-1", false);
    const PDFObjectReference note = builder.createAnnotationText(sheet.page, QRectF(240, 140, 20, 20), TextAnnotationIcon::Note, "Alice", "Note", "Verify 3 poles", false);
    const PDFObjectReference space = builder.createAnnotationPolygon(sheet.page, QPolygonF({ QPointF(110, 110), QPointF(150, 110), QPointF(150, 150), QPointF(110, 150) }),
                                                                     1.0, QColor(), Qt::green, "Alice", "Space", "12");
    const PDFObjectReference item = builder.createAnnotationText(sheet.page, QRectF(260, 110, 20, 20), TextAnnotationIcon::Note, "Alice", "Poles", "25", false);
    const PDFObjectReference arc = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(120, 180), QPointF(180, 180) }), 1.0, QColor(), Qt::red, "Alice",
                                                                    "Arc", "125.50", AnnotationLineEnding::None, AnnotationLineEnding::None);
    const PDFObjectReference area = builder.createAnnotationPolygon(sheet.page, QPolygonF({ QPointF(200, 160), QPointF(240, 160), QPointF(240, 190), QPointF(200, 190) }),
                                                                    1.0, QColor(), Qt::red, "Alice", "Area", "1200");
    const PDFObjectReference stored = builder.createAnnotationText(sheet.page, QRectF(170, 110, 20, 20), TextAnnotationIcon::Note, "Alice", "Fixture LT-2", "LT-2", false);
    const PDFObjectReference label = builder.createAnnotationText(sheet.page, QRectF(400, 500, 20, 20), TextAnnotationIcon::Note, "Alice", QString(), "EG 104.5", false);
    const PDFObjectReference unnamed = builder.createAnnotationText(sheet.page, QRectF(440, 500, 20, 20), TextAnnotationIcon::Note, "Alice", QString(), QString(), false);
    const PDFObjectReference line = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(400, 600), QPointF(500, 600) }), 1.0, QColor(), Qt::gray, "Alice",
                                                                     QString(), QString(), AnnotationLineEnding::None, AnnotationLineEnding::None);

    auto setEntry = [&builder](PDFObjectReference reference, const char* key, PDFObject value)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(key);
        factory << std::move(value);
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(reference, factory.takeObject());
    };
    auto createDictionary = []()
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Name");
        factory << QString("Made up");
        factory.endDictionaryItem();
        factory.endDictionary();
        return factory.takeObject();
    };
    auto createCurvedPath = []()
    {
        PDFObjectFactory factory;
        factory.beginArray();
        factory << std::vector<PDFReal>{ 120.0, 180.0 };
        factory << std::vector<PDFReal>{ 130.0, 195.0, 170.0, 195.0, 180.0, 180.0 };
        factory.endArray();
        return factory.takeObject();
    };
    setEntry(space, "PDF4QT_Space", PDFObject::createBool(true));
    setEntry(item, "PDF4QT_TakeoffItem", createDictionary());
    setEntry(arc, "Measure", createDictionary());
    setEntry(arc, "Path", createCurvedPath());
    setEntry(area, "Measure", createDictionary());
    PDFEarthwork::writeElevation(&builder, stored, PDFEarthworkSurface::Proposed, 104.0);
    PDFDocument document = builder.build();

    EarthworkFixture fixture(std::move(document), 0.1);
    std::vector<EarthworkMarkup> markups = fixture.controller->getMarkups({ sheet.area, sheet.low, sheet.high, sheet.spot, marker, note, space, item, arc, area, stored, label, unnamed, line });
    QCOMPARE(markups.size(), size_t(14));
    auto find = [&markups](PDFObjectReference reference) -> EarthworkMarkup&
    {
        return *std::find_if(markups.begin(), markups.end(), [reference](const EarthworkMarkup& markup) { return markup.annotation == reference; });
    };

    // None of them is an elevation, they are not used
    for (const PDFObjectReference& reference : { marker, note, space, item, arc, area, unnamed })
    {
        QVERIFY2(!find(reference).hasElevation, qPrintable(find(reference).name));
        QVERIFY2(find(reference).role == EarthworkMarkup::Role::NotUsed, qPrintable(find(reference).name));
    }
    QCOMPARE(find(sheet.area).role, EarthworkMarkup::Role::SiteArea);

    // A stored elevation and an elevation label are used
    QCOMPARE(find(stored).role, EarthworkMarkup::Role::Proposed);
    QCOMPARE(find(stored).elevation, 104.0);
    QCOMPARE(find(label).role, EarthworkMarkup::Role::Existing);
    QCOMPARE(find(label).elevation, 104.5);

    // A line without a text waits for its elevation as a contour of the existing grade
    QCOMPARE(find(line).role, EarthworkMarkup::Role::Existing);
    QVERIFY(!find(line).hasElevation);

    // The result is the result of the contours and of the spot (see controllerApply)
    markups.erase(std::remove_if(markups.begin(), markups.end(), [stored, label](const EarthworkMarkup& markup) { return markup.annotation == stored || markup.annotation == label; }), markups.end());
    PDFEarthworkSettings settings;
    settings.gridSpacing = 0.5;
    const PDFEarthworkResult result = EarthworkDialog::calculate(markups, settings, 0.1);
    QVERIFY2(result.isValid(), qPrintable(result.errorMessage));
    QVERIFY2(qAbs(result.cutVolume - 250.0) < 1.0, qPrintable(QString::number(result.cutVolume)));
    QVERIFY2(qAbs(result.fillVolume - 250.0) < 1.0, qPrintable(QString::number(result.fillVolume)));
}

void EarthworkTest::siteAreaWithNumber()
{
    using Helper = EarthworkTestHelper;

    for (const char* text : { "Phase 1", "Building pad 2", "Lot 12" })
    {
        Helper::Sheet sheet = Helper::createSheet();
        PDFDocumentBuilder builder(&sheet.document);
        const PDFObjectReference site = builder.createAnnotationPolygon(sheet.page, QPolygonF({ QPointF(100, 100), QPointF(300, 100), QPointF(300, 200), QPointF(100, 200) }),
                                                                        1.0, QColor(), Qt::blue, "Alice", "Site", text);
        const PDFObjectReference ring = builder.createAnnotationPolygon(sheet.page, QPolygonF({ QPointF(50, 50), QPointF(350, 50), QPointF(350, 250), QPointF(50, 250) }),
                                                                        1.0, QColor(), Qt::gray, "Alice", "Contour", "EG 99");
        PDFEarthwork::writeElevation(&builder, ring, PDFEarthworkSurface::Existing, 99.0);
        PDFDocument document = builder.build();
        EarthworkFixture fixture(std::move(document), 0.1);

        // The only closed shape without a stored elevation is the site
        std::vector<EarthworkMarkup> markups = fixture.controller->getMarkups({ sheet.low, sheet.high, site, ring, sheet.spot });
        QCOMPARE(markups.size(), size_t(5));
        QVERIFY2(markups[2].role == EarthworkMarkup::Role::SiteArea, text);
        QVERIFY2(markups[3].role == EarthworkMarkup::Role::Existing, text);

        // A closed shape without an elevation in its text is preferred
        markups = fixture.controller->getMarkups({ sheet.low, sheet.high, site, sheet.area, sheet.spot });
        if (markups[2].hasElevation)
        {
            QVERIFY2(markups[3].role == EarthworkMarkup::Role::SiteArea, text);
            QVERIFY2(markups[2].role == EarthworkMarkup::Role::Proposed, text);
        }
        else
        {
            QVERIFY2(markups[2].role == EarthworkMarkup::Role::SiteArea, text);
            QVERIFY2(markups[3].role != EarthworkMarkup::Role::SiteArea, text);
        }

        // The dialog is shown
        fixture.annotations.setSelectedAnnotations({ sheet.low, sheet.high, site, sheet.spot });
        bool dialogShown = false;
        fixture.controller->setDialogFunction([&dialogShown](EarthworkDialog*) { dialogShown = true; return false; });
        fixture.controller->showDialog();
        QVERIFY2(dialogShown, text);
    }
}

void EarthworkTest::curvedAndFreehandContours()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();

    PDFDocumentBuilder builder(&sheet.document);

    // A contour drawn by hand, interrupted by its label, so it has two strokes
    const Polygons strokes = { QPolygonF({ QPointF(150, 50), QPointF(150, 100), QPointF(150, 140) }), QPolygonF({ QPointF(150, 160), QPointF(150, 250) }) };
    const PDFObjectReference ink = builder.createAnnotationInk(sheet.page, strokes, 1.0, Qt::gray, "Alice", "Contour", "EG 102");

    // A contour with a curve
    const PDFObjectReference curve = builder.createAnnotationPolyline(sheet.page, QPolygonF({ QPointF(120, 180), QPointF(180, 180) }), 1.0, QColor(), Qt::gray, "Alice",
                                                                      "Contour", "EG 103", AnnotationLineEnding::None, AnnotationLineEnding::None);
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Path");
    factory.beginArray();
    factory << std::vector<PDFReal>{ 120.0, 180.0 };
    factory << std::vector<PDFReal>{ 130.0, 200.0, 170.0, 200.0, 180.0, 180.0 };
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(curve, factory.takeObject());

    // A callout: the arrow is at the place of the elevation, the text next to it
    const PDFObjectReference callout = builder.createAnnotationFreeText(sheet.page, QRectF(200, 120, 200, 100), QRectF(320, 180, 80, 40), "Alice", "Spot", "FG 104.25", TextAlignment(Qt::AlignLeft),
                                                                        QPointF(210, 130), QPointF(300, 200), QPointF(320, 200), AnnotationLineEnding::OpenArrow, AnnotationLineEnding::None);
    EarthworkFixture fixture(builder.build(), 0.1);

    const std::vector<EarthworkMarkup> markups = fixture.controller->getMarkups({ sheet.area, ink, curve, callout });
    QCOMPARE(markups.size(), size_t(4));
    QCOMPARE(markups[0].role, EarthworkMarkup::Role::SiteArea);

    QCOMPARE(markups[1].role, EarthworkMarkup::Role::Existing);
    QCOMPARE(markups[1].elevation, 102.0);
    QCOMPARE(markups[1].points, std::vector<QPointF>({ QPointF(150, 50), QPointF(150, 100), QPointF(150, 140) }));
    QCOMPARE(markups[1].otherLines.size(), size_t(1));
    QCOMPARE(markups[1].otherLines.front(), std::vector<QPointF>({ QPointF(150, 160), QPointF(150, 250) }));
    QVERIFY(!markups[1].closed);

    QCOMPARE(markups[2].elevation, 103.0);
    QVERIFY(markups[2].points.size() > 5);
    QCOMPARE(markups[2].points.front(), QPointF(120, 180));
    QCOMPARE(markups[2].points.back(), QPointF(180, 180));
    PDFReal top = 0.0;
    for (const QPointF& point : markups[2].points)
    {
        top = qMax(top, point.y());
    }
    QVERIFY2(qAbs(top - 195.0) < 0.2, qPrintable(QString::number(top)));

    QCOMPARE(markups[3].role, EarthworkMarkup::Role::Proposed);
    QCOMPARE(markups[3].elevation, 104.25);
    QCOMPARE(markups[3].points, std::vector<QPointF>({ QPointF(210, 130) }));
}

void EarthworkTest::invalidTypedElevation()
{
    using Helper = EarthworkTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    EarthworkFixture fixture(std::move(sheet.document), 0.1);

    PDFEarthworkSettings settings;
    settings.gridSpacing = 0.5;
    QVERIFY(fixture.controller->apply(fixture.controller->getMarkups({ sheet.area, sheet.low, sheet.high, sheet.spot }), settings, false));
    QCOMPARE(fixture.modificationCount, 1);

    fixture.annotations.setSelectedAnnotations({ sheet.area, sheet.low, sheet.high, sheet.spot });
    QStringList errors;
    std::vector<EarthworkMarkup> typedMarkups;
    fixture.controller->setDialogFunction([&](EarthworkDialog* dialog)
    {
        QTableWidget* table = dialog->getTable();
        QPushButton* applyButton = dialog->findChild<QPushButton*>("earthworkApplyButton");
        QLabel* resultLabel = dialog->findChild<QLabel*>("earthworkResultLabel");
        if (table->rowCount() != 4 || !applyButton->isEnabled() || table->item(2, 2)->text() != "110")
        {
            errors << "start";
            return false;
        }

        // An elevation with the unit or with a decimal comma is understood
        table->item(2, 2)->setText("112.5 ft");
        if (!dialog->getMarkups()[2].hasElevation || dialog->getMarkups()[2].elevation != 112.5 || !applyButton->isEnabled())
        {
            errors << "unit";
        }
        table->item(2, 2)->setText("112,5");
        if (!dialog->getMarkups()[2].hasElevation || dialog->getMarkups()[2].elevation != 112.5 || !applyButton->isEnabled())
        {
            errors << "comma";
        }

        // A text, which is no number, is reported, the contour is not left out silently
        table->item(2, 2)->setText("11o");
        if (applyButton->isEnabled() || dialog->getResult().isValid())
        {
            errors << "invalid text accepted";
        }
        if (!resultLabel->text().contains("11o"))
        {
            errors << "invalid text not reported: " + resultLabel->text();
        }
        if (table->item(2, 2)->toolTip().isEmpty())
        {
            errors << "cell not marked";
        }

        // A markup, which is not used, does not block the calculation
        QComboBox* role = qobject_cast<QComboBox*>(table->cellWidget(2, 1));
        role->setCurrentIndex(role->findData(int(EarthworkMarkup::Role::NotUsed)));
        if (!dialog->getResult().isValid() || !applyButton->isEnabled())
        {
            errors << "invalid text of a markup, which is not used";
        }
        role->setCurrentIndex(role->findData(int(EarthworkMarkup::Role::Existing)));

        // An empty cell removes the elevation
        table->item(2, 2)->setText(QString());
        if (dialog->getMarkups()[2].hasElevation || !table->item(2, 2)->toolTip().isEmpty())
        {
            errors << "empty";
        }

        // The stored elevation is kept by the invalid text
        table->item(2, 2)->setText("11o");
        typedMarkups = dialog->getMarkups();
        return false;
    });
    fixture.controller->showDialog();
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join("; ")));
    QCOMPARE(typedMarkups.size(), size_t(4));
    QVERIFY(typedMarkups[2].hasElevation);
    QCOMPARE(typedMarkups[2].elevation, 110.0);
    QVERIFY(!EarthworkDialog::calculate(typedMarkups, settings, 0.1).isValid());
    QVERIFY(!fixture.controller->apply(typedMarkups, settings, false));

    // The invalid elevation was not applied, the stored elevation stays
    QCOMPARE(fixture.modificationCount, 1);
    PDFEarthworkSurface surface = PDFEarthworkSurface::None;
    PDFReal elevation = 0.0;
    QVERIFY(PDFEarthwork::readElevation(&fixture.document->getStorage(), fixture.dictionary(sheet.high), surface, elevation));
    QCOMPARE(elevation, 110.0);
}

QTEST_MAIN(EarthworkTest)

#include "tst_earthworktest.moc"
