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

#include "joistgridcontroller.h"

#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfmarkuplayout.h"
#include "pdfmarkupslist.h"
#include "pdfprogress.h"
#include "pdftakeoffitems.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgettool.h"

#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QTimer>

#include <cmath>
#include <set>

using namespace pdf;
using namespace pdfplugin;

class MarkupLayoutTest : public QObject
{
    Q_OBJECT

private slots:
    void longestSide();
    void joistsInRectangle();
    void joistsAroundCutout();
    void joistsInTriangleAndRotated();
    void gridAndTiles();
    void invalidLayouts();
    void annotationInTakeoff();
    void controllerCreatesLayouts();
    void controllerDialog();
    void edgeMembersOfSkewedArea();
    void spacingLargerThanArea();
    void quantitiesFollowDrawnMembers();
    void scaleChangeUpdatesLayouts();
    void angleOnRotatedSheet();
    void scaleOfTheArea();
};

class MarkupLayoutTestHelper
{
public:
    MarkupLayoutTestHelper() = delete;

    static PDFReal totalLength(const std::vector<QLineF>& lines)
    {
        PDFReal length = 0.0;
        for (const QLineF& line : lines)
        {
            length += line.length();
        }
        return length;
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
        PDFObjectReference line;
    };

    /// Sheet with an area 0..200 x 0..100 at 100, 100 and a line
    static Sheet createSheet()
    {
        Sheet sheet;
        PDFDocumentBuilder builder;
        sheet.page = builder.appendPage(QRectF(0, 0, 612, 792));
        sheet.area = builder.createAnnotationPolygon(sheet.page, QPolygonF({ QPointF(100, 100), QPointF(300, 100), QPointF(300, 200), QPointF(100, 200) }),
                                                     1.0, QColor(), Qt::blue, "Alice", "Deck", QString());
        sheet.line = builder.createAnnotationLine(sheet.page, QRectF(0, 0, 612, 792), QPointF(50, 500), QPointF(250, 500), 1.0, QColor(), Qt::red, "Alice", "Line", QString(),
                                                  AnnotationLineEnding::None, AnnotationLineEnding::None);
        sheet.document = builder.build();
        return sheet;
    }
};

void MarkupLayoutTest::longestSide()
{
    QCOMPARE(PDFMarkupLayout::getLongestSideAngle(QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) })), 0.0);
    QCOMPARE(PDFMarkupLayout::getLongestSideAngle(QPolygonF({ QPointF(0, 0), QPointF(50, 0), QPointF(50, 100), QPointF(0, 100) })), 90.0);

    QTransform rotation;
    rotation.rotate(30.0);
    const PDFReal angle = PDFMarkupLayout::getLongestSideAngle(rotation.map(QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) })));
    QVERIFY(qAbs(angle - 30.0) < 1e-9);
}

void MarkupLayoutTest::joistsInRectangle()
{
    using Helper = MarkupLayoutTestHelper;
    const QPolygonF rectangle({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) });

    // Across the longest side: members span the short way, x = 0, 10, ..., 100
    PDFMarkupLayout::Settings settings;
    settings.spacing = 10.0;
    PDFMarkupLayout::Result result = PDFMarkupLayout::compute(rectangle, { }, settings);
    QVERIFY(result.isValid());
    QCOMPARE(result.members.size(), size_t(11));
    QVERIFY(result.crossMembers.empty());
    QVERIFY(qAbs(result.length - 550.0) < 1e-6);
    QVERIFY(qAbs(Helper::totalLength(result.members) - result.length) < 1e-6);
    QCOMPARE(result.angle, 90.0);
    for (const QLineF& member : result.members)
    {
        QVERIFY(qAbs(member.dx()) < 1e-9);
        QVERIFY(qAbs(std::abs(member.dy()) - 50.0) < 1e-6);
    }

    // Along the longest side: y = 0, 10, ..., 50
    settings.direction = PDFMarkupLayout::Direction::AlongLongestSide;
    result = PDFMarkupLayout::compute(rectangle, { }, settings);
    QCOMPARE(result.members.size(), size_t(6));
    QVERIFY(qAbs(result.length - 600.0) < 1e-6);

    // Spacing, which does not divide the size: the last member stays on the edge
    settings.direction = PDFMarkupLayout::Direction::AcrossLongestSide;
    settings.spacing = 16.0;
    result = PDFMarkupLayout::compute(rectangle, { }, settings);
    QCOMPARE(result.members.size(), size_t(8));     // 0, 16, ..., 96 and 100

    // Members only inside of the area
    settings.spacing = 10.0;
    settings.membersAtEdges = false;
    result = PDFMarkupLayout::compute(rectangle, { }, settings);
    QCOMPARE(result.members.size(), size_t(9));
    QVERIFY(qAbs(result.length - 450.0) < 1e-6);
}

