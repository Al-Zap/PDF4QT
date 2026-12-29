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


#include "lightingtools.h"
#include "pdfofficeexporter.h"
#include "countlegend.h"
#include "lightingshapetool.h"
#include "submittalpackagedialog.h"
#include "pdfcompiler.h"

#include "pdfcms.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdflongoperation.h"
#include "pdfplanreview.h"
#include "pdfsequence.h"
#include "pdffont.h"
#include "pdfplugin.h"
#include "pdfsecurityhandler.h"
#include "pdfspaces.h"
#include "pdfmarkupslist.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffruns.h"
#include "pdftextlayoutgenerator.h"
#include "pdfutils.h"
#include "pdfwidgettool.h"

#include <QAction>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QUrl>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QInputDialog>
#include <QMessageBox>
#include <QProgressDialog>
#include <QSettings>

namespace pdfplugin
{

LightingTools::LightingTools(QObject* parent) :
    QObject(parent),
    m_widget(nullptr),
    m_dataExchange(nullptr),
    m_document(nullptr),
    m_placeSheetLegendAction(nullptr),
    m_placeSetLegendAction(nullptr),
    m_updateTablesAction(nullptr),
    m_footcandleAction(nullptr),
    m_codeCheckAction(nullptr),
    m_scheduleAction(nullptr),
    m_submittalAction(nullptr),
    m_scheduleCheckAction(nullptr),
    m_planReviewAction(nullptr),
    m_wireRunAction(nullptr),
    m_wireTakeoffAction(nullptr),
    m_spaceAction(nullptr),
    m_renameSpaceAction(nullptr),
    m_placeAction(nullptr),
    m_placeTool(nullptr),
    m_footcandleTool(nullptr),
    m_codeCheckTool(nullptr),
    m_scheduleTool(nullptr),
    m_scheduleCheckTool(nullptr),
    m_wireRunTool(nullptr),
    m_spaceTool(nullptr),
    m_placement(Placement::None),
    m_lastConductors(3),
    m_manualPaperInches(1.0),
    m_manualRealLength(20.0),
    m_manualRealUnit(QStringLiteral("ft"))
{

}

void LightingTools::initialize(pdf::PDFWidget* widget, pdf::IPluginDataExchange* dataExchange)
{
    m_widget = widget;
    m_dataExchange = dataExchange;

    m_placeSheetLegendAction = new QAction(QIcon(":/pdfplugins/fixturecount/legend.svg"), tr("Place Sheet &Legend"), this);
    m_placeSetLegendAction = new QAction(QIcon(":/pdfplugins/fixturecount/legend-set.svg"), tr("Place &Set Legend"), this);
    m_updateTablesAction = new QAction(QIcon(":/pdfplugins/fixturecount/update-legend.svg"), tr("&Update Tables"), this);
    m_footcandleAction = new QAction(QIcon(":/pdfplugins/fixturecount/footcandle.svg"), tr("&Footcandle Grid Stats"), this);
    m_codeCheckAction = new QAction(QIcon(":/pdfplugins/fixturecount/code-check.svg"), tr("Lighting &Code Check"), this);
    m_scheduleAction = new QAction(QIcon(":/pdfplugins/fixturecount/schedule.svg"), tr("Read Fixture &Schedule"), this);
    m_submittalAction = new QAction(QIcon(":/pdfplugins/fixturecount/submittal.svg"), tr("Submittal &Package..."), this);
    m_scheduleCheckAction = new QAction(QIcon(":/pdfplugins/fixturecount/schedule-check.svg"), tr("Check Plan Against Sc&hedule"), this);
    m_planReviewAction = new QAction(QIcon(":/pdfplugins/fixturecount/plan-review.svg"), tr("Plan &Review Checks..."), this);
    m_wireRunAction = new QAction(QIcon(":/pdfplugins/fixturecount/wire-run.svg"), tr("&Wire Run"), this);
    m_wireTakeoffAction = new QAction(QIcon(":/pdfplugins/fixturecount/takeoff.svg"), tr("Wire &Takeoff..."), this);
    m_spaceAction = new QAction(QIcon(":/pdfplugins/fixturecount/space.svg"), tr("S&pace"), this);
    m_renameSpaceAction = new QAction(QIcon(":/pdfplugins/fixturecount/edit-type.svg"), tr("&Rename Space..."), this);
    m_placeAction = new QAction(tr("Place Table"), this);

    m_placeSheetLegendAction->setObjectName("lighting_PlaceSheetLegendAction");
    m_placeSetLegendAction->setObjectName("lighting_PlaceSetLegendAction");
    m_updateTablesAction->setObjectName("lighting_UpdateTablesAction");
    m_footcandleAction->setObjectName("lighting_FootcandleStatsAction");
    m_codeCheckAction->setObjectName("lighting_CodeCheckAction");
    m_scheduleAction->setObjectName("lighting_ReadScheduleAction");
    m_submittalAction->setObjectName("lighting_SubmittalPackageAction");
    m_scheduleCheckAction->setObjectName("lighting_ScheduleCheckAction");
    m_planReviewAction->setObjectName("lighting_PlanReviewAction");
    m_wireRunAction->setObjectName("lighting_WireRunAction");
    m_wireTakeoffAction->setObjectName("lighting_WireTakeoffAction");
    m_spaceAction->setObjectName("lighting_SpaceAction");
    m_renameSpaceAction->setObjectName("lighting_RenameSpaceAction");
    m_placeAction->setObjectName("lighting_PlaceTableAction");

    m_placeSheetLegendAction->setToolTip(tr("Place a legend of the fixture types counted on this sheet: click where its top left corner goes. It updates itself with the count."));
    m_placeSetLegendAction->setToolTip(tr("Place a legend of the fixture types counted on all sheets: click where its top left corner goes. It updates itself with the count."));
    m_updateTablesAction->setToolTip(tr("Rewrite the legends and wire takeoff tables on the sheets with the current count and runs (needed only after markers were deleted as ordinary comments)"));
    m_footcandleAction->setToolTip(tr("Footcandle grid statistics: drag a box or click the corners of an area over the calculation points to get Avg, Max, Min, Avg:Min and Max:Min"));
    m_codeCheckAction->setToolTip(tr("Lighting code check: drag a box around the statistics table of the plan (or over the calculation points of an area) to compare Avg, Max, Min, Avg:Min and Max:Min with the targets of a code and show pass or fail"));
    m_scheduleAction->setToolTip(tr("Read a fixture schedule: drag a box around the schedule on the sheet to export it to Excel or to create the fixture types of the count"));
    m_submittalAction->setToolTip(tr("Submittal package: the cut sheets of the fixture types in one PDF with a cover page, the type stamped on each page, page numbers and bookmarks"));
    m_scheduleCheckAction->setToolTip(tr("Check the plan against the fixture schedule: drag a box around the schedule to list the types on the plan missing from the schedule, scheduled types never placed and quantities, which differ from the count"));
    m_planReviewAction->setToolTip(tr("Plan review checks: sheets referenced on the plans but not in the set, duplicate and skipped pole or circuit tags, and fixture tags without a count marker, each with a link to its place and revision clouds"));
    m_wireRunAction->setToolTip(tr("Wire run: click the points of a conduit run between the fixtures of a circuit, double click or Enter to finish"));
    m_wireTakeoffAction->setToolTip(tr("Wire and conduit takeoff by circuit with the drops per fixture and the waste, export to Excel or place on the sheet"));

    m_spaceAction->setToolTip(tr("Space: drag a box or click the corners of a named area (lot, building, phase). Fixtures, measurements and markups inside of it are counted and totalled per space."));
    m_renameSpaceAction->setToolTip(tr("Rename a space on all sheets"));

    m_footcandleAction->setCheckable(true);
    m_spaceAction->setCheckable(true);
    m_codeCheckAction->setCheckable(true);
    m_scheduleAction->setCheckable(true);
    m_scheduleCheckAction->setCheckable(true);
    m_wireRunAction->setCheckable(true);
    m_placeAction->setCheckable(true);

    pdf::PDFDrawWidgetProxy* proxy = widget->getDrawWidgetProxy();
    m_placeTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Point, m_placeAction, this);
    m_footcandleTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Area, m_footcandleAction, this);
    m_codeCheckTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Area, m_codeCheckAction, this);
    m_scheduleTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Area, m_scheduleAction, this);
    m_scheduleCheckTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Area, m_scheduleCheckAction, this);
    m_wireRunTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Polyline, m_wireRunAction, this);
    m_spaceTool = new LightingShapeTool(proxy, LightingShapeTool::Mode::Area, m_spaceAction, this);
    m_spaceTool->setColor(pdf::PDFSpaces::getDefaultColor(0));
    m_spaceTool->setHelpMessage(tr("Drag a box over the space, or click its corners and double click to finish. Backspace removes the last corner, Esc cancels."));

    m_footcandleTool->setColor(QColor(230, 161, 0));
    m_footcandleTool->setHelpMessage(tr("Drag a box over the calculation points, or click the corners of the area and double click to finish. Backspace removes the last corner, Esc cancels."));
    m_codeCheckTool->setColor(QColor(0, 128, 0));
    m_codeCheckTool->setHelpMessage(tr("Drag a box around the statistics table of the plan (calculation summary), or over the calculation points of an area. Esc cancels."));
    m_scheduleTool->setHelpMessage(tr("Drag a box around the fixture schedule (include its header row)."));
    m_scheduleCheckTool->setColor(QColor(200, 0, 0));
    m_scheduleCheckTool->setHelpMessage(tr("Drag a box around the fixture schedule (include its header row) to check the plan against it. Esc cancels."));
    m_wireRunTool->setHelpMessage(tr("Click the points of the run from fixture to fixture, double click, Enter or right click to finish. Type a length (120') and Enter to place the next point, Tab for an angle, Shift locks to 45 degrees. Backspace removes the last point, Esc cancels."));
    m_wireRunTool->setLengthScaleProvider([this](pdf::PDFInteger pageIndex, const QPointF& point)
    {
        // Typed lengths are in the unit of the scale of the run
        const WireScale scale = WireTakeoff::findScale(m_document, pageIndex, point);
        pdf::PDFLengthEntry::Scale result;
        if (scale.isValid())
        {
            result.unitsPerPagePoint = scale.unitsPerUserSpaceUnit;
            result.unit = scale.unit;
        }
        return result;
    });

    m_footcandleTool->setLabelProvider([this](pdf::PDFInteger pageIndex, const QPolygonF& shape) -> QString
    {
        if (shape.size() < 3)
        {
            return QString();
        }

        auto it = m_pageValues.find(pageIndex);
        if (it == m_pageValues.end())
        {
            const QRectF pageBox = m_document ? m_document->getCatalog()->getPage(pageIndex)->getMediaBox() : QRectF();
            it = m_pageValues.emplace(pageIndex, FootcandleGrid::collectValues(getTextLayout(pageIndex), QPolygonF(pageBox.adjusted(-1e5, -1e5, 1e5, 1e5)))).first;
        }

        FootcandleValues values;
        std::copy_if(it->second.cbegin(), it->second.cend(), std::back_inserter(values), [&shape](const FootcandleValue& value) { return shape.containsPoint(value.position, Qt::OddEvenFill); });
        const FootcandleStatistics statistics = FootcandleStatistics::compute(values, m_footcandleSettings.ignoreZeros);
        if (!statistics.isValid())
        {
            return tr("No values");
        }
        return tr("%1 points, avg %2").arg(statistics.count).arg(statistics.average, 0, 'f', statistics.decimals);
    });

    m_wireRunTool->setLabelProvider([this](pdf::PDFInteger pageIndex, const QPolygonF& shape) -> QString
    {
        WireRun run;
        run.points = shape;
        run.scale = WireTakeoff::findScale(m_document, pageIndex, shape.front());
        if (!run.scale.isValid())
        {
            return QString();
        }
        return QString("%1 %2").arg(run.getPaperLength() * run.scale.unitsPerUserSpaceUnit, 0, 'f', 1).arg(run.scale.unit);
    });

    pdf::PDFToolManager* toolManager = widget->getToolManager();
    toolManager->addTool(m_placeTool);
    toolManager->addTool(m_footcandleTool);
    toolManager->addTool(m_codeCheckTool);
    toolManager->addTool(m_scheduleTool);
    toolManager->addTool(m_scheduleCheckTool);
    toolManager->addTool(m_wireRunTool);
    toolManager->addTool(m_spaceTool);

    connect(m_placeSheetLegendAction, &QAction::triggered, this, &LightingTools::onPlaceSheetLegendTriggered);
    connect(m_placeSetLegendAction, &QAction::triggered, this, &LightingTools::onPlaceSetLegendTriggered);
    connect(m_updateTablesAction, &QAction::triggered, this, &LightingTools::onUpdateTablesTriggered);
    connect(m_wireTakeoffAction, &QAction::triggered, this, &LightingTools::onWireTakeoffTriggered);
    connect(m_submittalAction, &QAction::triggered, this, &LightingTools::onSubmittalPackageTriggered);
    connect(m_planReviewAction, &QAction::triggered, this, &LightingTools::onPlanReviewTriggered);
    connect(m_placeTool, &LightingShapeTool::shapePicked, this, &LightingTools::onPlacePointPicked);
    connect(m_footcandleTool, &LightingShapeTool::shapePicked, this, &LightingTools::onFootcandleAreaPicked);
    connect(m_codeCheckTool, &LightingShapeTool::shapePicked, this, &LightingTools::onCodeCheckAreaPicked);
    connect(m_scheduleTool, &LightingShapeTool::shapePicked, this, &LightingTools::onScheduleAreaPicked);
    connect(m_scheduleCheckTool, &LightingShapeTool::shapePicked, this, &LightingTools::onScheduleCheckAreaPicked);
    connect(m_wireRunTool, &LightingShapeTool::shapePicked, this, &LightingTools::onWireRunPicked);
    connect(m_spaceTool, &LightingShapeTool::shapePicked, this, &LightingTools::onSpacePicked);
    connect(m_renameSpaceAction, &QAction::triggered, this, &LightingTools::onRenameSpaceTriggered);
    connect(m_placeTool, &LightingShapeTool::toolActivityChanged, this, [this](bool active)
    {
        if (!active)
        {
            m_placement = Placement::None;
        }
    });

    loadSettings();
    updateActions();
}