void MarkupLayoutTest::joistsAroundCutout()
{
    const QPolygonF rectangle({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) });
    const QPolygonF opening({ QPointF(40, 15), QPointF(60, 15), QPointF(60, 35), QPointF(40, 35) });

    PDFMarkupLayout::Settings settings;
    settings.spacing = 10.0;
    settings.direction = PDFMarkupLayout::Direction::Angle;
    settings.angle = 0.0;

    // Rows 20 and 30 are interrupted by the opening (two pieces each)
    const PDFMarkupLayout::Result result = PDFMarkupLayout::compute(rectangle, { opening }, settings);
    QCOMPARE(result.members.size(), size_t(8));
    QVERIFY(qAbs(result.length - 560.0) < 1e-6);

    // Overlapping openings have no members in their common part (40..70), an opening over the edge
    // (-20..10) has none outside of the area
    const QPolygonF second({ QPointF(70, 15), QPointF(50, 15), QPointF(50, 35), QPointF(70, 35) });
    const QPolygonF overhanging({ QPointF(-20, 15), QPointF(10, 15), QPointF(10, 35), QPointF(-20, 35) });
    const PDFMarkupLayout::Result overlapping = PDFMarkupLayout::compute(rectangle, { opening, second, overhanging }, settings);
    QCOMPARE(overlapping.members.size(), size_t(8));
    QVERIFY2(qAbs(overlapping.length - (4 * 100.0 + 2 * 60.0)) < 1e-6, qPrintable(QString::number(overlapping.length)));
    for (const QLineF& member : overlapping.members)
    {
        QVERIFY(qMin(member.x1(), member.x2()) > -1e-6);
    }

    PDFMarkupLayout::Settings tiles;
    tiles.type = PDFMarkupLayout::Type::Grid;
    tiles.direction = PDFMarkupLayout::Direction::AlongLongestSide;
    tiles.spacing = 10.0;
    tiles.spacing2 = 10.0;
    const QPolygonF first({ QPointF(40, 10), QPointF(60, 10), QPointF(60, 30), QPointF(40, 30) });
    const QPolygonF shifted({ QPointF(50, 10), QPointF(70, 10), QPointF(70, 30), QPointF(50, 30) });
    const PDFMarkupLayout::Result tiled = PDFMarkupLayout::compute(rectangle, { first, shifted }, tiles);
    QCOMPARE(tiled.tiles, 50 - 6);
    QCOMPARE(tiled.fullTiles, 50 - 6);
}

void MarkupLayoutTest::joistsInTriangleAndRotated()
{
    // Triangle: members shorten towards the apex, the apex itself has no member
    PDFMarkupLayout::Settings settings;
    settings.spacing = 10.0;
    settings.direction = PDFMarkupLayout::Direction::Angle;
    settings.angle = 0.0;
    PDFMarkupLayout::Result result = PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(0, 100) }), { }, settings);
    QCOMPARE(result.members.size(), size_t(10));
    QVERIFY(qAbs(result.length - 550.0) < 1e-3);  // edge members are found just inside of the slanted side

    // Rotated rectangle: the same members as the upright one, turned with it
    QTransform rotation;
    rotation.rotate(30.0);
    const QPolygonF rotated = rotation.map(QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) }));
    settings.direction = PDFMarkupLayout::Direction::AcrossLongestSide;
    result = PDFMarkupLayout::compute(rotated, { }, settings);
    QCOMPARE(result.members.size(), size_t(11));
    QVERIFY(qAbs(result.length - 550.0) < 1e-6);
    QVERIFY(qAbs(result.angle - 120.0) < 1e-9);
    for (const QLineF& member : result.members)
    {
        QVERIFY(qAbs(member.length() - 50.0) < 1e-6);
        QVERIFY(rotated.containsPoint(member.center(), Qt::OddEvenFill) || rotated.boundingRect().contains(member.center()));
    }
}

void MarkupLayoutTest::gridAndTiles()
{
    const QPolygonF rectangle({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) });

    PDFMarkupLayout::Settings settings;
    settings.type = PDFMarkupLayout::Type::Grid;
    settings.direction = PDFMarkupLayout::Direction::AlongLongestSide;
    settings.spacing = 10.0;
    settings.spacing2 = 25.0;
    PDFMarkupLayout::Result result = PDFMarkupLayout::compute(rectangle, { }, settings);
    QCOMPARE(result.members.size(), size_t(6));
    QCOMPARE(result.crossMembers.size(), size_t(5));
    QVERIFY(qAbs(result.length - 600.0) < 1e-6);
    QVERIFY(qAbs(result.crossLength - 250.0) < 1e-6);
    QCOMPARE(result.getMemberCount(), 11);
    QCOMPARE(result.tiles, 20);
    QCOMPARE(result.fullTiles, 20);
    for (const QLineF& member : result.crossMembers)
    {
        QVERIFY(qAbs(member.dx()) < 1e-9);
    }

    // Partial tiles at the edge (100 / 30 = 3.33 columns) and a hole of a whole tile
    settings.spacing = 10.0;
    settings.spacing2 = 30.0;
    result = PDFMarkupLayout::compute(rectangle, { QPolygonF({ QPointF(0, 0), QPointF(30, 0), QPointF(30, 10), QPointF(0, 10) }) }, settings);
    QCOMPARE(result.tiles, 5 * 4 - 1);
    QCOMPARE(result.fullTiles, 5 * 3 - 1);
}

void MarkupLayoutTest::invalidLayouts()
{
    const QPolygonF rectangle({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) });
    PDFMarkupLayout::Settings settings;
    settings.spacing = 0.0;
    QVERIFY(!PDFMarkupLayout::compute(rectangle, { }, settings).isValid());

    settings.spacing = 0.001;   // too many members
    QVERIFY(!PDFMarkupLayout::compute(rectangle, { }, settings).isValid());

    settings.spacing = 10.0;
    QVERIFY(!PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 0), QPointF(100, 0) }), { }, settings).isValid());
    QVERIFY(!PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(200, 0) }), { }, settings).isValid());

    QCOMPARE(PDFMarkupLayout::formatSpacing(16.0 / 12.0, "ft"), QString("16 in"));
    QCOMPARE(PDFMarkupLayout::formatSpacing(5.0, "ft"), QString("5 ft"));
    QCOMPARE(PDFMarkupLayout::formatSpacing(0.4, "m"), QString("0.4 m"));
    QCOMPARE(PDFMarkupLayout::getDefaultSubject(PDFMarkupLayout::Type::Joists, 16.0 / 12.0, 0.0, "ft"), QString("Joists 16 in O.C."));
    QCOMPARE(PDFMarkupLayout::getDefaultSubject(PDFMarkupLayout::Type::Grid, 2.0, 4.0, "ft"), QString("Grid 24 in x 4 ft"));
}

void MarkupLayoutTest::annotationInTakeoff()
{
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();

    // 1 point = 0.1 ft: the area is 20 x 10 ft, joists 16 in O.C. across it
    PDFMarkupLayout::Settings settings;
    settings.spacing = (16.0 / 12.0) / 0.1;
    const QPolygonF area({ QPointF(100, 100), QPointF(300, 100), QPointF(300, 200), QPointF(100, 200) });
    const PDFMarkupLayout::Result result = PDFMarkupLayout::compute(area, { }, settings);
    QCOMPARE(result.members.size(), size_t(16));     // 15 spaces of 16 in in 20 ft and the end joist

    PDFDocumentBuilder builder(&sheet.document);
    const PDFObjectReference layout = PDFMarkupLayout::createAnnotation(&builder, sheet.page, result, settings, 0.1, "ft", Qt::darkGreen, 1.0, "Bob", QString());
    QVERIFY(layout.isValid());
    PDFDocument document = Helper::writeAndRead(builder.build());

    const PDFDictionary* dictionary = document.getStorage().getDictionaryFromObject(document.getStorage().getObject(layout));
    QVERIFY(dictionary);
    const PDFMarkupLayout::Info info = PDFMarkupLayout::getInfo(&document.getStorage(), dictionary);
    QVERIFY(info.isValid());
    QCOMPARE(info.type, PDFMarkupLayout::Type::Joists);
    QCOMPARE(info.members, 16);
    QVERIFY(qAbs(info.length - 160.0) < 1e-6);
    QVERIFY(qAbs(info.spacing - 16.0 / 12.0) < 1e-5);
    QCOMPARE(info.unit, QString("ft"));

    // Ink strokes are the members, so other viewers draw them
    PDFAnnotationPtr annotation = PDFAnnotation::parse(&document.getStorage(), layout);
    QVERIFY(annotation);
    QCOMPARE(annotation->getType(), AnnotationType::Ink);
    QCOMPARE(annotation->asMarkupAnnotation()->getSubject(), QString("Joists 16 in O.C."));
    QCOMPARE(annotation->getContents(), QString("16 joists, 160.00 ft"));

    // Members are drawn as straight lines, so the annotation is as large as the area
    const QRectF drawnRectangle = annotation->getRectangle();
    QVERIFY2(QRectF(97, 97, 206, 106).contains(drawnRectangle),
             qPrintable(QString("%1, %2, %3 x %4").arg(drawnRectangle.x()).arg(drawnRectangle.y()).arg(drawnRectangle.width()).arg(drawnRectangle.height())));

    // Markups list: a length with the members as a quantity
    PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
    auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == layout; });
    QVERIFY(it != items.cend());
    QCOMPARE(it->kind, PDFMarkupKind::Length);
    QVERIFY(qAbs(it->length - 160.0) < 1e-6);
    QCOMPARE(it->lengthUnit, QString("ft"));
    QCOMPARE(it->layoutMembers, 16);
    QCOMPARE(PDFMarkupsList::getMarkupKind(&document.getStorage(), layout), PDFMarkupKind::Length);

    const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(items);
    auto row = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.label == "Joists 16 in O.C."; });
    QVERIFY(row != summary.cend());
    QVERIFY(qAbs(row->length - 160.0) < 1e-6);
    auto members = std::find_if(row->propertyTotals.cbegin(), row->propertyTotals.cend(), [](const auto& total) { return total.name == "Members"; });
    QVERIFY(members != row->propertyTotals.cend());
    QCOMPARE(members->total, 16.0);

    // A length takeoff item can be assigned to it (Floor Joists 2x10)
    PDFTakeoffItem item;
    item.id = "joists";
    item.name = "Floor Joists 2x10";
    item.kind = PDFTakeoffItemKind::Length;
    PDFDocumentBuilder assignBuilder(&document);
    QCOMPARE(PDFTakeoffItems::assignItem(&assignBuilder, &document, { layout }, item).size(), size_t(1));
    document = assignBuilder.build();
    items = PDFMarkupsList::collect(&document);
    it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& markup) { return markup.annotation == layout; });
    QCOMPARE(it->getLabel(), QString("Floor Joists 2x10"));
    QCOMPARE(it->layoutMembers, 16);
    QCOMPARE(PDFTakeoffFormulaContext(*it).getVariable("Members").number, 16.0);

    // Grid: tiles
    PDFMarkupLayout::Settings gridSettings;
    gridSettings.type = PDFMarkupLayout::Type::Grid;
    gridSettings.direction = PDFMarkupLayout::Direction::AlongLongestSide;
    gridSettings.spacing = 20.0;    // 2 ft
    gridSettings.spacing2 = 40.0;   // 4 ft
    const PDFMarkupLayout::Result gridResult = PDFMarkupLayout::compute(area, { }, gridSettings);
    QCOMPARE(gridResult.tiles, 25);
    PDFDocumentBuilder gridBuilder(&document);
    const PDFObjectReference grid = PDFMarkupLayout::createAnnotation(&gridBuilder, sheet.page, gridResult, gridSettings, 0.1, "ft", Qt::gray, 0.5, "Bob", "Ceiling Grid");
    document = gridBuilder.build();
    items = PDFMarkupsList::collect(&document);
    it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& markup) { return markup.annotation == grid; });
    QCOMPARE(it->getLabel(), QString("Ceiling Grid"));
    QCOMPARE(it->layoutTiles, 25);
    QCOMPARE(it->layoutMembers, 6 + 6);
    QVERIFY(qAbs(it->length - (6 * 20.0 + 6 * 10.0)) < 1e-6);
}