void LightingTools::setDocument(pdf::PDFDocument* document)
{
    m_document = document;
    m_textLayouts.clear();
    m_ownedTextLayouts.reset();
    m_pageValues.clear();
    updateActions();
}

std::vector<QAction*> LightingTools::getActions() const
{
    return { m_placeSheetLegendAction, m_placeSetLegendAction, m_updateTablesAction,
             m_footcandleAction, m_codeCheckAction,
             m_scheduleAction, m_scheduleCheckAction, m_planReviewAction, m_submittalAction,
             m_wireRunAction, m_wireTakeoffAction,
             m_spaceAction, m_renameSpaceAction };
}

void LightingTools::onSpacePicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    if (points.size() < 3 || !canModifyDocument())
    {
        return;
    }

    const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return;
    }

    const pdf::PDFSpaceList spaces = pdf::PDFSpaces::collect(m_document);
    const QStringList names = pdf::PDFSpaces::getSpaceNames(spaces);

    // Default name continues the numbering of the spaces
    QString defaultName = tr("Space %1").arg(names.size() + 1);
    for (int index = int(names.size()) + 1; names.contains(defaultName); ++index)
    {
        defaultName = tr("Space %1").arg(index + 1);
    }

    // Area of the drawn space in the scale of the sheet (computed the same way, as it is listed)
    QString areaText;
    pdf::PDFSpace drawnSpace;
    drawnSpace.pageIndex = pageIndex;
    drawnSpace.polygon = points;
    pdf::PDFSpaces::measureSpace(m_document, drawnSpace);
    if (drawnSpace.hasArea())
    {
        areaText = QString("%1 %2").arg(QLocale().toString(drawnSpace.area, 'f', 0), drawnSpace.areaUnit).trimmed();
    }

    LightingSpaceDialog dialog(names, defaultName, pdf::PDFSpaces::getDefaultColor(int(names.size())), areaText, m_widget);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    // Space of an existing name keeps the color of that space
    QColor color = dialog.getColor();
    for (const pdf::PDFSpace& space : spaces)
    {
        if (space.name == dialog.getName() && space.color.isValid() && color == pdf::PDFSpaces::getDefaultColor(int(names.size())))
        {
            color = space.color;
            break;
        }
    }

    pdf::PDFDocumentModifier modifier(m_document);
    pdf::PDFSpaces::createSpace(modifier.getBuilder(), page->getPageReference(), points, dialog.getName(), color, pdf::PDFAuthorSettings::getAuthorName());
    finishModification(modifier);
    m_spaceTool->setColor(pdf::PDFSpaces::getDefaultColor(int(names.size()) + 1));
    showMessage(tr("Space '%1' created.").arg(dialog.getName()), 4000);
}