/// Draw widget with the annotation manager, the tool manager and the controller
struct MarkupLayoutFixture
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
    JoistGridController* controller = nullptr;
    int modificationCount = 0;
    PDFReal realPerPageUnit = 0.0;     ///< Scale of the sheet (feet per point), can be changed
    JoistGridController::ScaleFunction scaleFunction;   ///< Scale by the place, when set

    /// \param initialRealPerPageUnit Scale of the sheet (feet per point)
    explicit MarkupLayoutFixture(PDFDocument initialDocument, PDFReal initialRealPerPageUnit) :
        document(new PDFDocument(std::move(initialDocument))),
        realPerPageUnit(initialRealPerPageUnit)
    {
        widget.resize(800, 800);
        widget.getDrawWidget()->getWidget()->resize(800, 800);
        widget.setAnnotationManager(&annotations);
        widget.setToolManager(&tools);
        widget.getDrawWidgetProxy()->setProgress(&progress);

        controller = new JoistGridController(&widget, [this](PDFInteger pageIndex, const QPointF& point)
        {
            if (scaleFunction)
            {
                return scaleFunction(pageIndex, point);
            }
            JoistGridController::ScaleInfo info;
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

    ~MarkupLayoutFixture()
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

void MarkupLayoutTest::controllerCreatesLayouts()
{
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    MarkupLayoutFixture fixture(std::move(sheet.document), 0.1); // 1 point = 0.1 ft

    QVERIFY(fixture.controller->getJoistsAction()->isEnabled());
    QVERIFY(fixture.controller->getAreaSelection().empty());
    fixture.annotations.setSelectedAnnotations({ sheet.area, sheet.line });
    QCOMPARE(fixture.controller->getAreaSelection(), std::vector<PDFObjectReference>{ sheet.area });

    PDFMarkupLayout::Settings settings;
    settings.spacing = 2.0;     // 2 ft = 20 points
    const PDFMarkupLayout::Result result = fixture.controller->computeLayout(sheet.area, settings);
    QCOMPARE(result.members.size(), size_t(11));

    // One modification, the created layout is selected; the line is no area
    const std::vector<PDFObjectReference> created = fixture.controller->createLayouts({ sheet.area, sheet.line }, settings, "Rafters");
    QCOMPARE(created.size(), size_t(1));
    QCOMPARE(fixture.modificationCount, 1);
    QCOMPARE(fixture.annotations.getSelectedAnnotations(), created);

    const PDFMarkupsListItems items = PDFMarkupsList::collect(fixture.document.data());
    auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == created.front(); });
    QVERIFY(it != items.cend());
    QCOMPARE(it->getLabel(), QString("Rafters"));
    QCOMPARE(it->layoutMembers, 11);
    QVERIFY(qAbs(it->length - 110.0) < 1e-6);
    QCOMPARE(it->color, QColor(Qt::blue));

    // Nothing to do - no modification
    QVERIFY(fixture.controller->createLayouts({ sheet.line }, settings, QString()).empty());
    settings.spacing = 0.0;
    QVERIFY(fixture.controller->createLayouts({ sheet.area }, settings, QString()).empty());
    QCOMPARE(fixture.modificationCount, 1);
}

void MarkupLayoutTest::controllerDialog()
{
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    MarkupLayoutFixture fixture(std::move(sheet.document), 0.1);

    // Nothing selected: a message, no dialog
    QVERIFY(!fixture.runDialog<JoistGridDialog>([&]() { fixture.controller->layoutSelection(PDFMarkupLayout::Type::Joists); }, [](JoistGridDialog* dialog) { dialog->reject(); }));
    QCOMPARE(fixture.modificationCount, 0);

    fixture.annotations.setSelectedAnnotations({ sheet.area });
    QStringList summaries;
    bool isOkEnabledForText = true;
    QVERIFY(fixture.runDialog<JoistGridDialog>([&]() { fixture.controller->layoutSelection(PDFMarkupLayout::Type::Grid); }, [&](JoistGridDialog* dialog)
    {
        QCOMPARE(dialog->getType(), PDFMarkupLayout::Type::Grid);
        QVERIFY(dialog->getSpacing2Edit()->isVisibleTo(dialog));

        // A text, which is not a length, is refused
        dialog->getSpacingEdit()->setText("lots");
        isOkEnabledForText = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled();

        // 2 ft x 4 ft ceiling grid along the long side
        dialog->getSpacingEdit()->setText("24\"");
        dialog->getSpacing2Edit()->setText("4'");
        dialog->getDirectionComboBox()->setCurrentIndex(dialog->getDirectionComboBox()->findData(int(PDFMarkupLayout::Direction::AlongLongestSide)));
        summaries << dialog->findChild<QLabel*>("summaryLabel")->text();
        QCOMPARE(dialog->getSpacing(), 2.0);
        QCOMPARE(dialog->getSpacing2(), 4.0);
        dialog->getSubjectEdit()->setText("Ceiling Grid 2x4");
        dialog->accept();
    }));
    QVERIFY(!isOkEnabledForText);
    QVERIFY2(summaries.front().contains("25 tiles"), qPrintable(summaries.join(" | ")));
    QCOMPARE(fixture.modificationCount, 1);

    const PDFMarkupsListItems items = PDFMarkupsList::collect(fixture.document.data());
    auto it = std::find_if(items.cbegin(), items.cend(), [](const PDFMarkupsListItem& item) { return item.getLabel() == "Ceiling Grid 2x4"; });
    QVERIFY(it != items.cend());
    QCOMPARE(it->layoutTiles, 25);

    // The settings are remembered
    fixture.annotations.setSelectedAnnotations({ sheet.area });
    QString spacing;
    PDFMarkupLayout::Direction direction = PDFMarkupLayout::Direction::Angle;
    QVERIFY(fixture.runDialog<JoistGridDialog>([&]() { fixture.controller->layoutSelection(PDFMarkupLayout::Type::Joists); }, [&](JoistGridDialog* dialog)
    {
        QCOMPARE(dialog->getType(), PDFMarkupLayout::Type::Joists);
        QVERIFY(!dialog->getSpacing2Edit()->isVisibleTo(dialog));
        spacing = dialog->getSpacingEdit()->text();
        direction = dialog->getDirection();
        dialog->reject();
    }));
    QCOMPARE(spacing, QString("24\""));
    QCOMPARE(direction, PDFMarkupLayout::Direction::AlongLongestSide);
    QCOMPARE(fixture.modificationCount, 1);

    // Context menu of a selected area offers the commands
    QMenu menu;
    fixture.controller->addContextMenuItems(&menu);
    QCOMPARE(menu.actions().size(), 2);
    fixture.annotations.setSelectedAnnotations({ sheet.line });
    QMenu emptyMenu;
    fixture.controller->addContextMenuItems(&emptyMenu);
    QVERIFY(emptyMenu.actions().isEmpty());
}

void MarkupLayoutTest::edgeMembersOfSkewedArea()
{
    // A room clicked by hand: the bottom edge is 1 unit out of square. The member at that
    // edge (rim joist) is laid too, the area is only a corner at the exact edge position.
    PDFMarkupLayout::Settings settings;
    settings.spacing = 10.0;
    settings.direction = PDFMarkupLayout::Direction::Angle;
    settings.angle = 0.0;
    PDFMarkupLayout::Result result = PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 1), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) }), { }, settings);
    QCOMPARE(result.members.size(), size_t(6));
    QVERIFY2(result.length > 590.0 && result.length < 600.0 + 1e-6, qPrintable(QString::number(result.length)));
    for (const QLineF& member : result.members)
    {
        QVERIFY(qAbs(member.dy()) < 1e-9);
        QVERIFY(member.y1() > -1e-9 && member.y1() < 50.0 + 1e-9);
    }

    // Both edges out of square
    result = PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 1), QPointF(100, 0), QPointF(100, 50), QPointF(0, 49) }), { }, settings);
    QCOMPARE(result.members.size(), size_t(6));
    QVERIFY2(result.length > 580.0, qPrintable(QString::number(result.length)));

    // The exact rectangle keeps its members on the edges
    result = PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 0), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) }), { }, settings);
    QCOMPARE(result.members.size(), size_t(6));
    QVERIFY(qAbs(result.length - 600.0) < 1e-6);
    QCOMPARE(result.members.front().y1(), 0.0);
    QCOMPARE(result.members.back().y1(), 50.0);

    // Without the members at the edges nothing is added
    settings.membersAtEdges = false;
    result = PDFMarkupLayout::compute(QPolygonF({ QPointF(0, 1), QPointF(100, 0), QPointF(100, 50), QPointF(0, 50) }), { }, settings);
    QCOMPARE(result.members.size(), size_t(4));
}