void LightingTools::onRenameSpaceTriggered()
{
    if (!m_document)
    {
        return;
    }

    const pdf::PDFSpaceList spaces = pdf::PDFSpaces::collect(m_document);
    const QStringList names = pdf::PDFSpaces::getSpaceNames(spaces);
    if (names.isEmpty())
    {
        QMessageBox::information(m_widget, tr("Rename Space"), tr("The document has no spaces. Draw a space by the Space tool first."));
        return;
    }

    bool ok = false;
    const QString oldName = QInputDialog::getItem(m_widget, tr("Rename Space"), tr("Space:"), names, 0, false, &ok);
    if (!ok || oldName.isEmpty())
    {
        return;
    }

    const QString newName = QInputDialog::getText(m_widget, tr("Rename Space"), tr("New name of '%1' (on all sheets):").arg(oldName), QLineEdit::Normal, oldName, &ok).simplified();
    if (!ok || newName.isEmpty() || newName == oldName || !canModifyDocument())
    {
        return;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    const int count = pdf::PDFSpaces::renameSpaces(modifier.getBuilder(), spaces, oldName, newName);
    if (count > 0)
    {
        finishModification(modifier);
        showMessage(tr("Space '%1' renamed to '%2' (%3 areas).").arg(oldName, newName).arg(count), 4000);
    }
}

int LightingTools::updateTables(pdf::PDFDocumentBuilder* builder, const FixtureTypes& types, const WireTakeoffSettings& takeoffSettings)
{
    // Snapshot of the modified document, the counts and the runs are taken from it
    const pdf::PDFDocument document = builder->build();
    const LightingTableAnnotations tables = LightingTableWriter::scan(&document);

    const bool hasLegends = std::any_of(tables.cbegin(), tables.cend(), [](const LightingTableAnnotation& table) { return table.kind == LightingTableKind::Legend; });
    const bool hasTakeoffs = std::any_of(tables.cbegin(), tables.cend(), [](const LightingTableAnnotation& table) { return table.kind == LightingTableKind::WireTakeoff; });
    if (!hasLegends && !hasTakeoffs)
    {
        return 0;
    }

    const FixtureCountData data = hasLegends ? FixtureCountData::scan(&document) : FixtureCountData();
    const QStringList sheetNames = hasLegends ? FixtureCountReport::getSheetNames(&document) : QStringList();
    const LightingTable takeoffTable = hasTakeoffs ? WireTakeoff::createTable(WireTakeoff::createTotals(WireTakeoff::scan(&document), takeoffSettings), takeoffSettings) : LightingTable();

    int count = 0;
    for (const LightingTableAnnotation& tableAnnotation : tables)
    {
        LightingTable table;
        switch (tableAnnotation.kind)
        {
            case LightingTableKind::Legend:
            {
                const QString sheetName = tableAnnotation.pageIndex < sheetNames.size() ? sheetNames[tableAnnotation.pageIndex] : QString();
                table = CountLegend::createTable(types, data, tableAnnotation.scope, tableAnnotation.pageIndex, sheetName);
                break;
            }

            case LightingTableKind::WireTakeoff:
                table = takeoffTable;
                break;

            default:
                // Footcandle statistics belong to their area, they do not change
                continue;
        }

        if (LightingTableWriter::updateTable(builder, &document, tableAnnotation, table))
        {
            ++count;
        }
    }

    return count;
}

WireTakeoffSettings LightingTools::loadTakeoffSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("LightingTools");

    WireTakeoffSettings takeoffSettings;
    takeoffSettings.dropLength = qBound(0.0, settings.value("dropLength", takeoffSettings.dropLength).toDouble(), 1000.0);
    takeoffSettings.wastePercent = qBound(0.0, settings.value("wastePercent", takeoffSettings.wastePercent).toDouble(), 200.0);
    takeoffSettings.defaultConductors = qBound(1, settings.value("defaultConductors", takeoffSettings.defaultConductors).toInt(), 99);
    takeoffSettings.metric = settings.value("metric", takeoffSettings.metric).toBool();
    return takeoffSettings;
}

void LightingTools::saveTakeoffSettings(const WireTakeoffSettings& takeoffSettings)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("LightingTools");
    settings.setValue("dropLength", takeoffSettings.dropLength);
    settings.setValue("wastePercent", takeoffSettings.wastePercent);
    settings.setValue("defaultConductors", takeoffSettings.defaultConductors);
    settings.setValue("metric", takeoffSettings.metric);
}