void MarkupLayoutTest::spacingLargerThanArea()
{
    // Corridor 30 x 400: the grid has no member along the corridor (spacing 40 across 30),
    // the members across it and the tiles are there
    const QPolygonF corridor({ QPointF(0, 0), QPointF(30, 0), QPointF(30, 400), QPointF(0, 400) });
    PDFMarkupLayout::Settings settings;
    settings.type = PDFMarkupLayout::Type::Grid;
    settings.direction = PDFMarkupLayout::Direction::AlongLongestSide;
    settings.spacing = 40.0;
    settings.spacing2 = 20.0;
    settings.membersAtEdges = false;
    PDFMarkupLayout::Result result = PDFMarkupLayout::compute(corridor, { }, settings);
    QVERIFY(result.isValid());
    QVERIFY(result.members.empty());
    QCOMPARE(result.crossMembers.size(), size_t(19));
    QVERIFY(qAbs(result.crossLength - 19 * 30.0) < 1e-6);
    QCOMPARE(result.tiles, 20);
    QCOMPARE(result.fullTiles, 0);

    // No member at all: refused, but not as a too small spacing
    settings.spacing2 = 500.0;
    result = PDFMarkupLayout::compute(corridor, { }, settings);
    QVERIFY(!result.isValid());
    QVERIFY(!result.isTooDense);

    settings.type = PDFMarkupLayout::Type::Joists;
    result = PDFMarkupLayout::compute(corridor, { }, settings);
    QVERIFY(!result.isValid());
    QVERIFY(!result.isTooDense);

    settings.spacing = 0.001;
    result = PDFMarkupLayout::compute(corridor, { }, settings);
    QVERIFY(!result.isValid());
    QVERIFY(result.isTooDense);

    // The dialog says, what is wrong
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    MarkupLayoutFixture fixture(std::move(sheet.document), 0.1);
    fixture.annotations.setSelectedAnnotations({ sheet.area });
    QString tooLarge;
    QString tooSmall;
    bool isOkEnabled = true;
    QVERIFY(fixture.runDialog<JoistGridDialog>([&]() { fixture.controller->layoutSelection(PDFMarkupLayout::Type::Joists); }, [&](JoistGridDialog* dialog)
    {
        dialog->getEdgesCheckBox()->setChecked(false);
        dialog->getSpacingEdit()->setText("30'");
        tooLarge = dialog->findChild<QLabel*>("summaryLabel")->text();
        isOkEnabled = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled();
        dialog->getSpacingEdit()->setText("0.001\"");
        tooSmall = dialog->findChild<QLabel*>("summaryLabel")->text();
        dialog->reject();
    }));
    QVERIFY(!isOkEnabled);
    QVERIFY2(tooLarge.contains("larger than the area"), qPrintable(tooLarge));
    QVERIFY2(tooSmall.contains("too small"), qPrintable(tooSmall));
}

void MarkupLayoutTest::quantitiesFollowDrawnMembers()
{
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    MarkupLayoutFixture fixture(std::move(sheet.document), 0.1); // 1 point = 0.1 ft

    PDFMarkupLayout::Settings settings;
    settings.spacing = 2.0;
    const std::vector<PDFObjectReference> created = fixture.controller->createLayouts({ sheet.area }, settings, "Rafters");
    QCOMPARE(created.size(), size_t(1));
    const PDFObjectReference layout = created.front();

    auto getItem = [&layout](const PDFDocument& document)
    {
        const PDFMarkupsListItems items = PDFMarkupsList::collect(&document);
        auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == layout; });
        return it != items.cend() ? *it : PDFMarkupsListItem();
    };
    QCOMPARE(getItem(*fixture.document).layoutMembers, 11);
    QVERIFY(qAbs(getItem(*fixture.document).length - 110.0) < 1e-6);

    // The layout knows its scale, its area and its settings (written and read back)
    {
        const PDFDocument document = Helper::writeAndRead(*fixture.document);
        const PDFMarkupLayout::Info info = PDFMarkupLayout::getInfo(&document.getStorage(), document.getStorage().getDictionaryFromObject(document.getStorage().getObject(layout)));
        QVERIFY(info.isValid());
        QVERIFY(qAbs(info.scale - 0.1) < 1e-9);
        QCOMPARE(info.area, sheet.area);
        QCOMPARE(info.direction, PDFMarkupLayout::Direction::AcrossLongestSide);
        QVERIFY(info.membersAtEdges);
        QCOMPARE(info.members, 11);
        QVERIFY(qAbs(info.length - 110.0) < 1e-4);
    }

    // Resized by the handles to the double size: the members are twice as long
    {
        PDFDocumentBuilder builder(fixture.document.data());
        QVERIFY(PDFAnnotationManipulator::transformAnnotation(&builder, layout, QTransform::fromScale(2.0, 2.0)));
        const PDFDocument document = builder.build();
        const PDFMarkupsListItem item = getItem(document);
        QCOMPARE(item.layoutMembers, 11);
        QVERIFY2(qAbs(item.length - 220.0) < 1e-6, qPrintable(QString::number(item.length)));
        QVERIFY(qAbs(item.planLength - 220.0) < 1e-6);
    }

    // Moved: nothing changes
    {
        PDFDocumentBuilder builder(fixture.document.data());
        QVERIFY(PDFAnnotationManipulator::transformAnnotation(&builder, layout, QTransform::fromTranslate(30.0, 40.0)));
        const PDFDocument document = builder.build();
        QCOMPARE(getItem(document).layoutMembers, 11);
        QVERIFY(qAbs(getItem(document).length - 110.0) < 1e-6);
    }

    // Members removed by the eraser (a stair opening): the members at x = 100 and 120 are
    // removed, the member at x = 140 is cut into two parts
    {
        PDFDocumentBuilder builder(fixture.document.data());
        QVERIFY(PDFAnnotationManipulator::eraseInk(&builder, layout, QPointF(100.0, 150.0), 60.0));
        const PDFDocument document = builder.build();
        const PDFDictionary* dictionary = document.getStorage().getDictionaryFromObject(document.getStorage().getObject(layout));
        const std::vector<QPolygonF> strokes = PDFMarkupLayout::getStrokes(&document.getStorage(), dictionary);
        QVERIFY(strokes.size() < size_t(11));
        const PDFMarkupsListItem item = getItem(document);
        QCOMPARE(item.layoutMembers, int(strokes.size()));
        QVERIFY2(item.length < 110.0 - 28.0 && item.length > 110.0 - 30.0, qPrintable(QString::number(item.length)));
        const PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(PDFMarkupsList::collect(&document));
        auto row = std::find_if(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& summaryItem) { return summaryItem.label == "Rafters"; });
        QVERIFY(row != summary.cend());
        QVERIFY(qAbs(row->length - item.length) < 1e-9);
    }

    // A layout of an older version (without the scale) keeps the stored quantities
    {
        PDFDocumentBuilder builder(fixture.document.data());
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(PDFMarkupLayout::LAYOUT_KEY);
        factory.beginDictionary();
        factory.beginDictionaryItem("Scale");
        factory << PDFObject();
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();
        builder.mergeTo(layout, factory.takeObject());
        QVERIFY(PDFAnnotationManipulator::transformAnnotation(&builder, layout, QTransform::fromScale(2.0, 2.0)));
        const PDFDocument document = builder.build();
        QCOMPARE(getItem(document).layoutMembers, 11);
        QVERIFY(qAbs(getItem(document).length - 110.0) < 1e-6);
    }
}