QPointF LightingTools::getTablePositionNextToArea(const QPolygonF& area, const QSizeF& tableSize, const QRectF& pageBox, pdf::PageRotation rotation)
{
    // Bounding box of the area in the upright coordinate system of the table
    const QTransform tableToPage = LightingTableWriter::getRotationMatrix(rotation);
    const QTransform pageToTable = tableToPage.inverted();
    const QRectF areaBox = pageToTable.map(area).boundingRect();
    const QRectF uprightPageBox = pageToTable.mapRect(pageBox);
    const pdf::PDFReal gap = 0.5 * LightingTableWriter::getDefaultFontSize(pageBox.size());

    // The y axis points up, so the top of the area is its largest y
    pdf::PDFReal left = areaBox.right() + gap;
    if (left + tableSize.width() > uprightPageBox.right() && areaBox.left() - gap - tableSize.width() >= uprightPageBox.left())
    {
        left = areaBox.left() - gap - tableSize.width();
    }
    left = qBound(uprightPageBox.left(), left, qMax(uprightPageBox.left(), uprightPageBox.right() - tableSize.width()));
    const pdf::PDFReal top = qBound(qMin(uprightPageBox.bottom(), uprightPageBox.top() + tableSize.height()), areaBox.bottom(), uprightPageBox.bottom());

    return tableToPage.map(QPointF(left, top));
}

void LightingTools::onPlaceSheetLegendTriggered()
{
    startPlacement(Placement::SheetLegend);
}

void LightingTools::onPlaceSetLegendTriggered()
{
    startPlacement(Placement::SetLegend);
}

void LightingTools::onUpdateTablesTriggered()
{
    if (!canModifyDocument())
    {
        return;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    const int count = updateTables(modifier.getBuilder(), m_typesProvider ? m_typesProvider() : FixtureTypes(), loadTakeoffSettings());
    if (count == 0)
    {
        showMessage(tr("There is no legend or takeoff table on the sheets."), 5000);
        return;
    }

    finishModification(modifier);
    showMessage(tr("%n table(s) updated.", nullptr, count), 4000);
}

void LightingTools::onWireTakeoffTriggered()
{
    if (!m_document)
    {
        return;
    }

    const WireRuns runs = WireTakeoff::scan(m_document);
    if (runs.empty())
    {
        QMessageBox::information(m_widget, tr("Wire Takeoff"), tr("There are no wire runs on the sheets yet. Use Wire Run to draw the runs of each circuit, "
                                                                 "measured polylines are counted too."));
        return;
    }

    WireTakeoffDialog dialog(runs, loadTakeoffSettings(), m_widget);
    connect(&dialog, &WireTakeoffDialog::exportRequested, this, [this](const LightingTable& table)
    {
        std::vector<QStringList> rows;
        for (const LightingTableRow& row : table.rows)
        {
            rows.push_back(row.cells);
        }
        exportCsv(rows, tr(" - wire takeoff"), tr("Export Wire Takeoff"));
    });

    const int result = dialog.exec();
    const WireTakeoffSettings settings = dialog.getSettings();

    if (result == WireTakeoffDialog::PlaceResult)
    {
        // The takeoff tables on the sheets are updated with the saved settings, so the
        // settings only tried in the dialog (closed without placing) must not change them
        saveTakeoffSettings(settings);
        m_pendingTable = WireTakeoff::createTable(WireTakeoff::createTotals(runs, settings), settings);
        startPlacement(Placement::Takeoff);
    }
}

void LightingTools::startPlacement(Placement placement)
{
    if (!canModifyDocument())
    {
        return;
    }

    pdf::PDFToolManager* toolManager = m_widget->getToolManager();
    toolManager->setActiveTool(m_placeTool);
    m_placement = placement;
    showMessage(tr("Click where the top left corner of the table goes. The table can be moved later like any markup."), 10000);
}

void LightingTools::onPlacePointPicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    const Placement placement = m_placement;
    m_widget->getToolManager()->setActiveTool(nullptr);

    if (placement == Placement::None || points.isEmpty() || !canModifyDocument())
    {
        return;
    }

    const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return;
    }

    LightingTable table;
    LightingTableKind kind = LightingTableKind::Legend;
    LightingLegendScope scope = LightingLegendScope::Sheet;

    switch (placement)
    {
        case Placement::SheetLegend:
        case Placement::SetLegend:
        {
            scope = placement == Placement::SetLegend ? LightingLegendScope::Document : LightingLegendScope::Sheet;
            const FixtureCountData data = FixtureCountData::scan(m_document);
            const QStringList sheetNames = FixtureCountReport::getSheetNames(m_document);
            const QString sheetName = pageIndex < sheetNames.size() ? sheetNames[pageIndex] : QString();
            table = CountLegend::createTable(m_typesProvider ? m_typesProvider() : FixtureTypes(), data, scope, pageIndex, sheetName);
            break;
        }

        case Placement::Takeoff:
            table = m_pendingTable;
            kind = LightingTableKind::WireTakeoff;
            break;

        default:
            Q_ASSERT(false);
            return;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    LightingTableWriter::createTable(modifier.getBuilder(), page->getPageReference(), page->getPageRotation(), points.front(), table, kind, scope,
                                     LightingTableWriter::getDefaultFontSize(page->getRotatedMediaBox().size()));
    finishModification(modifier);

    if (kind == LightingTableKind::Legend)
    {
        showMessage(tr("Legend placed. It is rewritten with each change of the count."), 5000);
    }
}

void LightingTools::onFootcandleAreaPicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    if (!m_document)
    {
        return;
    }

    const FootcandleValues values = FootcandleGrid::collectValues(getTextLayout(pageIndex), points);
    if (values.empty())
    {
        showMessage(tr("No calculation point values were found in the area. The values must be text (exports of AGi32 or Visual are), not a scanned image."), 8000);
        return;
    }

    // Settings and presets changed meanwhile in another tab are not overwritten
    loadSettings();

    FootcandleStatsDialog dialog(values, m_footcandleSettings, m_widget);
    const int result = dialog.exec();
    m_footcandleSettings = dialog.getSettings();
    saveSettings();

    if (result == FootcandleStatsDialog::CodeCheckResult)
    {
        const FootcandleStatistics statistics = dialog.getStatistics();
        const QString label = m_footcandleSettings.label.isEmpty() ? tr("Selected Area") : m_footcandleSettings.label;
        showCodeCheck(pageIndex, points, { LightingCalcArea::fromStatistics(statistics, label, m_footcandleSettings.unit) },
                      tr("Computed from the calculation points in the area (%1 points).").arg(statistics.count));
        return;
    }

    if (result != FootcandleStatsDialog::PlaceResult || !canModifyDocument())
    {
        return;
    }

    const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
    const pdf::PDFReal fontSize = LightingTableWriter::getDefaultFontSize(page->getRotatedMediaBox().size());
    const LightingTable table = FootcandleGrid::createTable(dialog.getStatistics(), m_footcandleSettings.label, m_footcandleSettings.unit);
    const QPointF topLeft = getTablePositionNextToArea(points, LightingTableWriter::getTableSize(table, fontSize), page->getCropBox(), page->getPageRotation());

    pdf::PDFDocumentModifier modifier(m_document);
    LightingTableWriter::createTable(modifier.getBuilder(), page->getPageReference(), page->getPageRotation(), topLeft, table,
                                     LightingTableKind::FootcandleStats, LightingLegendScope::Sheet, fontSize);
    finishModification(modifier);
}