void MarkupLayoutTest::scaleChangeUpdatesLayouts()
{
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    MarkupLayoutFixture fixture(std::move(sheet.document), 0.1); // 1 point = 0.1 ft: the area is 20 x 10 ft

    PDFMarkupLayout::Settings settings;
    settings.spacing = 2.0;
    const std::vector<PDFObjectReference> created = fixture.controller->createLayouts({ sheet.area }, settings, "Rafters");
    QCOMPARE(created.size(), size_t(1));
    const PDFObjectReference layout = created.front();
    QVERIFY(fixture.controller->getStaleLayouts().empty());
    QCOMPARE(fixture.controller->updateStaleLayouts(), 0);
    QCOMPARE(fixture.modificationCount, 1);

    auto getItem = [&]()
    {
        const PDFMarkupsListItems items = PDFMarkupsList::collect(fixture.document.data());
        auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == layout; });
        return it != items.cend() ? *it : PDFMarkupsListItem();
    };

    // The sheet was at another scale: 1 point = 0.2 ft, the area is 40 x 20 ft. The rafters
    // 2 ft on center are 21 of 20 ft, not 11 of 10 ft.
    fixture.realPerPageUnit = 0.2;
    QCOMPARE(fixture.controller->getStaleLayouts(), created);
    QCOMPARE(fixture.controller->updateStaleLayouts(), 1);
    QCOMPARE(fixture.modificationCount, 2);
    PDFMarkupsListItem item = getItem();
    QCOMPARE(item.layoutMembers, 21);
    QVERIFY2(qAbs(item.length - 420.0) < 1e-6, qPrintable(QString::number(item.length)));
    QCOMPARE(item.getLabel(), QString("Rafters"));
    QCOMPARE(item.contents, QString("21 joists, 420.00 ft"));
    QCOMPARE(item.color, QColor(Qt::blue));
    QVERIFY(fixture.controller->getStaleLayouts().empty());
    {
        const PDFObjectStorage& storage = fixture.document->getStorage();
        const PDFMarkupLayout::Info info = PDFMarkupLayout::getInfo(&storage, storage.getDictionaryFromObject(storage.getObject(layout)));
        QVERIFY(qAbs(info.scale - 0.2) < 1e-9);
        QVERIFY(qAbs(info.spacing - 2.0) < 1e-9);
        const std::vector<QPolygonF> strokes = PDFMarkupLayout::getStrokes(&storage, storage.getDictionaryFromObject(storage.getObject(layout)));
        QCOMPARE(strokes.size(), size_t(21));
        QVERIFY(qAbs(std::abs(strokes[1].front().x() - strokes[0].front().x()) - 10.0) < 1e-6);
    }

    // An area measurement, which is going to be updated, makes its layouts stale too
    QCOMPARE(fixture.controller->getStaleLayouts({ sheet.area }), created);

    // A layout changed by hand keeps its members, the length follows the scale
    {
        PDFDocumentBuilder builder(fixture.document.data());
        QVERIFY(PDFAnnotationManipulator::eraseInk(&builder, layout, QPointF(100.0, 150.0), 8.0));
        fixture.document.reset(new PDFDocument(builder.build()));
        fixture.apply(PDFModifiedDocument(fixture.document, nullptr));
    }
    item = getItem();
    const int members = item.layoutMembers;
    const PDFReal length = item.length;
    QVERIFY(length < 420.0 - 1.0);
    fixture.realPerPageUnit = 0.4;
    QCOMPARE(fixture.controller->updateStaleLayouts(), 1);
    item = getItem();
    QCOMPARE(item.layoutMembers, members);
    QVERIFY2(qAbs(item.length - 2.0 * length) < 1e-6, qPrintable(QString::number(item.length)));
    QVERIFY(fixture.controller->getStaleLayouts().empty());
}

void MarkupLayoutTest::angleOnRotatedSheet()
{
    // Sheet stored portrait and shown landscape (/Rotate 90)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.setPageRotation(page, PageRotation::Rotate90);
    const PDFObjectReference area = builder.createAnnotationPolygon(page, QPolygonF({ QPointF(100, 100), QPointF(220, 100), QPointF(220, 400), QPointF(100, 400) }),
                                                                    1.0, QColor(), Qt::blue, "Alice", "Room", QString());
    MarkupLayoutFixture fixture(builder.build(), 0.1);

    // The x axis of the page goes down on the screen, so a horizontal line of the screen is vertical on the page
    QVERIFY(qAbs(fixture.controller->getPageAngle(0, 0.0) - 90.0) < 1e-9);
    QVERIFY(qAbs(fixture.controller->getPageAngle(0, 90.0)) < 1e-9);
    QVERIFY(qAbs(fixture.controller->getPageAngle(0, 30.0) - 120.0) < 1e-9);

    // The room is 30 ft wide and 12 ft high on the screen. Members at 0 degrees run left - right:
    // 12 ft / 2 ft + 1 = 7 members of 30 ft
    PDFMarkupLayout::Settings settings;
    settings.direction = PDFMarkupLayout::Direction::Angle;
    settings.angle = 0.0;
    settings.spacing = 2.0;
    const PDFMarkupLayout::Result result = fixture.controller->computeLayout(area, settings);
    QCOMPARE(result.members.size(), size_t(7));
    for (const QLineF& member : result.members)
    {
        QVERIFY2(qAbs(member.dx()) < 1e-6, qPrintable(QString::number(member.dx())));
        QVERIFY(qAbs(std::abs(member.dy()) - 300.0) < 1e-6);
    }

    // The created layout stores the angle of the page
    const std::vector<PDFObjectReference> created = fixture.controller->createLayouts({ area }, settings, QString());
    QCOMPARE(created.size(), size_t(1));
    const PDFObjectStorage& storage = fixture.document->getStorage();
    const PDFMarkupLayout::Info info = PDFMarkupLayout::getInfo(&storage, storage.getDictionaryFromObject(storage.getObject(created.front())));
    QCOMPARE(info.members, 7);
    QVERIFY(qAbs(info.angle - 90.0) < 1e-9);
    QVERIFY(qAbs(info.length - 210.0) < 1e-6);

    // Unrotated sheet: the angle of the screen is the angle of the page
    using Helper = MarkupLayoutTestHelper;
    Helper::Sheet sheet = Helper::createSheet();
    MarkupLayoutFixture plainFixture(std::move(sheet.document), 0.1);
    QVERIFY(qAbs(plainFixture.controller->getPageAngle(0, 0.0)) < 1e-9);
    QVERIFY(qAbs(plainFixture.controller->getPageAngle(0, 30.0) - 30.0) < 1e-9);
}

void MarkupLayoutTest::scaleOfTheArea()
{
    // An area around an enlarged detail: its first point lies in the plan (0.1 ft / point),
    // the center of its bounding box in the detail (0.5 ft / point)
    PDFDocumentBuilder builder;
    const PDFObjectReference page = builder.appendPage(QRectF(0, 0, 612, 792));
    const PDFObjectReference area = builder.createAnnotationPolygon(page, QPolygonF({ QPointF(0, 0), QPointF(150, 0), QPointF(150, 100), QPointF(100, 100), QPointF(100, 20), QPointF(0, 20) }),
                                                                    1.0, QColor(), Qt::blue, "Alice", "Slab", QString());
    const PDFObjectReference measured = builder.createAnnotationPolygon(page, QPolygonF({ QPointF(300, 300), QPointF(500, 300), QPointF(500, 400), QPointF(300, 400) }),
                                                                        1.0, QColor(), Qt::blue, "Alice", "Area", QString());

    // Area measured at 0.6 in = 0.05 ft per point (another program, or a scale changed later)
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Measure");
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Measure");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("RL");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("R");
    factory << QString("1 in = 3.6 ft");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("X");
    factory.beginArray();
    factory.beginDictionary();
    factory.beginDictionaryItem("U");
    factory << QString("in");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("C");
    factory << 0.6;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder.mergeTo(measured, factory.takeObject());

    MarkupLayoutFixture fixture(builder.build(), 0.1);
    fixture.scaleFunction = [](PDFInteger, const QPointF& point)
    {
        JoistGridController::ScaleInfo info;
        info.realPerPageUnit = point.x() < 60.0 ? 0.1 : 0.5;
        info.unitSymbol = "ft";
        info.scaleText = "test";
        return info;
    };

    QVERIFY(qAbs(fixture.controller->getScale(area).realPerPageUnit - 0.1) < 1e-9);

    // Members 2 ft on center are 20 points apart: rows 0, 20, ..., 100
    PDFMarkupLayout::Settings settings;
    settings.direction = PDFMarkupLayout::Direction::Angle;
    settings.angle = 0.0;
    settings.spacing = 2.0;
    const PDFMarkupLayout::Result result = fixture.controller->computeLayout(area, settings);
    std::set<int> rows;
    for (const QLineF& member : result.members)
    {
        rows.insert(qRound(member.y1()));
    }
    QCOMPARE(rows, std::set<int>({ 0, 20, 40, 60, 80, 100 }));

    // The area measurement is laid out at its own scale, in the unit of the measurements
    const JoistGridController::ScaleInfo scale = fixture.controller->getScale(measured);
    QVERIFY2(qAbs(scale.realPerPageUnit - 0.05) < 1e-9, qPrintable(QString::number(scale.realPerPageUnit)));
    QCOMPARE(scale.unitSymbol, QString("ft"));
    QCOMPARE(scale.scaleText, QString("1 in = 3.6 ft"));

    // 200 x 100 points = 10 x 5 ft: joists 1 ft on center across the long side = 11 of 5 ft
    settings = PDFMarkupLayout::Settings();
    settings.spacing = 1.0;
    const std::vector<PDFObjectReference> created = fixture.controller->createLayouts({ measured }, settings, QString());
    QCOMPARE(created.size(), size_t(1));
    const PDFMarkupsListItems items = PDFMarkupsList::collect(fixture.document.data());
    auto it = std::find_if(items.cbegin(), items.cend(), [&](const PDFMarkupsListItem& item) { return item.annotation == created.front(); });
    QVERIFY(it != items.cend());
    QCOMPARE(it->layoutMembers, 11);
    QVERIFY2(qAbs(it->length - 55.0) < 1e-6, qPrintable(QString::number(it->length)));
}

QTEST_MAIN(MarkupLayoutTest)

#include "tst_markuplayouttest.moc"