void LightingTools::onCodeCheckAreaPicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    if (!m_document)
    {
        return;
    }

    const pdf::PDFTextLayout& layout = getTextLayout(pageIndex);

    // Statistics table printed on the plan by the lighting software
    const LightingCalcAreas tableAreas = LightingCodeCheck::readSummaryTable(FixtureSchedule::readTable(layout, points));
    if (!tableAreas.empty())
    {
        showCodeCheck(pageIndex, points, tableAreas, tr("Areas read from the statistics table on the sheet: %1. Check the values, they can be corrected in the table.").arg(tableAreas.size()));
        return;
    }

    // Calculation points of an area (plans without a statistics table)
    const FootcandleValues values = FootcandleGrid::collectValues(layout, points);
    const FootcandleStatistics statistics = FootcandleStatistics::compute(values, m_footcandleSettings.ignoreZeros);
    if (statistics.isValid())
    {
        const QString label = m_footcandleSettings.label.isEmpty() ? tr("Selected Area") : m_footcandleSettings.label;
        const QString source = m_footcandleSettings.ignoreZeros ? tr("No statistics table in the box. Computed from the calculation points in the area (%1 points, points with 0.0 left out).").arg(statistics.count)
                                                                : tr("No statistics table in the box. Computed from the calculation points in the area (%1 points, points with 0.0 included: draw the area along the paved surface).").arg(statistics.count);
        showCodeCheck(pageIndex, points, { LightingCalcArea::fromStatistics(statistics, label, m_footcandleSettings.unit) }, source);
        return;
    }

    showCodeCheck(pageIndex, points, { }, tr("No statistics table or calculation points were found in the box (a scanned table is not text). Add an area and type its values."));
}

void LightingTools::showCodeCheck(pdf::PDFInteger pageIndex, const QPolygonF& points, const LightingCalcAreas& areas, const QString& sourceText)
{
    // Settings and presets changed meanwhile in another tab are not overwritten
    loadSettings();

    LightingCodeCheckDialog dialog(areas, m_codeCriteria, m_codePresets, m_widget);
    dialog.setSourceText(sourceText);
    const int result = dialog.exec();
    m_codeCriteria = dialog.getCriteria();
    m_codePresets = dialog.getUserPresets();
    saveSettings();

    if (result != LightingCodeCheckDialog::PlaceResult || !canModifyDocument())
    {
        return;
    }

    const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
    const pdf::PDFReal fontSize = LightingTableWriter::getDefaultFontSize(page->getRotatedMediaBox().size());
    const LightingTable table = LightingCodeCheck::createTable(dialog.getAreas(), m_codeCriteria);
    const QPointF topLeft = getTablePositionNextToArea(points, LightingTableWriter::getTableSize(table, fontSize), page->getCropBox(), page->getPageRotation());

    pdf::PDFDocumentModifier modifier(m_document);
    LightingTableWriter::createTable(modifier.getBuilder(), page->getPageReference(), page->getPageRotation(), topLeft, table,
                                     LightingTableKind::CodeCheck, LightingLegendScope::Sheet, fontSize);
    finishModification(modifier);
}

void LightingTools::onScheduleAreaPicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    if (!m_document)
    {
        return;
    }

    const FixtureScheduleTable table = FixtureSchedule::readTable(getTextLayout(pageIndex), points);
    if (table.empty())
    {
        showMessage(tr("No text was found in the box. The schedule must be text, not a scanned image."), 8000);
        return;
    }

    FixtureScheduleDialog dialog(table, m_widget);
    connect(&dialog, &FixtureScheduleDialog::exportRequested, this, [this, &dialog](const FixtureScheduleTable& exportedTable)
    {
        // Rows above the header (title of the schedule) and the header are bold
        exportCsv(exportedTable, tr(" - fixture schedule"), tr("Export Fixture Schedule"), dialog.getHeaderRow() + 1);
    });

    const int result = dialog.exec();
    if (result == FixtureScheduleDialog::CheckPlanResult)
    {
        m_widget->getToolManager()->setActiveTool(nullptr);
        showScheduleCheck(pageIndex, points, table, &dialog);
        return;
    }

    if (result == FixtureScheduleDialog::CreateTypesResult)
    {
        const FixtureTypes existingTypes = m_typesProvider ? m_typesProvider() : FixtureTypes();
        const FixtureTypes types = FixtureSchedule::createTypes(dialog.getTable(), dialog.getHeaderRow(), dialog.getTypeColumn(), dialog.getDescriptionColumn(), existingTypes);
        if (types.empty())
        {
            showMessage(tr("All fixture types of the schedule already exist."), 5000);
        }
        else
        {
            Q_EMIT typesImported(types);
            showMessage(tr("%n fixture type(s) created from the schedule.", nullptr, int(types.size())), 5000);
        }
    }
    else if (dialog.result() == FixtureScheduleDialog::SubmittalPackageResult)
    {
        const FixtureTypes types = FixtureSchedule::createTypes(dialog.getTable(), dialog.getHeaderRow(), dialog.getTypeColumn(), dialog.getDescriptionColumn(), FixtureTypes());
        m_widget->getToolManager()->setActiveTool(nullptr);
        showSubmittalPackage(SubmittalPackageDialog::createItems(types));
        return;
    }

    m_widget->getToolManager()->setActiveTool(nullptr);
}

void LightingTools::onSubmittalPackageTriggered()
{
    showSubmittalPackage(SubmittalPackageDialog::createItems(m_typesProvider ? m_typesProvider() : FixtureTypes()));
}

void LightingTools::showSubmittalPackage(const pdf::PDFSubmittalItems& items)
{
    const QString originalFileName = m_dataExchange ? m_dataExchange->getOriginalFileName() : QString();
    const QString directory = originalFileName.isEmpty() ? QString() : QFileInfo(originalFileName).absolutePath();

    SubmittalPackageDialog dialog(items, directory, m_widget);
    if (m_document)
    {
        const QString title = m_document->getInfo()->title.simplified();
        dialog.setProjectName(!title.isEmpty() ? title : QFileInfo(originalFileName).completeBaseName());
    }
    dialog.setOpenFunction([this](const QString& fileName)
    {
        if (m_dataExchange && m_dataExchange->openDocumentFromPlugin(fileName))
        {
            return;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(fileName));
    });
    dialog.setOutputFileCheck([this](const QString& fileName, QWidget* parent) { return !m_dataExchange || m_dataExchange->checkOutputFileOfPlugin(fileName, true, parent); });
    dialog.exec();
}

void LightingTools::onScheduleCheckAreaPicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    m_widget->getToolManager()->setActiveTool(nullptr);
    if (!m_document)
    {
        return;
    }

    const FixtureScheduleTable table = FixtureSchedule::readTable(getTextLayout(pageIndex), points);
    if (table.empty())
    {
        showMessage(tr("No text was found in the box. The schedule must be text, not a scanned image."), 8000);
        return;
    }

    showScheduleCheck(pageIndex, points, table, nullptr);
}

void LightingTools::showScheduleCheck(pdf::PDFInteger pageIndex, const QPolygonF& points, const FixtureScheduleTable& table, const FixtureScheduleDialog* scheduleDialog)
{
    std::map<pdf::PDFInteger, FixtureTag::Tags> pageTags;
    if (!collectPageTags(pageTags))
    {
        return;
    }

    // The schedule itself lists all the types, its tags are not the plan
    pageTags[pageIndex] = FixtureScheduleCheck::removeTagsInArea(pageTags[pageIndex], points);

    FixtureScheduleCheckDialog dialog(table, FixtureCountData::scan(m_document), pageTags, FixtureCountReport::getSheetNames(m_document), m_widget);
    if (scheduleDialog)
    {
        dialog.setColumns(scheduleDialog->getHeaderRow(), scheduleDialog->getTypeColumn(), scheduleDialog->getDescriptionColumn(), scheduleDialog->isJoinWrappedRows());
    }

    connect(&dialog, &FixtureScheduleCheckDialog::exportRequested, this, [this](const std::vector<QStringList>& rows)
    {
        exportCsv(rows, tr(" - schedule check"), tr("Export Schedule Check"));
    });
    connect(&dialog, &FixtureScheduleCheckDialog::sheetRequested, this, [this](pdf::PDFInteger sheetIndex)
    {
        m_widget->getDrawWidgetProxy()->goToPage(sheetIndex);
    });
    dialog.exec();
}

void LightingTools::onPlanReviewTriggered()
{
    if (!m_document)
    {
        return;
    }

    // Settings and presets changed meanwhile in another tab are not overwritten
    loadSettings();

    PlanReviewDialog dialog(m_planReviewSettings, FixtureCountReport::getSheetNames(m_document), m_widget);
    dialog.setRunFunction([this](const PlanReviewSettings& settings) { return runPlanReview(settings); });
    dialog.setCloudCount(pdf::PDFPlanReview::getCloudCount(m_document));

    connect(&dialog, &PlanReviewDialog::locationRequested, this, [this](pdf::PDFInteger pageIndex, QRectF rectangle)
    {
        // Place of the problem with some of its surroundings
        const qreal margin = qMax<qreal>(72.0, 2.0 * qMax(rectangle.width(), rectangle.height()));
        m_widget->getDrawWidgetProxy()->zoomToPageRectangle(pageIndex, rectangle.normalized().adjusted(-margin, -margin, margin, margin));
    });
    connect(&dialog, &PlanReviewDialog::cloudsRequested, this, [this, &dialog]()
    {
        const pdf::PDFPlanReviewIssues issues = dialog.getCheckedIssues();
        if (issues.empty() || !canModifyDocument())
        {
            return;
        }

        pdf::PDFDocumentModifier modifier(m_document);
        const int count = pdf::PDFPlanReview::createClouds(modifier.getBuilder(), m_document, issues, pdf::PDFAuthorSettings::getAuthorName());
        if (count > 0)
        {
            finishModification(modifier);
        }
        dialog.setCloudCount(pdf::PDFPlanReview::getCloudCount(m_document));
        showMessage(count > 0 ? tr("%n revision cloud(s) added.", nullptr, count) : tr("The problems already have their clouds."), 5000);
    });
    connect(&dialog, &PlanReviewDialog::removeCloudsRequested, this, [this, &dialog]()
    {
        if (!canModifyDocument())
        {
            return;
        }

        pdf::PDFDocumentModifier modifier(m_document);
        const int count = pdf::PDFPlanReview::removeClouds(modifier.getBuilder(), m_document);
        if (count > 0)
        {
            finishModification(modifier);
        }
        dialog.setCloudCount(pdf::PDFPlanReview::getCloudCount(m_document));
        showMessage(tr("%n revision cloud(s) removed.", nullptr, count), 5000);
    });
    connect(&dialog, &PlanReviewDialog::exportRequested, this, [this](const std::vector<QStringList>& rows)
    {
        exportCsv(rows, tr(" - plan review"), tr("Export Plan Review"));
    });

    dialog.runChecks();
    dialog.exec();

    m_planReviewSettings = dialog.getSettings();
    saveSettings();
}

std::optional<PlanReviewResult> LightingTools::runPlanReview(const PlanReviewSettings& settings)
{
    PlanReviewResult result;
    pdf::PDFPlanReviewIssues& issues = result.issues;
    if (!m_document)
    {
        return result;
    }

    if (settings.numberedTags)
    {
        const pdf::PDFPlanReviewIssues tagIssues = pdf::PDFPlanReview::checkSequenceTags(m_document, pdf::PDFSequenceLibrary::load(), settings.duplicates, settings.skipped);
        issues.insert(issues.end(), tagIssues.cbegin(), tagIssues.cend());
    }

    const bool textTags = settings.textTags && !settings.getPrefixes().isEmpty();
    if (!settings.missingSheets && !textTags && !settings.countTags)
    {
        return result;
    }

    // Text of all pages - the same text layouts, which Find uses
    const pdf::PDFTextLayoutStorage* storage = pdf::PDFLongOperation::getTextLayouts(m_widget->getDrawWidgetProxy(), m_widget, m_ownedTextLayouts);
    if (!storage)
    {
        return std::nullopt;
    }

    if (settings.missingSheets)
    {
        const pdf::PDFSheetLinks::Sheets sheets = pdf::PDFSheetLinks::findSheets(m_document, *storage);
        const QStringList setNumbers = pdf::PDFPlanReview::getSetSheetNumbers(sheets, FixtureCountReport::getSheetNames(m_document));
        if (setNumbers.isEmpty())
        {
            // Without the numbers of the sheets every reference would be reported
            result.notes << tr("Sheet references were not checked: no sheet numbers were found on the pages (title blocks drawn as lines). Name the sheets by Pages > Name Sheets first.");
        }
        else
        {
            const pdf::PDFPlanReviewIssues sheetIssues = pdf::PDFPlanReview::findMissingSheets(*storage, setNumbers);
            issues.insert(issues.end(), sheetIssues.cbegin(), sheetIssues.cend());
        }
    }

    if (textTags)
    {
        const pdf::PDFPlanReviewTextTags tags = pdf::PDFPlanReview::findTextTags(*storage, settings.getPrefixes());
        const pdf::PDFPlanReviewIssues tagIssues = pdf::PDFPlanReview::checkTextTags(tags, settings.perSheet, settings.duplicates, settings.skipped);
        issues.insert(issues.end(), tagIssues.cbegin(), tagIssues.cend());
    }

    if (settings.countTags)
    {
        const FixtureCountData data = FixtureCountData::scan(m_document);

        // Types of the count: types with markers and the types defined by the user
        QStringList typeNames;
        for (const FixtureType& type : data.getTypes())
        {
            typeNames << type.name;
        }
        if (m_typesProvider)
        {
            for (const FixtureType& type : m_typesProvider())
            {
                typeNames << type.name;
            }
        }
        typeNames.removeDuplicates();

        std::map<pdf::PDFInteger, FixtureTag::Tags> pageTags;
        for (size_t i = 0; i < storage->getCount(); ++i)
        {
            pageTags[pdf::PDFInteger(i)] = FixtureTag::getTags(storage->getTextLayout(pdf::PDFInteger(i)));
        }

        const pdf::PDFPlanReviewIssues countIssues = FixturePlanReview::findCountIssues(data, typeNames, pageTags);
        issues.insert(issues.end(), countIssues.cbegin(), countIssues.cend());
    }

    return result;
}

bool LightingTools::collectPageTags(std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags)
{
    const size_t pageCount = m_document->getCatalog()->getPageCount();
    pdf::PDFAsynchronousTextLayoutCompiler* compiler = m_widget->getDrawWidgetProxy()->getTextLayoutCompiler();
    const bool useCompiler = compiler && compiler->isTextLayoutReady();

    QProgressDialog progress(tr("Reading the tags of the sheets..."), tr("Cancel"), 0, int(pageCount), m_widget);
    progress.setWindowTitle(tr("Check Plan Against Schedule"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(500);

    for (size_t i = 0; i < pageCount; ++i)
    {
        progress.setValue(int(i));
        if (progress.wasCanceled())
        {
            return false;
        }

        const pdf::PDFInteger pageIndex = pdf::PDFInteger(i);
        auto it = m_textLayouts.find(pageIndex);
        if (it != m_textLayouts.end())
        {
            pageTags[pageIndex] = FixtureTag::getTags(it->second);
        }
        else if (useCompiler)
        {
            pageTags[pageIndex] = FixtureTag::getTags(compiler->getTextLayout(pageIndex));
        }
        else
        {
            // Layouts of the other sheets are not kept, only their tags
            pdf::PDFTextLayout layout;
            const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
            if (page)
            {
                pdf::PDFDrawWidgetProxy* proxy = m_widget->getDrawWidgetProxy();
                pdf::PDFFontCacheShrinkGuard guard(proxy->getFontCache(), this);
                pdf::PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
                pdf::PDFTextLayoutGenerator generator(proxy->getFeatures(), page, m_document, proxy->getFontCache(), proxy->getIccProfileCache(), cms.data(),
                                                      proxy->getOptionalContentActivity(), QTransform(), proxy->getMeshQualitySettings());
                generator.processContents();
                layout = generator.createTextLayout();
            }
            pageTags[pageIndex] = FixtureTag::getTags(layout);
        }
    }

    progress.setValue(int(pageCount));
    return true;
}

void LightingTools::onWireRunPicked(pdf::PDFInteger pageIndex, QPolygonF points)
{
    if (!canModifyDocument())
    {
        return;
    }

    const pdf::PDFPage* page = m_document->getCatalog()->getPage(pageIndex);
    if (!page)
    {
        return;
    }

    WireRun run;
    run.points = points;

    // Fixtures touched by the run are its drops
    const pdf::PDFMarkupsListItems markups = pdf::PDFMarkupsList::collect(m_document);
    const int touchedFixtures = int(pdf::PDFTakeoffRuns::findTouchedFixtures(markups, pageIndex, points).size());

    // Settings and presets changed meanwhile in another tab are not overwritten
    loadSettings();

    const WireScale drawingScale = WireTakeoff::findScale(m_document, pageIndex, points.front());
    WireRunDialog dialog(getCircuits(), m_lastCircuit, m_lastConductors, run.getPaperLength(), drawingScale, page->getUserUnit(), m_widget);
    dialog.setManualScale(m_manualPaperInches, m_manualRealLength, m_manualRealUnit);
    dialog.setTouchedFixtures(touchedFixtures);
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    m_lastCircuit = dialog.getCircuit();
    m_lastConductors = dialog.getConductors();
    if (!drawingScale.isValid())
    {
        m_manualPaperInches = dialog.getPaperInches();
        m_manualRealLength = dialog.getRealLength();
        m_manualRealUnit = dialog.getRealUnit();
    }
    saveSettings();

    pdf::PDFDocumentModifier modifier(m_document);
    const pdf::PDFObjectReference runAnnotation = WireTakeoff::createRun(modifier.getBuilder(), page->getPageReference(), points, dialog.getCircuit(), dialog.getFixtures(), dialog.getConductors(), dialog.getScale());
    assignRunItem(modifier.getBuilder(), runAnnotation, dialog.getCircuit(), dialog.getConductors(), dialog.getFixtures() - touchedFixtures);
    updateTables(modifier.getBuilder(), m_typesProvider ? m_typesProvider() : FixtureTypes(), loadTakeoffSettings());
    finishModification(modifier);
}

void LightingTools::assignRunItem(pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference annotation, const QString& circuit, int conductors, int extraDrops)
{
    // The run belongs to the run item of the takeoff (the first run item of the
    // library of the user, otherwise the default one with the drop length and the
    // waste of the takeoff settings), so it is priced and counted with the other runs
    const pdf::PDFTakeoffItemLibrary library = pdf::PDFTakeoffItemLibrary::load();
    pdf::PDFTakeoffItem item;
    if (const pdf::PDFTakeoffItem* libraryItem = pdf::PDFTakeoffRuns::findRunItem(library))
    {
        item = *libraryItem;
    }
    else
    {
        item = pdf::PDFTakeoffRuns::getDefaultRunItem();
        const WireTakeoffSettings settings = loadTakeoffSettings();
        for (pdf::PDFTakeoffProperty& property : item.properties)
        {
            if (property.name == pdf::PDFTakeoffRuns::getPropertyName(pdf::PDFTakeoffRuns::Property::DropLength))
            {
                property.value = QString::number(settings.dropLength, 'g', 6);
            }
            else if (property.name == pdf::PDFTakeoffRuns::getPropertyName(pdf::PDFTakeoffRuns::Property::WastePercent))
            {
                property.value = QString::number(settings.wastePercent, 'g', 6);
            }
            else if (property.name == pdf::PDFTakeoffRuns::getPropertyName(pdf::PDFTakeoffRuns::Property::Conductors))
            {
                property.value = QString::number(settings.defaultConductors);
            }
        }
    }

    // The run keeps the color of its circuit
    pdf::PDFDocument document = builder->build();
    if (pdf::PDFTakeoffItems::assignItem(builder, &document, { annotation }, item, false).empty())
    {
        return;
    }

    pdf::PDFTakeoffPropertyList inputs = { { pdf::PDFTakeoffRuns::getPropertyName(pdf::PDFTakeoffRuns::Property::Circuit), circuit, QString() } };
    if (conductors > 0)
    {
        inputs.push_back({ pdf::PDFTakeoffRuns::getPropertyName(pdf::PDFTakeoffRuns::Property::Conductors), QString::number(conductors), QString() });
    }
    document = builder->build();
    pdf::PDFTakeoffItems::setInputs(builder, &document, { annotation }, inputs);

    // Fixtures entered by the user above the markers touched by the run are extra drops
    // (fewer fixtures take drops away). The difference to the touched markers is stored,
    // not to the detected drops: a marker fed already by another run of the circuit is
    // not a drop of this run, and it must not come back as an extra drop.
    if (extraDrops != 0)
    {
        document = builder->build();
        pdf::PDFTakeoffItems::setInputs(builder, &document, { annotation }, { { pdf::PDFTakeoffRuns::getPropertyName(pdf::PDFTakeoffRuns::Property::ExtraDrops), QString::number(extraDrops), QString() } });
    }
}

const pdf::PDFTextLayout& LightingTools::getTextLayout(pdf::PDFInteger pageIndex)
{
    auto it = m_textLayouts.find(pageIndex);
    if (it != m_textLayouts.end())
    {
        return it->second;
    }

    pdf::PDFTextLayout layout;
    const pdf::PDFPage* page = m_document ? m_document->getCatalog()->getPage(pageIndex) : nullptr;
    if (page)
    {
        pdf::PDFDrawWidgetProxy* proxy = m_widget->getDrawWidgetProxy();
        pdf::PDFFontCacheShrinkGuard guard(proxy->getFontCache(), this);
        pdf::PDFCMSPointer cms = proxy->getCMSManager()->getCurrentCMS();
        pdf::PDFTextLayoutGenerator generator(proxy->getFeatures(), page, m_document, proxy->getFontCache(), proxy->getIccProfileCache(), cms.data(),
                                              proxy->getOptionalContentActivity(), QTransform(), proxy->getMeshQualitySettings());
        generator.processContents();
        layout = generator.createTextLayout();
    }

    return m_textLayouts.emplace(pageIndex, std::move(layout)).first->second;
}

bool LightingTools::canModifyDocument() const
{
    if (!m_document)
    {
        return false;
    }

    if (!m_document->getStorage().getSecurityHandler()->isAllowed(pdf::PDFSecurityHandler::Permission::ModifyInteractiveItems))
    {
        QMessageBox::information(m_widget, tr("Lighting"), tr("The document does not allow adding annotations."));
        return false;
    }

    return true;
}

void LightingTools::finishModification(pdf::PDFDocumentModifier& modifier)
{
    modifier.markAnnotationsChanged();
    if (modifier.finalize())
    {
        Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

void LightingTools::exportCsv(const std::vector<QStringList>& rows, const QString& suffix, const QString& title, int headerRows)
{
    QString fileName = m_dataExchange ? m_dataExchange->getOriginalFileName() : QString();
    QString defaultFileName;
    if (!fileName.isEmpty())
    {
        QFileInfo fileInfo(fileName);
        defaultFileName = fileInfo.absoluteDir().filePath(fileInfo.completeBaseName() + suffix + ".xlsx");
    }

    // Excel workbook (numbers are numbers, the header is bold and frozen) or CSV
    const QString excelFilter = tr("Excel Workbook (*.xlsx)");
    const QString csvFilter = tr("CSV files (*.csv)");
    QString selectedFilter = excelFilter;
    fileName = QFileDialog::getSaveFileName(m_widget, title, defaultFileName, excelFilter + ";;" + csvFilter, &selectedFilter);
    if (fileName.isEmpty())
    {
        return;
    }

    const bool isCsv = fileName.endsWith(".csv", Qt::CaseInsensitive) || (selectedFilter == csvFilter && !fileName.endsWith(".xlsx", Qt::CaseInsensitive));
    if (!isCsv)
    {
        if (!fileName.endsWith(".xlsx", Qt::CaseInsensitive))
        {
            fileName += ".xlsx";
        }

        if (headerRows < 0)
        {
            headerRows = pdf::PDFTableExport::guessHeaderRows(rows);
        }

        QString sheetName = suffix;
        sheetName.remove(QChar('-'));
        QString errorMessage;
        if (!pdf::PDFTableExport::writeXlsx(fileName, rows, sheetName.trimmed(), headerRows, &errorMessage))
        {
            QMessageBox::critical(m_widget, tr("Error"), errorMessage);
            return;
        }

        showMessage(tr("Exported to %1").arg(QFileInfo(fileName).fileName()), 5000);
        return;
    }

    if (!fileName.endsWith(".csv", Qt::CaseInsensitive))
    {
        fileName += ".csv";
    }

    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        QMessageBox::critical(m_widget, tr("Error"), tr("Cannot write file '%1': %2").arg(fileName, file.errorString()));
        return;
    }

    // Byte order mark, so Excel recognizes the UTF-8 encoding; the separator of the
    // locale, so Excel in the locales with the decimal comma splits the columns
    file.write("\xEF\xBB\xBF");
    file.write(FixtureCountReport::createCsv(rows, pdf::PDFSysUtils::getSystemListSeparator()).toUtf8());
    file.close();

    showMessage(tr("Exported to %1").arg(QFileInfo(fileName).fileName()), 5000);
}

void LightingTools::showMessage(const QString& text, int timeout)
{
    Q_EMIT m_placeTool->messageDisplayRequest(text, timeout);
}

QStringList LightingTools::getCircuits() const
{
    QStringList circuits;
    for (const WireRun& run : WireTakeoff::scan(m_document))
    {
        if (!run.circuit.isEmpty() && !circuits.contains(run.circuit))
        {
            circuits << run.circuit;
        }
    }
    return circuits;
}

void LightingTools::updateActions()
{
    if (!m_placeSheetLegendAction)
    {
        return;
    }

    const bool hasDocument = m_document != nullptr;
    for (QAction* action : getActions())
    {
        // The submittal package does not need the document
        action->setEnabled(hasDocument || action == m_submittalAction);
    }
}

void LightingTools::loadSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("LightingTools");
    m_footcandleSettings.ignoreZeros = settings.value("ignoreZeros", false).toBool();
    m_footcandleSettings.unit = settings.value("illuminanceUnit", QStringLiteral("fc")).toString();
    m_lastCircuit = settings.value("lastCircuit", QStringLiteral("1")).toString();
    m_lastConductors = qBound(1, settings.value("lastConductors", 3).toInt(), 99);
    m_manualPaperInches = qBound(0.001, settings.value("manualPaperInches", 1.0).toDouble(), 1000.0);
    m_manualRealLength = qBound(0.001, settings.value("manualRealLength", 20.0).toDouble(), 1000000.0);
    m_manualRealUnit = settings.value("manualRealUnit", QStringLiteral("ft")).toString();

    const QJsonDocument planReviewDocument = QJsonDocument::fromJson(settings.value("planReview").toByteArray());
    m_planReviewSettings = planReviewDocument.isObject() ? PlanReviewSettings::fromJson(planReviewDocument.object()) : PlanReviewSettings();

    const QJsonDocument criteriaDocument = QJsonDocument::fromJson(settings.value("codeCheckCriteria").toByteArray());
    m_codeCriteria = criteriaDocument.isObject() ? LightingCriteria::fromJson(criteriaDocument.object()) : LightingCodeCheck::getPresets().front();
    const QJsonDocument presetsDocument = QJsonDocument::fromJson(settings.value("codeCheckPresets").toByteArray());
    m_codePresets = presetsDocument.isArray() ? LightingCodeCheck::fromJson(presetsDocument.array()) : LightingCriteriaList();
}

void LightingTools::saveSettings() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("LightingTools");
    settings.setValue("ignoreZeros", m_footcandleSettings.ignoreZeros);
    settings.setValue("illuminanceUnit", m_footcandleSettings.unit);
    settings.setValue("lastCircuit", m_lastCircuit);
    settings.setValue("lastConductors", m_lastConductors);
    settings.setValue("manualPaperInches", m_manualPaperInches);
    settings.setValue("manualRealLength", m_manualRealLength);
    settings.setValue("manualRealUnit", m_manualRealUnit);
    settings.setValue("planReview", QJsonDocument(m_planReviewSettings.toJson()).toJson(QJsonDocument::Compact));
    settings.setValue("codeCheckCriteria", QJsonDocument(m_codeCriteria.toJson()).toJson(QJsonDocument::Compact));
    settings.setValue("codeCheckPresets", QJsonDocument(LightingCodeCheck::toJson(m_codePresets)).toJson(QJsonDocument::Compact));
}

}   // namespace pdfplugin
