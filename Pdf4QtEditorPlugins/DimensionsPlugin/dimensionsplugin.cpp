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

#include "dimensionsplugin.h"
#include "autoscaledialog.h"
#include "scaledialog.h"
#include "scalepresetsdialog.h"
#include "settingsdialog.h"

#include "pdfagenttools.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdflongoperation.h"
#include "pdfmarkupslist.h"
#include "pdfsheetscale.h"
#include "pdfmeasure.h"
#include "pdftakeoffitems.h"
#include "pdfutils.h"
#include "pdfwidgetutils.h"

#include <QCursor>
#include <QKeySequence>
#include <QMainWindow>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QFile>
#include <QRegularExpression>
#include <QFileInfo>
#include <QDir>
#include <QFileDialog>
#include <QFontMetricsF>
#include <QInputDialog>
#include <QJsonArray>
#include <QPointer>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTextStream>

#include <cmath>

namespace pdfplugin
{

namespace dimensionsplugin
{

/// Escapes the field so it can be written to a csv file
QString escapeCsvField(const QString& fieldText)
{
    // Spreadsheets evaluate a field starting with these characters as a formula.
    // Contents and subjects come from the document, so they are made a plain text.
    QString text = fieldText;
    // A negative number (an angle) stays a number
    bool isNumber = false;
    text.toDouble(&isNumber);
    const bool isNegativeNumber = isNumber && text.startsWith(QChar('-'));
    if (!text.isEmpty() && !isNegativeNumber && QStringLiteral("=+-@\t\r").contains(text.front()))
    {
        text.prepend(QChar('\''));
    }

    if (text.contains(QChar(',')) || text.contains(QChar(';')) || text.contains(QChar('\t')) || text.contains(QChar('"')) || text.contains(QChar('\n')) || text.contains(QChar('\r')))
    {
        QString escapedText = text;
        escapedText.replace(QChar('"'), QString("\"\""));
        return QString("\"%1\"").arg(escapedText);
    }

    return text;
}

}   // namespace dimensionsplugin

using namespace dimensionsplugin;

DimensionsPlugin::DimensionsPlugin() :
    pdf::PDFPlugin(nullptr),
    m_dimensionTools(),
    m_showDimensionsAction(nullptr),
    m_clearDimensionsAction(nullptr),
    m_convertToAnnotationsAction(nullptr),
    m_exportAction(nullptr),
    m_scaleAction(nullptr),
    m_settingsAction(nullptr),
    m_scaleMenu(nullptr),
    m_scalePerSheetAction(nullptr),
    m_snapToDrawingAction(nullptr),
    m_showScaleRegionsAction(nullptr),
    m_statusBarScaleButton(nullptr),
    m_statusBarPageIndex(-1)
{

}

void DimensionsPlugin::setWidget(pdf::PDFWidget* widget)
{
    Q_ASSERT(!m_widget);

    BaseClass::setWidget(widget);

    QAction* horizontalDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/linear-horizontal.svg"), tr("&Horizontal Dimension"), this);
    QAction* verticalDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/linear-vertical.svg"), tr("&Vertical Dimension"), this);
    QAction* linearDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/linear.svg"), tr("&Linear Dimension"), this);
    QAction* polylineDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/polyline.svg"), tr("Pol&yline Length"), this);
    QAction* perimeterDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/perimeter.svg"), tr("&Perimeter"), this);
    QAction* rectanglePerimeterDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/rectangle-perimeter.svg"), tr("&Rectangle Perimeter"), this);
    QAction* areaDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/area.svg"), tr("&Area"), this);
    QAction* rectangleAreaDimensionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/rectangle-area.svg"), tr("R&ectangle Area"), this);
    QAction* angleAction = new QAction(QIcon(":/pdfplugins/dimensiontool/angle.svg"), tr("An&gle"), this);
    QAction* calibrateAction = new QAction(QIcon(":/pdfplugins/dimensiontool/calibrate.svg"), tr("Cali&brate Scale"), this);
    QAction* scaleRegionAction = new QAction(QIcon(":/pdfplugins/dimensiontool/scale-region.svg"), tr("Scale &Region"), this);
    QAction* areaWithCutoutsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/area-cutouts.svg"), tr("Area with C&utouts"), this);
    QAction* circleRadiusAction = new QAction(QIcon(":/pdfplugins/dimensiontool/circle-radius.svg"), tr("Circle by Ra&dius"), this);
    QAction* circleDiameterAction = new QAction(QIcon(":/pdfplugins/dimensiontool/circle-diameter.svg"), tr("Circle by Dia&meter"), this);
    QAction* arcAction = new QAction(QIcon(":/pdfplugins/dimensiontool/arc.svg"), tr("Ar&c Length"), this);

    horizontalDimensionAction->setObjectName("dimensiontool_LinearHorizontalAction");
    verticalDimensionAction->setObjectName("dimensiontool_LinearVerticalAction");
    linearDimensionAction->setObjectName("dimensiontool_LinearAction");
    polylineDimensionAction->setObjectName("dimensiontool_PolylineAction");
    perimeterDimensionAction->setObjectName("dimensiontool_PerimeterAction");
    rectanglePerimeterDimensionAction->setObjectName("dimensiontool_RectanglePerimeterAction");
    areaDimensionAction->setObjectName("dimensiontool_AreaAction");
    rectangleAreaDimensionAction->setObjectName("dimensiontool_RectangleAreaAction");
    angleAction->setObjectName("dimensiontool_AngleAction");
    calibrateAction->setObjectName("dimensiontool_CalibrateAction");
    scaleRegionAction->setObjectName("dimensiontool_ScaleRegionAction");
    areaWithCutoutsAction->setObjectName("dimensiontool_AreaWithCutoutsAction");
    circleRadiusAction->setObjectName("dimensiontool_CircleRadiusAction");
    circleDiameterAction->setObjectName("dimensiontool_CircleDiameterAction");
    arcAction->setObjectName("dimensiontool_ArcAction");

    horizontalDimensionAction->setCheckable(true);
    verticalDimensionAction->setCheckable(true);
    linearDimensionAction->setCheckable(true);
    polylineDimensionAction->setCheckable(true);
    perimeterDimensionAction->setCheckable(true);
    rectanglePerimeterDimensionAction->setCheckable(true);
    areaDimensionAction->setCheckable(true);
    rectangleAreaDimensionAction->setCheckable(true);
    angleAction->setCheckable(true);
    calibrateAction->setCheckable(true);
    scaleRegionAction->setCheckable(true);
    areaWithCutoutsAction->setCheckable(true);
    circleRadiusAction->setCheckable(true);
    circleDiameterAction->setCheckable(true);
    arcAction->setCheckable(true);

    calibrateAction->setToolTip(tr("Pick two points of a known distance in the document to calculate the scale of the drawing (S)"));
    calibrateAction->setShortcut(QKeySequence(Qt::Key_S));
    scaleRegionAction->setToolTip(tr("Drag a rectangle around a part of the sheet drawn in its own scale (a detail, an enlarged plan) and enter its scale. "
                                     "Measurements inside of the region use this scale, calibrating inside of it changes only the region. "
                                     "The region is saved in the document."));
    linearDimensionAction->setToolTip(tr("Measure the distance of two points: click the start and the end"));
    horizontalDimensionAction->setToolTip(tr("Measure only the horizontal distance of two points: click both of them"));
    verticalDimensionAction->setToolTip(tr("Measure only the vertical distance of two points: click both of them"));
    angleAction->setToolTip(tr("Measure an angle by three clicks, the corner of the angle is the second one"));
    rectanglePerimeterDimensionAction->setToolTip(tr("Measure the length around a rectangle: click two opposite corners"));
    rectangleAreaDimensionAction->setToolTip(tr("Measure the area of a rectangle: click two opposite corners"));
    polylineDimensionAction->setToolTip(tr("Measure the length of an open polyline. Double click or press Enter to finish it."));
    perimeterDimensionAction->setToolTip(tr("Measure the perimeter of a polygon. Click the first point, double click or press Enter to finish it."));
    areaDimensionAction->setToolTip(tr("Measure the area of a polygon. Click the first point, double click or press Enter to finish it."));
    areaWithCutoutsAction->setToolTip(tr("Measure an area minus its cutouts (a parking lot minus the islands). Pick the outline and close it by a double click or Enter, "
                                         "then pick each cutout the same way. Press Enter once more to finish the area."));
    circleRadiusAction->setToolTip(tr("Measure a circle by its radius: click the center, then a point on the circle. Shows the radius, the area and the circumference."));
    circleDiameterAction->setToolTip(tr("Measure a circle by its diameter: click the two ends of the diameter. Shows the diameter, the area and the circumference."));
    arcAction->setToolTip(tr("Measure the length of an arc (a curved curb, a radius of a drive): click the start and the end of the arc, then any point on the arc."));

    m_dimensionTools[DimensionTool::LinearHorizontal] = new DimensionTool(DimensionTool::LinearHorizontal, widget->getDrawWidgetProxy(), horizontalDimensionAction, this);
    m_dimensionTools[DimensionTool::LinearVertical] = new DimensionTool(DimensionTool::LinearVertical, widget->getDrawWidgetProxy(), verticalDimensionAction, this);
    m_dimensionTools[DimensionTool::Linear] = new DimensionTool(DimensionTool::Linear, widget->getDrawWidgetProxy(), linearDimensionAction, this);
    m_dimensionTools[DimensionTool::Polyline] = new DimensionTool(DimensionTool::Polyline, widget->getDrawWidgetProxy(), polylineDimensionAction, this);
    m_dimensionTools[DimensionTool::Perimeter] = new DimensionTool(DimensionTool::Perimeter, widget->getDrawWidgetProxy(), perimeterDimensionAction, this);
    m_dimensionTools[DimensionTool::RectanglePerimeter] = new DimensionTool(DimensionTool::RectanglePerimeter, widget->getDrawWidgetProxy(), rectanglePerimeterDimensionAction, this);
    m_dimensionTools[DimensionTool::Area] = new DimensionTool(DimensionTool::Area, widget->getDrawWidgetProxy(), areaDimensionAction, this);
    m_dimensionTools[DimensionTool::RectangleArea] = new DimensionTool(DimensionTool::RectangleArea, widget->getDrawWidgetProxy(), rectangleAreaDimensionAction, this);
    m_dimensionTools[DimensionTool::Angle] = new DimensionTool(DimensionTool::Angle, widget->getDrawWidgetProxy(), angleAction, this);
    m_dimensionTools[DimensionTool::Calibrate] = new DimensionTool(DimensionTool::Calibrate, widget->getDrawWidgetProxy(), calibrateAction, this);
    m_dimensionTools[DimensionTool::ScaleRegion] = new DimensionTool(DimensionTool::ScaleRegion, widget->getDrawWidgetProxy(), scaleRegionAction, this);
    m_dimensionTools[DimensionTool::AreaWithCutouts] = new DimensionTool(DimensionTool::AreaWithCutouts, widget->getDrawWidgetProxy(), areaWithCutoutsAction, this);
    m_dimensionTools[DimensionTool::CircleRadius] = new DimensionTool(DimensionTool::CircleRadius, widget->getDrawWidgetProxy(), circleRadiusAction, this);
    m_dimensionTools[DimensionTool::CircleDiameter] = new DimensionTool(DimensionTool::CircleDiameter, widget->getDrawWidgetProxy(), circleDiameterAction, this);
    m_dimensionTools[DimensionTool::Arc] = new DimensionTool(DimensionTool::Arc, widget->getDrawWidgetProxy(), arcAction, this);

    QAction* dynamicFillAction = new QAction(QIcon(":/pdfplugins/dimensiontool/dynamic-fill.svg"), tr("&Dynamic Fill"), this);
    dynamicFillAction->setObjectName("dimensiontool_DynamicFillAction");
    dynamicFillAction->setCheckable(true);
    dynamicFillAction->setToolTip(tr("Click inside of an area enclosed by the lines of the drawing (a parking lot, a lawn) to measure its area and perimeter. "
                                     "Islands inside of it are cut out. Click more areas to add them, Ctrl + click removes an area, "
                                     "Shift + click draws a boundary line across an opening. Double click or press Enter to create the measurement."));
    m_dynamicFillTool = new DynamicFillTool(widget->getDrawWidgetProxy(), dynamicFillAction, this);

    pdf::PDFToolManager* toolManager = widget->getToolManager();
    toolManager->addTool(m_dynamicFillTool);
    connect(m_dynamicFillTool, &DynamicFillTool::dimensionCreated, this, &DimensionsPlugin::onDynamicFillDimensionCreated);
    m_dynamicFillTool->setValueFormatter([this](const Dimension& dimension, QPointF scalePoint)
    {
        Dimension previewDimension = dimension;
        previewDimension.setScale(getScaleFromViewport(dimension.getPageIndex(), scalePoint));
        return getDimensionText(previewDimension);
    });
    m_dynamicFillTool->setScaleProvider([this](pdf::PDFInteger pageIndex, QPointF point)
    {
        // A sheet without any scale has no size on the ground
        ScaleSource source = ScaleSource::Default;
        const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);
        return source == ScaleSource::Default ? 0.0 : scale.getScaleFactor() * getUserUnit(pageIndex);
    });

    for (DimensionTool* tool : m_dimensionTools)
    {
        toolManager->addTool(tool);
        connect(tool, &DimensionTool::dimensionCreated, this, &DimensionsPlugin::onDimensionCreated);
        connect(tool, &DimensionTool::calibrationLinePicked, this, &DimensionsPlugin::onCalibrationLinePicked);
        connect(tool, &DimensionTool::scaleRegionPicked, this, &DimensionsPlugin::onScaleRegionPicked);
        tool->setValueFormatter([this](const Dimension& dimension)
        {
            // The preview must use the same scale as the created measurement
            Dimension previewDimension = dimension;
            if (!previewDimension.getPolygon().empty())
            {
                previewDimension.setScale(getScaleFromViewport(dimension.getPageIndex(), dimension.getPolygon().front()));
            }
            return getDimensionText(previewDimension);
        });
        tool->setScaleWarningProvider([this](pdf::PDFInteger pageIndex, QPointF point)
        {
            // A sheet without any scale is measured by the default scale of the settings,
            // which is rarely the scale of the drawing
            ScaleSource source = ScaleSource::Default;
            getScaleForPoint(pageIndex, point, &source);
            return source == ScaleSource::Default ? tr("This sheet has no scale yet - press S to calibrate it,\nor set it by Drawing Scale or Auto Scale (Measure tab)") : QString();
        });
        tool->setLengthScaleProvider([this](pdf::PDFInteger pageIndex, const QPointF& point)
        {
            // Typed lengths are in the units of the measurements, at the scale of the place
            DimensionScale scale = getScaleFromViewport(pageIndex, point);
            if (!scale.isValid())
            {
                scale = getScaleForPage(pageIndex);
            }

            const DimensionUnit& unit = getSettings().lengthUnit;
            pdf::PDFLengthEntry::Scale result;
            if (scale.isValid() && unit.isValid())
            {
                result.unitsPerPagePoint = getUserUnit(pageIndex) * scale.getScaleFactor() * unit.scale;
                result.unit = unit.isFeetAndInches() ? QStringLiteral("ft") : QString::fromLatin1(unit.id);
            }
            return result;
        });
    }

    m_showDimensionsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/show-dimensions.svg"), tr("&Show Dimensions"), this);
    m_clearDimensionsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/clear-dimensions.svg"), tr("&Clear Dimensions"), this);
    m_convertToAnnotationsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/convert-to-annotations.svg"), tr("Con&vert to Annotations"), this);
    m_exportAction = new QAction(QIcon(":/pdfplugins/dimensiontool/export-measurements.svg"), tr("&Export Measurements..."), this);
    m_scaleAction = new QAction(QIcon(":/pdfplugins/dimensiontool/scale.svg"), tr("Sca&le"), this);
    m_settingsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/settings.svg"), tr("Se&ttings"), this);

    m_showDimensionsAction->setObjectName("dimensiontool_ShowDimensionsAction");
    m_clearDimensionsAction->setObjectName("dimensiontool_ClearDimensionsAction");
    m_convertToAnnotationsAction->setObjectName("dimensiontool_ConvertToAnnotationsAction");
    m_exportAction->setObjectName("dimensiontool_ExportAction");
    m_scaleAction->setObjectName("dimensiontool_ScaleAction");
    m_settingsAction->setObjectName("dimensiontool_SettingsAction");

    m_autoScaleAction = new QAction(QIcon(":/pdfplugins/dimensiontool/scale.svg"), tr("&Auto Scale..."), this);
    m_autoScaleAction->setObjectName("dimensiontool_AutoScaleAction");
    m_autoScaleAction->setToolTip(tr("Read the scales of the sheets from their text (SCALE: 1\" = 30'-0\", scale bars) and apply them to the sheets"));
    connect(m_autoScaleAction, &QAction::triggered, this, &DimensionsPlugin::onAutoScaleTriggered);

    m_showDimensionsAction->setCheckable(true);
    m_showDimensionsAction->setChecked(true);

    m_showDimensionsAction->setToolTip(tr("Show or hide the temporary measurements, which are not saved in the document"));
    m_clearDimensionsAction->setToolTip(tr("Remove the temporary measurements, which are not saved in the document. Saved measurements stay."));
    m_exportAction->setToolTip(tr("Save the measurements as a table"));
    m_settingsAction->setToolTip(tr("Units, decimal places, colors and font of the measurements"));
    m_convertToAnnotationsAction->setToolTip(tr("Store the temporary measurements in the document as measurement annotations, "
                                                "so they are saved with it"));

    m_scaleMenu = new QMenu(tr("Scale"), widget);
    m_scaleMenu->setToolTipsVisible(true);
    m_scaleAction->setMenu(m_scaleMenu);
    connect(m_scaleMenu, &QMenu::aboutToShow, this, &DimensionsPlugin::onScaleMenuAboutToShow);

    // In the toolbar the action is displayed as a button, which would do nothing
    // when it is clicked, so the menu with the scales is opened instead
    connect(m_scaleAction, &QAction::triggered, this, [this]() { m_scaleMenu->popup(QCursor::pos()); });

    m_scalePerSheetAction = new QAction(tr("Apply Scale to Current &Sheet Only"), this);
    m_scalePerSheetAction->setObjectName("dimensiontool_ScalePerSheetAction");
    m_scalePerSheetAction->setCheckable(true);
    m_scalePerSheetAction->setToolTip(tr("A scale selected from the presets applies only to the sheet you are working on, "
                                         "so plan sets with sheets in different scales can be measured"));
    connect(m_scalePerSheetAction, &QAction::toggled, this, [this](bool checked)
    {
        m_settingsStorage.getSettings().isScaleAppliedPerSheet = checked;
        m_settingsStorage.save();
    });

    m_snapToDrawingAction = new QAction(tr("Snap to &Drawing"), this);
    m_snapToDrawingAction->setObjectName("dimensiontool_SnapToDrawingAction");
    m_snapToDrawingAction->setCheckable(true);
    m_snapToDrawingAction->setToolTip(tr("Picked points snap to the end points, intersections, midpoints and lines of the drawing. "
                                         "Hold Ctrl to place a single point freely."));
    connect(m_snapToDrawingAction, &QAction::toggled, this, [this](bool checked)
    {
        m_settingsStorage.getSettings().isSnapToDrawing = checked;
        m_settingsStorage.save();

        for (DimensionTool* tool : m_dimensionTools)
        {
            tool->setSnapToDrawing(checked);
        }
        m_multiplyController->setSnapToDrawing(checked);
    });

    m_showScaleRegionsAction = new QAction(QIcon(":/pdfplugins/dimensiontool/show-scale-regions.svg"), tr("Show Scale &Regions"), this);
    m_showScaleRegionsAction->setObjectName("dimensiontool_ShowScaleRegionsAction");
    m_showScaleRegionsAction->setCheckable(true);
    m_showScaleRegionsAction->setToolTip(tr("Outline the parts of the sheets, which have their own scale (scale regions and viewports of the drawing), with their scales"));
    connect(m_showScaleRegionsAction, &QAction::toggled, this, [this](bool checked)
    {
        m_settingsStorage.getSettings().isScaleRegionsShown = checked;
        m_settingsStorage.save();
        updateGraphics();
    });

    // Copies of the selected markups at a spacing, converted by the scale of the sheet
    m_multiplyController = new MultiplyController(widget, [this](pdf::PDFInteger pageIndex, const QPointF& point)
    {
        MultiplyController::ScaleInfo info;
        const DimensionsPluginSettings& settings = getSettings();
        ScaleSource source = ScaleSource::Default;
        const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);
        info.realPerPageUnit = getUserUnit(pageIndex) * scale.getScaleFactor() * settings.lengthUnit.scale;
        info.unitSymbol = settings.lengthUnit.isFeetAndInches() ? tr("ft") : settings.lengthUnit.symbol;
        info.scaleText = getScaleForDisplay(scale).getRatioText();
        if (source == ScaleSource::Default)
        {
            info.scaleText = tr("%1 (the sheet is not calibrated)").arg(info.scaleText);
        }
        return info;
    }, this);

    createMarkupShapeController();
    createJoistGridController();
    createEarthworkController();
    createAutoTakeoffController();

    connect(m_showDimensionsAction, &QAction::triggered, this, &DimensionsPlugin::onShowDimensionsTriggered);
    connect(m_clearDimensionsAction, &QAction::triggered, this, &DimensionsPlugin::onClearDimensionsTriggered);
    connect(m_convertToAnnotationsAction, &QAction::triggered, this, &DimensionsPlugin::onConvertToAnnotationsTriggered);
    connect(m_exportAction, &QAction::triggered, this, &DimensionsPlugin::onExportTriggered);
    connect(m_settingsAction, &QAction::triggered, this, &DimensionsPlugin::onSettingsTriggered);

    m_settingsStorage.load();
    m_scale = getSettings().defaultScale;
    m_scalePerSheetAction->setChecked(getSettings().isScaleAppliedPerSheet);
    {
        // The settings were just loaded, they need not be stored again
        const QSignalBlocker blocker(m_snapToDrawingAction);
        m_snapToDrawingAction->setChecked(getSettings().isSnapToDrawing);
        const QSignalBlocker regionsBlocker(m_showScaleRegionsAction);
        m_showScaleRegionsAction->setChecked(getSettings().isScaleRegionsShown);
    }

    for (DimensionTool* tool : m_dimensionTools)
    {
        tool->setSnapToDrawing(getSettings().isSnapToDrawing);
    }
    m_multiplyController->setSnapToDrawing(getSettings().isSnapToDrawing);

    m_widget->getDrawWidgetProxy()->registerDrawInterface(this);
    connect(m_widget->getDrawWidgetProxy(), &pdf::PDFDrawWidgetProxy::drawSpaceChanged, this, &DimensionsPlugin::onDrawSpaceChanged);

    // The main window may not exist yet, when the plugins are loaded
    QTimer::singleShot(0, this, &DimensionsPlugin::createStatusBarButton);

    updateScaleAction();
    updateActions();
}

void DimensionsPlugin::createStatusBarButton()
{
    if (m_statusBarScaleButton || !m_widget)
    {
        return;
    }

    QMainWindow* mainWindow = pdf::PDFWidgetUtils::getMainWindow(m_widget);
    if (!mainWindow)
    {
        return;
    }

    m_statusBarScaleButton = new QToolButton(mainWindow->statusBar());
    m_statusBarScaleButton->setObjectName("dimensiontool_StatusBarScaleButton");
    m_statusBarScaleButton->setAutoRaise(true);
    m_statusBarScaleButton->setPopupMode(QToolButton::InstantPopup);
    m_statusBarScaleButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    QIcon scaleIcon(":/pdfplugins/dimensiontool/scale.svg");
    if (pdf::PDFWidgetUtils::isDarkTheme())
    {
        scaleIcon = pdf::PDFWidgetUtils::convertIconForDarkTheme(scaleIcon, m_statusBarScaleButton->iconSize(), m_statusBarScaleButton->devicePixelRatioF());
    }
    m_statusBarScaleButton->setIcon(scaleIcon);
    m_statusBarScaleButton->setMenu(m_scaleMenu);
    // The scale is in front of the other permanent widgets (page and zoom controls of the main window)
    mainWindow->statusBar()->insertPermanentWidget(0, m_statusBarScaleButton);

    // The title of the main window changes, when the document is saved under
    // a new name, which is not announced to the plugins otherwise
    connect(mainWindow, &QWidget::windowTitleChanged, this, &DimensionsPlugin::onWindowTitleChanged);

    updateScaleAction();
}

void DimensionsPlugin::onDrawSpaceChanged()
{
    // The scale may differ for each sheet, so the displayed scale follows
    // the sheet, which the user is looking at
    if (getCurrentPageIndex() != m_statusBarPageIndex)
    {
        updateScaleAction();
    }
}

pdf::PDFInteger DimensionsPlugin::getCurrentPageIndex() const
{
    if (!m_widget || !m_document)
    {
        return -1;
    }

    const std::vector<pdf::PDFInteger> currentPages = m_widget->getDrawWidget()->getCurrentPages();
    if (currentPages.empty())
    {
        return -1;
    }

    // The first of the visible pages can be just a thin strip at the top of
    // the view, the sheet, which the user looks at, is in the middle of it
    pdf::PDFDrawWidgetProxy* proxy = m_widget->getDrawWidgetProxy();
    const QRect viewRect = m_widget->getDrawWidget()->getWidget()->rect();
    const pdf::PDFInteger centerPageIndex = proxy->getPageUnderPoint(viewRect.center(), nullptr);

    if (centerPageIndex >= 0)
    {
        return centerPageIndex;
    }

    // The middle of the view is between the pages, the page, which occupies
    // the largest part of the view, is used
    pdf::PDFInteger bestPageIndex = currentPages.front();
    qreal bestArea = -1.0;

    for (const pdf::PDFWidgetSnapshot::SnapshotItem& item : proxy->getSnapshot().items)
    {
        const QRectF visibleRect = item.rect.intersected(viewRect);
        const qreal area = visibleRect.width() * visibleRect.height();

        if (area > bestArea)
        {
            bestArea = area;
            bestPageIndex = item.pageIndex;
        }
    }

    return bestPageIndex;
}

QString DimensionsPlugin::getPageKey(pdf::PDFInteger pageIndex) const
{
    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return QString();
    }

    if (m_pageKeys.size() != m_document->getCatalog()->getPageCount())
    {
        m_pageKeys.assign(m_document->getCatalog()->getPageCount(), QString());
        m_pageKeyReferences.assign(m_document->getCatalog()->getPageCount(), pdf::PDFObjectReference());
    }

    QString& pageKey = m_pageKeys[size_t(pageIndex)];
    if (pageKey.isEmpty())
    {
        pageKey = DocumentIdentity::createPageKey(m_document, pageIndex);
        m_pageKeyReferences[size_t(pageIndex)] = m_document->getCatalog()->getPage(size_t(pageIndex))->getPageReference();
    }

    return pageKey;
}

const SheetScale* DimensionsPlugin::findPageScale(pdf::PDFInteger pageIndex) const
{
    if (m_pageScales.empty())
    {
        return nullptr;
    }

    auto it = m_pageScales.find(getPageKey(pageIndex));
    return it != m_pageScales.cend() ? &it->second : nullptr;
}

pdf::PDFReal DimensionsPlugin::getDrawingCorrection(pdf::PDFInteger pageIndex) const
{
    const SheetScale* pageScale = findPageScale(pageIndex);

    if (pageScale && pageScale->hasDrawingCorrection())
    {
        return pageScale->drawingCorrection;
    }

    return m_drawingCorrection > 0.0 ? m_drawingCorrection : 1.0;
}

bool DimensionsPlugin::isDrawingCorrected(pdf::PDFInteger pageIndex) const
{
    return !qFuzzyCompare(getDrawingCorrection(pageIndex), 1.0);
}

DimensionScale DimensionsPlugin::applyDrawingCorrection(const DimensionScale& scale, pdf::PDFReal correction)
{
    if (!scale.isValid() || correction <= 0.0 || qFuzzyCompare(correction, 1.0))
    {
        return scale;
    }

    // The scales of the drawings are defined for a single point of the paper,
    // the corrected scale is displayed for a unit of the paper used on drawings
    return DimensionScale(scale.getPaperValue(), scale.getPaperUnitId(), scale.getRealValue() * correction, scale.getRealUnitId()).getReadable();
}

DimensionScale DimensionsPlugin::getRawViewportScale(const pdf::PDFViewport& viewport, pdf::PDFReal userUnit, bool* isUnitAssumed)
{
    if (isUnitAssumed)
    {
        *isUnitAssumed = false;
    }

    // CAD applications plot also viewports, which are just a sliver - nothing
    // can be measured in them, but they would be reported as a scale of the sheet
    const QRectF boundingBox = viewport.getBoundingBox();

    if (boundingBox.width() < MINIMAL_SCALE_REGION_SIZE || boundingBox.height() < MINIMAL_SCALE_REGION_SIZE)
    {
        return DimensionScale();
    }

    return DimensionScale::createFromMeasure(viewport.getMeasure(), userUnit, isUnitAssumed);
}

DimensionScale DimensionsPlugin::getSingleRawViewportScale(pdf::PDFInteger pageIndex) const
{
    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return DimensionScale();
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));

    DimensionScale result;
    for (const pdf::PDFViewport& viewport : pdf::PDFViewport::parseViewports(&storage, page))
    {
        if (viewport.isUserRegion())
        {
            // Scale regions of the user are not a part of the drawing
            continue;
        }

        DimensionScale scale = getRawViewportScale(viewport, page->getUserUnit());

        if (!scale.isValid())
        {
            continue;
        }

        if (result.isValid() && !qFuzzyCompare(result.getScaleFactor(), scale.getScaleFactor()))
        {
            return DimensionScale();
        }

        result = qMove(scale);
    }

    return result;
}

void DimensionsPlugin::onWindowTitleChanged()
{
    if (!m_document || !m_dataExchangeInterface)
    {
        return;
    }

    const DocumentIdentity documentIdentity = DocumentIdentity::create(m_document, m_dataExchangeInterface->getOriginalFileName());
    if (!documentIdentity.isValid() || documentIdentity == m_documentIdentity || !m_documentIdentity.isValid())
    {
        return;
    }

    // The same document is opened under a new name, so it was saved under it.
    // The calibration of the document is the calibration of the new file too.
    if (getSettings().isScaleStoredPerDocument)
    {
        m_settingsStorage.copyDocumentScales(m_documentIdentity, documentIdentity);
        m_settingsStorage.save();
    }

    m_documentIdentity = documentIdentity;
}

void DimensionsPlugin::setDocument(const pdf::PDFModifiedDocument& document)
{
    // Pages of the temporary measurements: pages can be rotated, moved, inserted
    // or deleted (the document is reset), the measurements follow their pages
    std::vector<pdf::PDFObjectReference> dimensionPages;
    if (document.hasReset() && m_document)
    {
        const pdf::PDFCatalog* catalog = m_document->getCatalog();
        for (const Dimension& dimension : m_dimensions)
        {
            const pdf::PDFInteger pageIndex = dimension.getPageIndex();
            const bool isValid = pageIndex >= 0 && size_t(pageIndex) < catalog->getPageCount();
            dimensionPages.push_back(isValid ? catalog->getPage(size_t(pageIndex))->getPageReference() : pdf::PDFObjectReference());
        }
    }

    BaseClass::setDocument(document);

    if (m_multiplyController)
    {
        m_multiplyController->setDocument(document);
    }

    if (m_markupShapeController)
    {
        m_markupShapeController->setDocument(document);
    }

    if (m_earthworkController)
    {
        m_earthworkController->setDocument(document);
    }
    if (m_joistGridController)
    {
        m_joistGridController->setDocument(document);
    }

    if (m_autoTakeoffController)
    {
        m_autoTakeoffController->setDocument(document);
    }

    // Keys of the sheets with their own scales, the page content may change now
    std::map<pdf::PDFObjectReference, QString> previousKeys;
    if (document.hasReset() || document.hasPageContentsChanged())
    {
        for (size_t i = 0; i < m_pageKeys.size() && i < m_pageKeyReferences.size(); ++i)
        {
            if (!m_pageKeys[i].isEmpty() && m_pageKeyReferences[i].isValid() && m_pageScales.count(m_pageKeys[i]))
            {
                previousKeys[m_pageKeyReferences[i]] = m_pageKeys[i];
            }
        }
    }
    const DocumentIdentity previousDocumentIdentity = m_documentIdentity;

    // Pages may have been moved, inserted or deleted, the keys of the sheets
    // are computed again, so the scales follow their sheets
    m_pageKeys.clear();
    m_pageKeyReferences.clear();

    if (document.hasReset())
    {
        std::vector<Dimension> previousDimensions = std::move(m_dimensions);
        m_dimensions.clear();
        m_statusBarPageIndex = -1;

        const QString fileName = m_dataExchangeInterface ? m_dataExchangeInterface->getOriginalFileName() : QString();
        const DocumentIdentity documentIdentity = DocumentIdentity::create(m_document, fileName);

        // The same document (pages organized, an undo): measurements of the pages,
        // which still exist, are kept on their pages
        if (m_document && documentIdentity.isValid() && documentIdentity == m_documentIdentity && previousDimensions.size() == dimensionPages.size())
        {
            const pdf::PDFCatalog* catalog = m_document->getCatalog();
            for (size_t i = 0; i < previousDimensions.size(); ++i)
            {
                if (!dimensionPages[i].isValid())
                {
                    continue;
                }

                const size_t pageIndex = catalog->getPageIndexFromPageReference(dimensionPages[i]);
                if (pageIndex < catalog->getPageCount())
                {
                    previousDimensions[i].setPageIndex(pdf::PDFInteger(pageIndex));
                    m_dimensions.push_back(std::move(previousDimensions[i]));
                }
            }
        }

        if (documentIdentity != m_documentIdentity || !documentIdentity.isValid())
        {
            // A different document was opened, so its own scale has to be selected.
            // The scale of the previous document must never be inherited. Two
            // documents, which cannot be identified at all, compare as equal,
            // so they are deliberately treated as two different documents.
            m_documentIdentity = documentIdentity;
            applyDocumentScale();
        }

        updateActions();
    }

    if (!previousKeys.empty() && m_document && m_documentIdentity == previousDocumentIdentity)
    {
        carryOverPageScales(previousKeys);
    }

    if (!m_dimensions.empty() && (document.hasReset() || document.hasPageContentsChanged()))
    {
        // An undo returns the previous scale regions, a sheet can get another drawing
        updateDimensionScales();
    }
}

void DimensionsPlugin::carryOverPageScales(const std::map<pdf::PDFObjectReference, QString>& previousKeys)
{
    bool isChanged = false;
    const size_t pageCount = m_document->getCatalog()->getPageCount();
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        auto it = previousKeys.find(m_document->getCatalog()->getPage(pageIndex)->getPageReference());
        if (it == previousKeys.cend())
        {
            continue;
        }

        const QString pageKey = getPageKey(pdf::PDFInteger(pageIndex));
        auto scaleIt = m_pageScales.find(it->second);
        if (pageKey.isEmpty() || pageKey == it->second || scaleIt == m_pageScales.end() || m_pageScales.count(pageKey))
        {
            continue;
        }

        // The scale stays under the previous key too (undo returns the previous content)
        const SheetScale pageScale = scaleIt->second;
        m_pageScales[pageKey] = pageScale;
        if (getSettings().isScaleStoredPerDocument)
        {
            m_settingsStorage.setPageScale(m_documentIdentity, pageKey, pageScale);
        }
        isChanged = true;
    }

    if (isChanged)
    {
        if (getSettings().isScaleStoredPerDocument)
        {
            m_settingsStorage.save();
        }
        updateScaleAction();
    }
}

std::vector<QAction*> DimensionsPlugin::getActions() const
{
    std::vector<QAction*> result;

    for (size_t i = 0; i < m_dimensionTools.size(); ++i)
    {
        if (i == size_t(DimensionTool::Calibrate) || i == size_t(DimensionTool::ScaleRegion))
        {
            // Calibration and scale regions are not measurements, they are
            // displayed together with the scale action
            continue;
        }

        if (DimensionTool* tool = m_dimensionTools[i])
        {
            result.push_back(tool->getAction());
        }
    }

    if (m_dynamicFillTool)
    {
        result.push_back(m_dynamicFillTool->getAction());
    }

    if (!result.empty())
    {
        result.push_back(nullptr);
        result.push_back(m_scaleAction);
        result.push_back(m_autoScaleAction);

        if (DimensionTool* calibrateTool = m_dimensionTools[DimensionTool::Calibrate])
        {
            result.push_back(calibrateTool->getAction());
        }

        if (DimensionTool* scaleRegionTool = m_dimensionTools[DimensionTool::ScaleRegion])
        {
            result.push_back(scaleRegionTool->getAction());
        }

        result.push_back(m_snapToDrawingAction);
        result.push_back(m_showScaleRegionsAction);

        result.push_back(nullptr);
        result.push_back(m_showDimensionsAction);
        result.push_back(m_clearDimensionsAction);
        result.push_back(m_convertToAnnotationsAction);
        result.push_back(m_exportAction);
        result.push_back(m_settingsAction);

        if (m_multiplyController)
        {
            result.push_back(nullptr);
            result.push_back(m_multiplyController->getAction());
        }

        if (m_markupShapeController)
        {
            result.push_back(m_markupShapeController->getOffsetAction());
            result.push_back(m_markupShapeController->getRoundCornersAction());
            result.push_back(m_markupShapeController->getConvertAction());
            result.push_back(m_markupShapeController->getDrawingLineAction());
        }

        if (m_joistGridController)
        {
            result.push_back(m_joistGridController->getJoistsAction());
            result.push_back(m_joistGridController->getGridAction());
        }

        if (m_autoTakeoffController)
        {
            result.push_back(m_autoTakeoffController->getAction());
        }

        if (m_earthworkController)
        {
            result.push_back(m_earthworkController->getAction());
        }
    }

    return result;
}

QString DimensionsPlugin::getPluginMenuName() const
{
    return tr("&Dimensions");
}

QString DimensionsPlugin::getToolbarSection() const
{
    return QStringLiteral("measure");
}

pdf::PDFAssistantTools DimensionsPlugin::getAgentTools()
{
    using Tools = pdf::PDFAssistantDocumentTools;
    pdf::PDFAssistantTools tools;
    QPointer<DimensionsPlugin> plugin(this);
    const QString unknownPlugin = QStringLiteral("The measurements are not available.");

    QStringList unitIds;
    for (const DimensionUnit& unit : DimensionUnit::getLengthUnits())
    {
        if (!unit.isFeetAndInches())
        {
            unitIds << QString::fromLatin1(unit.id);
        }
    }

    {
        QJsonObject properties;
        properties["page"] = Tools::getPageSchema(QStringLiteral("1-based page number"));
        properties["point"] = Tools::getPointsSchema(QStringLiteral("Optional [[x, y]] point of the drawing (sheets with more viewports have more scales), the center of the page by default"));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("get_sheet_scale");
        tool.description = QStringLiteral("Returns the scale used by the measurements on the page, where it comes from (viewport of the drawing, the sheet, "
                                          "the document, or the default when the sheet is not calibrated) and the unit of the measured values.");
        tool.inputSchema = Tools::createSchema(properties, { QStringLiteral("page") });
        tool.mainThread = true;
        tool.handler = [plugin, unknownPlugin](pdf::PDFAssistantToolContext&, const QJsonObject& input)
        {
            return plugin ? plugin->agentGetSheetScale(input) : pdf::PDFAssistantToolResult::createError(unknownPlugin);
        };
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject paperUnit = Tools::createProperty(QStringLiteral("string"), QStringLiteral("Unit of the paper distance"));
        paperUnit["enum"] = QJsonArray::fromStringList(unitIds);
        QJsonObject realUnit = Tools::createProperty(QStringLiteral("string"), QStringLiteral("Unit of the real distance"));
        realUnit["enum"] = QJsonArray::fromStringList(unitIds);

        QJsonObject properties;
        properties["page"] = Tools::getPageSchema(QStringLiteral("1-based page number"));
        properties["paper_value"] = Tools::createProperty(QStringLiteral("number"), QStringLiteral("Distance on the paper, for 1\" = 20' it is 1"));
        properties["paper_unit"] = paperUnit;
        properties["real_value"] = Tools::createProperty(QStringLiteral("number"), QStringLiteral("Real distance, for 1\" = 20' it is 20"));
        properties["real_unit"] = realUnit;

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("set_sheet_scale");
        tool.description = QStringLiteral("Sets the scale of the sheet (page) used by new measurements, for example 1 in = 20 ft. Read the scale printed on the sheet "
                                          "(title block, below the drawing), the scale of a viewport of the drawing still wins inside of the viewport.");
        tool.inputSchema = Tools::createSchema(properties, { QStringLiteral("page"), QStringLiteral("paper_value"), QStringLiteral("paper_unit"), QStringLiteral("real_value"), QStringLiteral("real_unit") });
        tool.mainThread = true;
        tool.handler = [plugin, unknownPlugin](pdf::PDFAssistantToolContext&, const QJsonObject& input)
        {
            return plugin ? plugin->agentSetSheetScale(input) : pdf::PDFAssistantToolResult::createError(unknownPlugin);
        };
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject kind = Tools::createProperty(QStringLiteral("string"), QStringLiteral("length (line or polyline through the points) or area (closed polygon)"));
        kind["enum"] = QJsonArray({ QStringLiteral("length"), QStringLiteral("area") });

        QJsonObject properties;
        properties["page"] = Tools::getPageSchema(QStringLiteral("1-based page number"));
        properties["kind"] = kind;
        properties["points"] = Tools::getPointsSchema(QStringLiteral("Vertices, [x, y] fractions of the displayed page (at least 2 for a length, 3 for an area)"));
        properties["subject"] = Tools::createProperty(QStringLiteral("string"), QStringLiteral("Label of the measurement in the takeoff summary (Trench, Circuit A, Parking Lot), "
                                                                                              "the kind of the measurement by default"));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("add_measurement");
        tool.description = QStringLiteral("Adds a length or area measurement markup in the scale of the sheet (one step of the undo history) and returns the measured value. "
                                          "Check the scale by get_sheet_scale first.");
        tool.inputSchema = Tools::createSchema(properties, { QStringLiteral("page"), QStringLiteral("kind"), QStringLiteral("points") });
        tool.mainThread = true;
        tool.handler = [plugin, unknownPlugin](pdf::PDFAssistantToolContext&, const QJsonObject& input)
        {
            return plugin ? plugin->agentAddMeasurement(input) : pdf::PDFAssistantToolResult::createError(unknownPlugin);
        };
        tools.push_back(std::move(tool));
    }

    return tools;
}

pdf::PDFAssistantToolResult DimensionsPlugin::agentGetSheetScale(const QJsonObject& input) const
{
    const pdf::PDFInteger pageCount = m_document ? pdf::PDFInteger(m_document->getCatalog()->getPageCount()) : 0;
    const pdf::PDFInteger pageIndex = pdf::PDFInteger(input.value("page").toDouble()) - 1;
    if (pageIndex < 0 || pageIndex >= pageCount)
    {
        return pdf::PDFAssistantToolResult::createError(tr("The page must be a number from 1 to %1.").arg(pageCount));
    }

    std::vector<QPointF> points;
    QPointF viewPoint(0.5, 0.5);
    if (input.contains("point") && pdf::PDFAssistantDocumentTools::getPoints(input, &points, 1, nullptr, QStringLiteral("point")))
    {
        viewPoint = points.front();
    }

    const QPointF pagePoint = pdf::PDFAgentDocumentTools::getViewToPageMatrix(m_document, pageIndex).map(viewPoint);
    ScaleSource source = ScaleSource::Default;
    const DimensionScale scale = getScaleForPoint(pageIndex, pagePoint, &source);

    QString sourceText;
    switch (source)
    {
        case ScaleSource::Default:
            sourceText = tr("default scale of the settings - the sheet is not calibrated, set the scale before measuring");
            break;
        case ScaleSource::Drawing:
            sourceText = tr("viewport of the drawing (written by the CAD program)");
            break;
        case ScaleSource::Sheet:
            sourceText = tr("scale of this sheet set by the user");
            break;
        case ScaleSource::Document:
            sourceText = tr("scale of the document set by the user");
            break;
    }

    pdf::PDFAssistantToolResult result;
    result.text = tr("Scale of page %1: %2 (%3). Measured lengths are in %4.")
                  .arg(pageIndex + 1).arg(getScaleForDisplay(scale).getRatioText(), sourceText, getSettings().lengthUnit.symbol);
    return result;
}

pdf::PDFAssistantToolResult DimensionsPlugin::agentSetSheetScale(const QJsonObject& input)
{
    const pdf::PDFInteger pageCount = m_document ? pdf::PDFInteger(m_document->getCatalog()->getPageCount()) : 0;
    const pdf::PDFInteger pageIndex = pdf::PDFInteger(input.value("page").toDouble()) - 1;
    if (pageIndex < 0 || pageIndex >= pageCount)
    {
        return pdf::PDFAssistantToolResult::createError(tr("The page must be a number from 1 to %1.").arg(pageCount));
    }

    const QByteArray paperUnit = input.value("paper_unit").toString().trimmed().toLatin1();
    const QByteArray realUnit = input.value("real_unit").toString().trimmed().toLatin1();
    const DimensionUnits units = DimensionUnit::getLengthUnits();
    auto isKnown = [&units](const QByteArray& id) { return std::any_of(units.cbegin(), units.cend(), [&id](const DimensionUnit& unit) { return unit.id == id; }); };
    if (!isKnown(paperUnit) || !isKnown(realUnit))
    {
        return pdf::PDFAssistantToolResult::createError(tr("Unknown unit, use pt, in, mm, cm, m, ft, yd, km or mi."));
    }

    const DimensionScale scale(input.value("paper_value").toDouble(), paperUnit, input.value("real_value").toDouble(), realUnit);
    if (!scale.isValid())
    {
        return pdf::PDFAssistantToolResult::createError(tr("The scale is not valid, both values must be positive."));
    }

    // The scale of the drawing is corrected in the same ratio (a sheet printed at the half size)
    const QPointF pageCenter = pdf::PDFAgentDocumentTools::getViewToPageMatrix(m_document, pageIndex).map(QPointF(0.5, 0.5));
    ScaleSource source = ScaleSource::Default;
    const DimensionScale currentScale = getScaleForPoint(pageIndex, pageCenter, &source);
    setScale(scale, true, pageIndex, source == ScaleSource::Drawing ? currentScale : DimensionScale());

    pdf::PDFAssistantToolResult result;
    result.text = tr("Scale of page %1 set to %2.").arg(pageIndex + 1).arg(scale.getRatioText());
    result.activity = result.text;
    return result;
}

pdf::PDFAssistantToolResult DimensionsPlugin::agentAddMeasurement(const QJsonObject& input)
{
    if (!m_document || !canCreateAnnotations())
    {
        return pdf::PDFAssistantToolResult::createError(tr("The measurements can't be added to this document."));
    }

    const pdf::PDFInteger pageCount = pdf::PDFInteger(m_document->getCatalog()->getPageCount());
    const pdf::PDFInteger pageIndex = pdf::PDFInteger(input.value("page").toDouble()) - 1;
    if (pageIndex < 0 || pageIndex >= pageCount)
    {
        return pdf::PDFAssistantToolResult::createError(tr("The page must be a number from 1 to %1.").arg(pageCount));
    }

    const QString kind = input.value("kind").toString().trimmed().toLower();
    if (kind != QLatin1String("length") && kind != QLatin1String("area"))
    {
        return pdf::PDFAssistantToolResult::createError(tr("The kind must be length or area."));
    }
    const bool isArea = kind == QLatin1String("area");

    std::vector<QPointF> points;
    QString errorMessage;
    if (!pdf::PDFAssistantDocumentTools::getPoints(input, &points, isArea ? 3 : 2, &errorMessage))
    {
        return pdf::PDFAssistantToolResult::createError(errorMessage);
    }

    const QTransform viewToPage = pdf::PDFAgentDocumentTools::getViewToPageMatrix(m_document, pageIndex);
    for (QPointF& point : points)
    {
        point = viewToPage.map(point);
    }

    Dimension dimension = createShapeDimension(pageIndex, points, isArea);
    if (dimension.getPolygon().empty())
    {
        return pdf::PDFAssistantToolResult::createError(tr("The measurement can't be created from the points."));
    }

    // The value is computed in the scale of the place, as the annotation does
    dimension.setScale(getScaleFromViewport(pageIndex, dimension.getPolygon().front()));
    const QString text = getDimensionText(dimension);

    // Stored as an annotation (also when the settings keep the measurements only in the view)
    m_agentSubject = input.value("subject").toString().trimmed();
    m_lastCreatedAnnotation = pdf::PDFObjectReference();
    const bool isCreated = createDimensionAnnotations({ dimension });
    m_agentSubject.clear();
    if (!isCreated)
    {
        return pdf::PDFAssistantToolResult::createError(tr("The measurement can't be stored in the document."));
    }

    ScaleSource source = ScaleSource::Default;
    getScaleForPoint(pageIndex, dimension.getPolygon().front(), &source);

    pdf::PDFAssistantToolResult result;
    result.text = tr("Added the %1 measurement with id %2 on page %3: %4.").arg(kind).arg(m_lastCreatedAnnotation.objectNumber).arg(pageIndex + 1).arg(QString(text).replace('\n', ' '));
    if (source == ScaleSource::Default)
    {
        result.text += tr(" Warning: the sheet is not calibrated, the value uses the default scale. Set the scale by set_sheet_scale.");
    }
    result.activity = tr("Measured %1 on page %2").arg(QString(text).replace('\n', ' ')).arg(pageIndex + 1);
    return result;
}

std::vector<QAction*> DimensionsPlugin::getToolbarActions() const
{
    // The toolbar holds only the measuring tools and the calibration. The scale
    // itself is always visible and selectable in the status bar, the rest
    // (show, clear, export, settings) stays in the Measure menu.
    std::vector<QAction*> result;

    for (size_t i = 0; i < m_dimensionTools.size(); ++i)
    {
        if (i != size_t(DimensionTool::Calibrate) && i != size_t(DimensionTool::ScaleRegion) && m_dimensionTools[i])
        {
            result.push_back(m_dimensionTools[i]->getAction());
        }
    }

    if (m_dynamicFillTool)
    {
        result.push_back(m_dynamicFillTool->getAction());
    }

    if (DimensionTool* calibrateTool = m_dimensionTools[DimensionTool::Calibrate])
    {
        result.push_back(calibrateTool->getAction());
    }

    if (DimensionTool* scaleRegionTool = m_dimensionTools[DimensionTool::ScaleRegion])
    {
        result.push_back(scaleRegionTool->getAction());
    }

    return result;
}

void DimensionsPlugin::drawPage(QPainter* painter,
                                pdf::PDFInteger pageIndex,
                                const pdf::PDFPrecompiledPage* compiledPage,
                                pdf::PDFTextLayoutGetter& layoutGetter,
                                const QTransform& pagePointToDevicePointMatrix,
                                const pdf::PDFColorConvertor& convertor,
                                QList<pdf::PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    const DimensionsPluginSettings& settings = getSettings();

    if (settings.isScaleRegionsShown || (m_dimensionTools[DimensionTool::ScaleRegion] && m_dimensionTools[DimensionTool::ScaleRegion]->isActive()))
    {
        drawScaleRegions(painter, pageIndex, pagePointToDevicePointMatrix, convertor);
    }

    if (!m_showDimensionsAction || !m_showDimensionsAction->isChecked() || m_dimensions.empty())
    {
        // Nothing to draw
        return;
    }

    painter->setFont(settings.font);
    painter->setRenderHint(QPainter::Antialiasing, true);

    QFontMetricsF fontMetrics(painter->font());

    for (const Dimension& dimension : m_dimensions)
    {
        if (pageIndex != dimension.getPageIndex())
        {
            continue;
        }

        switch (dimension.getType())
        {
            case Dimension::Linear:
            {
                QPointF p1 = pagePointToDevicePointMatrix.map(dimension.getPolygon().front());
                QPointF p2 = pagePointToDevicePointMatrix.map(dimension.getPolygon().back());

                // Swap so p1 is to the left of the page, before p2 (for correct determination of angle)
                if (p1.x() > p2.x())
                {
                    qSwap(p1, p2);
                }

                QLineF line(p1, p2);

                if (qFuzzyIsNull(line.length()))
                {
                    // If we have zero line, then do nothing
                    continue;
                }

                QLineF unitVectorLine = line.normalVector().unitVector();
                QPointF unitVector = unitVectorLine.p2() - unitVectorLine.p1();
                qreal extensionLineSize = pdf::PDFWidgetUtils::scaleDPI_y(painter->device(), 5);

                painter->setPen(convertor.convert(settings.textColor, false, true));
                painter->drawLine(line);

                QLineF extensionLineLeft(p1 - unitVector * extensionLineSize, p1 + unitVector * extensionLineSize);
                QLineF extensionLineRight(p2 - unitVector * extensionLineSize, p2 + unitVector * extensionLineSize);

                painter->drawLine(extensionLineLeft);
                painter->drawLine(extensionLineRight);

                QPointF textPoint = line.center();
                qreal angle = line.angle();

                QRectF textRect(-line.length() * 0.5, -fontMetrics.lineSpacing(), line.length(), fontMetrics.lineSpacing());
                QString text = getDimensionText(dimension);
                QRectF textBoundingRect;

                painter->save();
                painter->translate(textPoint);
                painter->rotate(-angle);
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip | Qt::TextDontClip, text, &textBoundingRect);
                painter->fillRect(textBoundingRect, convertor.convert(settings.backgroundColor, true, false));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text);
                painter->restore();

                break;
            }

            case Dimension::Perimeter:
            case Dimension::Area:
            {
                const bool isArea = dimension.getType() == Dimension::Type::Area;
                const std::vector<QPointF>& polygon = dimension.getPolygon();

                qreal lineSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 1);
                qreal pointSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 5);

                painter->save();
                QPen pen(settings.textColor);
                pen.setWidthF(lineSize);
                pen.setCosmetic(true);

                painter->setPen(convertor.convert(pen));
                painter->setBrush(convertor.convert(QBrush(settings.backgroundColor, isArea ? Qt::SolidPattern : Qt::DiagCrossPattern)));

                painter->setTransform(QTransform(pagePointToDevicePointMatrix), true);
                if (dimension.getCutouts().empty())
                {
                    painter->drawPolygon(polygon.data(), int(polygon.size()), Qt::OddEvenFill);
                }
                else
                {
                    painter->drawPath(getAreaPath(dimension));
                }
                painter->restore();

                QPen penPoint(convertor.convert(settings.textColor, false, true));
                penPoint.setCapStyle(Qt::RoundCap);
                penPoint.setWidthF(pointSize);
                painter->setPen(penPoint);

                QPointF centerPoint(0, 0);
                for (const QPointF& point : polygon)
                {
                    QPointF mappedPoint = pagePointToDevicePointMatrix.map(point);
                    centerPoint += mappedPoint;
                    painter->drawPoint(mappedPoint);
                }

                centerPoint *= 1.0 / qreal(polygon.size());

                QString text = getDimensionText(dimension);

                QRectF textBoundingRect;
                QRectF textRect(0, 0, fontMetrics.horizontalAdvance(text) * 2, fontMetrics.lineSpacing() * 2);
                textRect.moveCenter(centerPoint);
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip | Qt::TextDontClip, text, &textBoundingRect);
                painter->fillRect(textBoundingRect, convertor.convert(settings.backgroundColor, true, false));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text);

                break;
            }

            case Dimension::Polyline:
            {
                const std::vector<QPointF>& polygon = dimension.getPolygon();

                if (polygon.size() < 2)
                {
                    continue;
                }

                qreal lineSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 1);
                qreal pointSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 5);

                QPen pen(convertor.convert(settings.textColor, false, true));
                pen.setWidthF(lineSize);
                painter->setPen(pen);

                QPolygonF mappedPolygon;
                for (const QPointF& point : polygon)
                {
                    mappedPolygon << pagePointToDevicePointMatrix.map(point);
                }
                painter->drawPolyline(mappedPolygon);

                QPen penPoint(convertor.convert(settings.textColor, false, true));
                penPoint.setCapStyle(Qt::RoundCap);
                penPoint.setWidthF(pointSize);
                painter->setPen(penPoint);
                painter->drawPoints(mappedPolygon);

                // The value is displayed at the middle of the middle segment
                const size_t segmentIndex = (mappedPolygon.size() - 1) / 2;
                const QPointF textPoint = (mappedPolygon[segmentIndex] + mappedPolygon[segmentIndex + 1]) * 0.5;

                QString text = getDimensionText(dimension);
                QRectF textBoundingRect;
                QRectF textRect(0, 0, fontMetrics.horizontalAdvance(text) * 2, fontMetrics.lineSpacing() * 2);
                textRect.moveCenter(textPoint);
                painter->setPen(convertor.convert(settings.textColor, false, true));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text, &textBoundingRect);
                painter->fillRect(textBoundingRect, convertor.convert(settings.backgroundColor, true, false));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text);
                break;
            }

            case Dimension::Circle:
            case Dimension::Arc:
            {
                const QPainterPath path = Dimension::createCurvePath(dimension.getType(), dimension.getPolygon());
                if (path.isEmpty())
                {
                    continue;
                }

                const bool isCircle = dimension.getType() == Dimension::Circle;
                qreal lineSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 1);
                qreal pointSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 5);

                QPen pen(convertor.convert(settings.textColor, false, true));
                pen.setWidthF(lineSize);
                painter->setPen(pen);
                painter->setBrush(isCircle ? convertor.convert(QBrush(settings.backgroundColor, Qt::SolidPattern)) : QBrush(Qt::NoBrush));
                painter->drawPath(pagePointToDevicePointMatrix.map(path));
                painter->setBrush(Qt::NoBrush);

                QPolygonF definingPoints;
                for (const QPointF& point : dimension.getPolygon())
                {
                    definingPoints << pagePointToDevicePointMatrix.map(point);
                }

                if (isCircle)
                {
                    // Radius (diameter) line
                    QLineF radiusLine(definingPoints.front(), definingPoints.back());
                    if (dimension.isDiameterShown())
                    {
                        radiusLine.setP1(definingPoints.front() * 2.0 - definingPoints.back());
                    }
                    painter->drawLine(radiusLine);
                }

                QPen penPoint(convertor.convert(settings.textColor, false, true));
                penPoint.setCapStyle(Qt::RoundCap);
                penPoint.setWidthF(pointSize);
                painter->setPen(penPoint);
                painter->drawPoints(definingPoints);

                const QPointF textPoint = isCircle ? definingPoints.front() : pagePointToDevicePointMatrix.map(path.pointAtPercent(0.5));
                QString text = getDimensionText(dimension);
                QRectF textBoundingRect;
                QRectF textRect(0, 0, fontMetrics.horizontalAdvance(text) * 2, fontMetrics.lineSpacing() * 2);
                textRect.moveCenter(textPoint);
                painter->setPen(convertor.convert(settings.textColor, false, true));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text, &textBoundingRect);
                painter->fillRect(textBoundingRect, convertor.convert(settings.backgroundColor, true, false));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text);
                break;
            }

            case Dimension::Angular:
            {
                const std::vector<QPointF>& polygon = dimension.getPolygon();
                QLineF line1(pagePointToDevicePointMatrix.map(polygon[1]), pagePointToDevicePointMatrix.map(polygon.front()));
                QLineF line2(pagePointToDevicePointMatrix.map(polygon[1]), pagePointToDevicePointMatrix.map(polygon.back()));

                qreal lineSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 1);
                qreal pointSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 5);

                qreal maxLength = qMax(line1.length(), line2.length());
                line1.setLength(maxLength);
                line2.setLength(maxLength);

                QPen pen(convertor.convert(settings.textColor, false, true));
                pen.setWidthF(lineSize);
                painter->setPen(qMove(pen));

                painter->drawLine(line1);
                painter->drawLine(line2);

                qreal startAngle = line1.angle() * 16;
                qreal angleLength = dimension.getMeasuredValue() * 16;

                QRectF rect(-maxLength * 0.5, -maxLength * 0.5, maxLength, maxLength);
                rect.translate(line1.p1());
                painter->drawArc(rect, startAngle - angleLength, angleLength);

                QPen penPoint(convertor.convert(settings.textColor, false, true));
                penPoint.setCapStyle(Qt::RoundCap);
                penPoint.setWidthF(pointSize);
                painter->setPen(penPoint);

                painter->drawPoint(line1.p1());
                painter->drawPoint(line1.p2());
                painter->drawPoint(line2.p2());

                QTransform textMatrix;
                textMatrix.translate(line1.x1(), line1.y1());
                textMatrix.rotate(-line1.angle() + dimension.getMeasuredValue() * 0.5);

                QPointF textPoint = textMatrix.map(QPointF(maxLength * 0.25, 0.0));
                QString text = getDimensionText(dimension);

                QRectF textBoundingRect;
                QRectF textRect(0, 0, fontMetrics.horizontalAdvance(text) * 2, fontMetrics.lineSpacing() * 2);
                textRect.moveCenter(textPoint);
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip | Qt::TextDontClip, text, &textBoundingRect);
                painter->fillRect(textBoundingRect, convertor.convert(settings.backgroundColor, true, false));
                painter->drawText(textRect, Qt::AlignCenter | Qt::TextDontClip, text);

                break;
            }

            default:
                Q_ASSERT(false);
                break;
        }
    }
}

QString DimensionsPlugin::getDimensionText(const Dimension& dimension, bool isPerimeterOfAreaShown) const
{
    QLocale locale;
    const DimensionsPluginSettings& settings = getSettings();
    const pdf::PDFReal scaleFactor = getEffectiveScale(dimension).getScaleFactor();
    const pdf::PDFReal length = dimension.getMeasuredValue() * scaleFactor * settings.lengthUnit.scale;

    switch (dimension.getType())
    {
        case Dimension::Linear:
            return settings.lengthUnit.formatLength(length);

        case Dimension::Polyline:
            return tr("L = %1").arg(settings.lengthUnit.formatLength(length));

        case Dimension::Perimeter:
            return tr("p = %1").arg(settings.lengthUnit.formatLength(length));

        case Dimension::Area:
        {
            const QString areaText = locale.toString(dimension.getMeasuredValue() * scaleFactor * scaleFactor * settings.areaUnit.scale, 'f', settings.areaUnit.getAreaDecimals());
            if (!isPerimeterOfAreaShown || dimension.getPolygon().size() < 3)
            {
                return tr("A = %1 %2").arg(areaText, settings.areaUnit.symbol);
            }

            // Takeoff of an area needs also its perimeter (curbs, edges, trenches around it),
            // the edges of the cutouts are a part of it (curbs around the islands)
            const pdf::PDFReal userUnit = getUserUnit(dimension.getPageIndex());
            const pdf::PDFReal perimeter = Dimension::computeMeasuredValue(Dimension::Perimeter, getClosedPolygon(dimension.getPolygon()), userUnit) +
                                           Dimension::computeCutoutsPerimeter(getClosedPolygon(dimension.getPolygon()), dimension.getCutouts(), userUnit);
            return tr("A = %1 %2, P = %3").arg(areaText, settings.areaUnit.symbol, settings.lengthUnit.formatLength(perimeter * scaleFactor * settings.lengthUnit.scale));
        }

        case Dimension::Angular:
            return QString("%1 %2").arg(locale.toString(dimension.getMeasuredValue() * settings.angleUnit.scale, 'f', 2), settings.angleUnit.symbol);

        case Dimension::Circle:
        {
            // Length is the radius
            const QString areaText = locale.toString(M_PI * length * length * settings.areaUnit.scale / (settings.lengthUnit.scale * settings.lengthUnit.scale), 'f', settings.areaUnit.getAreaDecimals());
            const QString circumferenceText = settings.lengthUnit.formatLength(2.0 * M_PI * length);

            if (dimension.isDiameterShown())
            {
                return tr("D = %1, A = %2 %3, C = %4").arg(settings.lengthUnit.formatLength(2.0 * length), areaText, settings.areaUnit.symbol, circumferenceText);
            }

            return tr("R = %1, A = %2 %3, C = %4").arg(settings.lengthUnit.formatLength(length), areaText, settings.areaUnit.symbol, circumferenceText);
        }

        case Dimension::Arc:
        {
            QPointF center;
            pdf::PDFReal radius = 0.0;
            pdf::PDFReal startAngle = 0.0;
            pdf::PDFReal sweepAngle = 0.0;
            Dimension::getArcGeometry(dimension.getPolygon(), center, radius, startAngle, sweepAngle);
            const pdf::PDFReal radiusLength = radius * getUserUnit(dimension.getPageIndex()) * scaleFactor * settings.lengthUnit.scale;
            return tr("L = %1, R = %2").arg(settings.lengthUnit.formatLength(length), settings.lengthUnit.formatLength(radiusLength));
        }

        default:
            Q_ASSERT(false);
            break;
    }

    return QString();
}

QString DimensionsPlugin::getDimensionTypeName(Dimension::Type type)
{
    switch (type)
    {
        case Dimension::Linear:
            return tr("Length");

        case Dimension::Perimeter:
            return tr("Perimeter");

        case Dimension::Area:
            return tr("Area");

        case Dimension::Angular:
            return tr("Angle");

        case Dimension::Polyline:
            return tr("Polyline Length");

        case Dimension::Circle:
            return tr("Circle");

        case Dimension::Arc:
            return tr("Arc Length");

        default:
            Q_ASSERT(false);
            break;
    }

    return QString();
}

void DimensionsPlugin::onShowDimensionsTriggered()
{
    updateGraphics();
}

void DimensionsPlugin::onConvertToAnnotationsTriggered()
{
    if (m_dimensions.empty())
    {
        return;
    }

    // The measurements are removed before the conversion, so they are not drawn
    // twice - once by this plugin and once by the annotation manager
    const std::vector<Dimension> dimensions = qMove(m_dimensions);
    m_dimensions.clear();

    std::vector<Dimension> notCreated;
    const bool isSuccess = createDimensionAnnotations(dimensions, &notCreated);

    // A measurement, which could not be stored in the document, stays temporary,
    // so it is not silently lost
    m_dimensions = qMove(notCreated);
    updateActions();
    updateGraphics();

    if (!isSuccess)
    {
        QMessageBox::warning(m_widget, tr("Measurement"), tr("The measurements cannot be stored in the document as annotations."));
    }
    else if (!m_dimensions.empty())
    {
        QMessageBox::warning(m_widget, tr("Measurement"), tr("Some of the measurements could not be stored in the document as annotations. "
                                                             "They are displayed as temporary measurements."));
    }
}

void DimensionsPlugin::onClearDimensionsTriggered()
{
    m_dimensions.clear();
    updateActions();
    updateGraphics();
}

void DimensionsPlugin::onSettingsTriggered()
{
    DimensionsPluginSettings settings = getSettings();
    SettingsDialog dialog(m_widget, settings);

    if (dialog.exec() == QDialog::Accepted)
    {
        settings.areUnitsSelectedByUser = settings.areUnitsSelectedByUser ||
                                          settings.lengthUnit.id != getSettings().lengthUnit.id ||
                                          settings.areaUnit.id != getSettings().areaUnit.id;
        m_settingsStorage.setSettings(qMove(settings));

        // The dialog edits the default scale. Only a document, which has no scale
        // of its own, takes it - the calibration of the current document is kept,
        // even if it cannot be remembered (it has no identity or the scales are
        // not remembered for the documents).
        if (m_scaleSource == ScaleSource::Default)
        {
            m_scale = getDefaultScale();
        }
        else if (m_scaleSource == ScaleSource::Document && getSettings().isScaleStoredPerDocument)
        {
            // The calibration of this session is remembered, if it was just enabled
            storeDocumentScale(true);
        }

        updateScaleAction();
        m_settingsStorage.save();
        updateActions();
        updateGraphics();
    }
}

void DimensionsPlugin::onCustomScaleTriggered()
{
    const pdf::PDFInteger pageIndex = getCurrentPageIndex();

    // A sheet, which defines a single scale by itself, displays it, and the
    // entered scale overrides it
    const DimensionScale drawingScale = getSingleRawViewportScale(pageIndex);
    const DimensionScale currentScale = drawingScale.isValid() ? applyDrawingCorrection(drawingScale, getDrawingCorrection(pageIndex)).getReadable() : getScaleForDisplay(getScaleForPage(pageIndex));

    ScaleDialog dialog(m_widget, currentScale, ScaleDialog::Mode::Edit);
    execScaleDialog(dialog, pageIndex, drawingScale, false);
}

void DimensionsPlugin::onAutoScaleTriggered()
{
    if (!m_document || !m_widget)
    {
        return;
    }

    // Text layouts of Find are used, they are created only once
    std::optional<pdf::PDFTextLayoutStorage> createdStorage;
    const pdf::PDFTextLayoutStorage* storage = pdf::PDFLongOperation::getTextLayouts(m_widget->getDrawWidgetProxy(), m_widget, createdStorage);
    if (!storage)
    {
        return;
    }

    pdf::PDFSheetScale::SheetScales sheetScales = pdf::PDFSheetScale::findSheetScales(m_document, *storage);
    const QStringList sheetNames = pdf::PDFMarkupsList::getSheetNames(m_document);

    // Sheets without text (letters drawn as lines by a printer driver, scans) are read by OCR,
    // also when a few words were added to them later (a date stamp, a digital signature)
    std::vector<pdf::PDFInteger> pagesWithoutText;
    std::vector<bool> hasText(sheetScales.size(), true);
    for (size_t i = 0; i < sheetScales.size(); ++i)
    {
        const pdf::PDFInteger pageIndex = pdf::PDFInteger(i);
        hasText[i] = i < storage->getCount() && !AutoScaleDialog::isTextMissing(storage->getTextLayout(pageIndex));
        if (!hasText[i] && !sheetScales[i].proposed && !sheetScales[i].isNotToScale && !getSingleRawViewportScale(pageIndex).isValid())
        {
            pagesWithoutText.push_back(pageIndex);
        }
    }

    QString recognitionMessage;
    if (!pagesWithoutText.empty())
    {
        const AutoScaleDialog::RecognitionResult recognition = AutoScaleDialog::recognizeSheetsWithoutText(m_widget, m_document, pagesWithoutText, sheetScales);
        if (recognition.cancelled)
        {
            recognitionMessage = tr("Reading of the sheets without text by OCR was stopped.");
        }
        else if (!recognition.errorMessage.isEmpty())
        {
            recognitionMessage = tr("%n sheet(s) have no text or only a few words (the letters are drawn as lines) and could not be read by OCR: %1", nullptr, int(pagesWithoutText.size())).arg(recognition.errorMessage);
        }
        else
        {
            recognitionMessage = tr("%n sheet(s) have no text or only a few words (the letters are drawn as lines), their title blocks were read by OCR.", nullptr, recognition.recognizedSheets);
        }
    }

    std::vector<AutoScaleDialog::Sheet> sheets;
    for (size_t i = 0; i < sheetScales.size(); ++i)
    {
        const pdf::PDFInteger pageIndex = pdf::PDFInteger(i);

        AutoScaleDialog::Sheet sheet;
        sheet.pageIndex = pageIndex;
        sheet.name = (i < size_t(sheetNames.size())) ? sheetNames[i] : QString();
        sheet.scale = sheetScales[i];
        sheet.hasText = hasText[i];

        const DimensionScale drawingScale = getSingleRawViewportScale(pageIndex);
        sheet.hasDrawingScale = drawingScale.isValid();
        if (sheet.hasDrawingScale)
        {
            sheet.currentScale = applyDrawingCorrection(drawingScale, getDrawingCorrection(pageIndex)).getReadable();
            sheet.isCurrentScaleSet = true;
        }
        else
        {
            ScaleSource source = ScaleSource::Default;
            sheet.currentScale = getScaleForDisplay(getScaleForPage(pageIndex, &source));
            sheet.isCurrentScaleSet = source != ScaleSource::Default;
            sheet.isCurrentScaleOfSheet = source == ScaleSource::Sheet;
        }

        if (sheet.name == QString::number(i + 1))
        {
            sheet.name.clear();
        }
        sheets.push_back(std::move(sheet));
    }

    AutoScaleDialog dialog(m_widget, std::move(sheets));
    dialog.setRecognitionMessage(recognitionMessage);
    pdf::PDFDrawWidgetProxy* proxy = m_widget->getDrawWidgetProxy();
    connect(&dialog, &AutoScaleDialog::pageSelected, this, [proxy](pdf::PDFInteger pageIndex) { proxy->goToPage(pageIndex); });
    if (dialog.exec() == QDialog::Accepted)
    {
        applySheetScales(dialog.getChosenScales());
    }
}

void DimensionsPlugin::applySheetScales(const std::vector<std::pair<pdf::PDFInteger, DimensionScale>>& scales)
{
    if (scales.empty())
    {
        return;
    }

    const std::vector<MeasurementAnnotation> annotations = getMeasurementAnnotations();

    for (const auto& [pageIndex, scale] : scales)
    {
        const QString pageKey = getPageKey(pageIndex);
        if (pageKey.isEmpty() || !scale.isValid())
        {
            continue;
        }

        SheetScale& pageScale = m_pageScales[pageKey];
        pageScale.scale = scale;

        // The scale of the note overrides the scale of the drawing (a sheet printed at another size)
        const DimensionScale drawingScale = getSingleRawViewportScale(pageIndex);
        if (drawingScale.isValid() && drawingScale.getScaleFactor() > 0.0)
        {
            pageScale.drawingCorrection = scale.getScaleFactor() / drawingScale.getScaleFactor();
            if (qAbs(pageScale.drawingCorrection - 1.0) < 1e-9)
            {
                pageScale.drawingCorrection = 1.0;
            }
        }

        if (getSettings().isScaleStoredPerDocument)
        {
            m_settingsStorage.setPageScale(m_documentIdentity, pageKey, pageScale);
        }
    }

    m_settingsStorage.save();

    updateDimensionScales();
    updateScaleAction();
    updateGraphics();

    offerMeasurementAnnotationsUpdate(annotations);
}

void DimensionsPlugin::execScaleDialog(ScaleDialog& dialog, pdf::PDFInteger pageIndex, const DimensionScale& drawingScale, bool isCalibration)
{
    if (m_document && m_document->getCatalog()->getPageCount() > 1 && pageIndex >= 0)
    {
        // The user decides, whether the sheet is an exception, or whether
        // the whole set is drawn in this scale
        dialog.setApplyToSheetChoice(getSettings().isScaleAppliedPerSheet || findPageScale(pageIndex), int(pageIndex + 1));
    }

    if (dialog.exec() == QDialog::Accepted)
    {
        DimensionScale scale = dialog.getScale();

        if (scale.isValid())
        {
            if (!scale.getName().isEmpty())
            {
                m_settingsStorage.addPreset(scale);
            }

            if (isCalibration && scale.getName().isEmpty())
            {
                // The calibrated scale is defined by the picked distance (216 pt = 45 ft),
                // it is displayed as people read it (1 in = 15 ft)
                scale = scale.getReadable();
            }

            setScale(scale, dialog.isAppliedToThisSheetOnly(), pageIndex, drawingScale);
        }
    }
}

void DimensionsPlugin::onManagePresetsTriggered()
{
    ScalePresetsDialog dialog(m_widget, m_settingsStorage.getPresets());

    if (dialog.exec() == QDialog::Accepted)
    {
        m_settingsStorage.setPresets(dialog.getPresets());
        m_settingsStorage.save();
    }
}

void DimensionsPlugin::onCalibrationLinePicked(pdf::PDFInteger pageIndex, std::vector<QPointF> points, pdf::PDFReal measuredLength)
{
    if (DimensionTool* calibrateTool = m_dimensionTools[DimensionTool::Calibrate])
    {
        // Calibration is a single operation, the tool is not needed anymore
        calibrateTool->setActive(false);
    }

    if (measuredLength <= 0.0)
    {
        QMessageBox::warning(m_widget, tr("Calibrate Scale"), tr("The picked line has a zero length, the scale cannot be calculated."));
        return;
    }

    // If the line lies in a part of the drawing, which defines its own scale,
    // then the calibration corrects that scale (for example a sheet printed at
    // the half size), otherwise it sets the scale of the sheet
    const QPointF lineCenter = points.empty() ? QPointF() : (points.front() + points.back()) * 0.5;

    // A line in a scale region of the user calibrates only that region
    if (const std::optional<ScaleRegion> region = points.empty() ? std::nullopt : getScaleRegionAt(pageIndex, lineCenter))
    {
        ScaleDialog dialog(m_widget, measuredLength, region->scale);
        dialog.setRegionName(region->name);
        if (dialog.exec() == QDialog::Accepted && dialog.getScale().isValid())
        {
            DimensionScale scale = dialog.getScale();
            if (!scale.getName().isEmpty())
            {
                m_settingsStorage.addPreset(scale);
                m_settingsStorage.save();
            }
            else
            {
                // The calibrated scale is displayed as people read it (1 in = 15 ft)
                scale = scale.getReadable();
            }

            writeScaleRegion(pageIndex, region->index, region->rectangle, dialog.getRegionName(), scale);
        }
        return;
    }
    const DimensionScale drawingScale = points.empty() ? DimensionScale() : getRawScaleFromViewport(pageIndex, lineCenter);

    DimensionScale currentScale = drawingScale.isValid() ? applyDrawingCorrection(drawingScale, getDrawingCorrection(pageIndex)).getReadable() : getScaleForPage(pageIndex);
    if (currentScale.getRealUnitId() == currentScale.getPaperUnitId())
    {
        // A scale like 1 mm = 1 mm says nothing about the units of the drawing,
        // so the real distance is offered in the units of the measurements
        const QByteArray realUnitId = getSettings().lengthUnit.isFeetAndInches() ? QByteArray("ft") : getSettings().lengthUnit.id;
        currentScale = DimensionScale(currentScale.getPaperValue(), realUnitId == "ft" ? QByteArray("in") : currentScale.getPaperUnitId(), 1.0, realUnitId);
    }

    ScaleDialog dialog(m_widget, measuredLength, currentScale);
    execScaleDialog(dialog, pageIndex, drawingScale, true);
}

void DimensionsPlugin::onScaleMenuAboutToShow()
{
    m_scaleMenu->clear();

    QAction* currentScaleAction = m_scaleMenu->addAction(getCurrentScaleText());
    currentScaleAction->setEnabled(false);
    m_scaleMenu->addSeparator();

    const pdf::PDFInteger pageIndex = getCurrentPageIndex();
    const DimensionScale drawingScale = getSingleRawViewportScale(pageIndex);
    const DimensionScale currentScale = drawingScale.isValid() ? applyDrawingCorrection(drawingScale, getDrawingCorrection(pageIndex)) : getScaleForPage(pageIndex);

    // Reading or calibrating the scale is offered before the long list of the presets
    m_scaleMenu->addAction(m_autoScaleAction);
    if (DimensionTool* calibrateTool = m_dimensionTools[DimensionTool::Calibrate])
    {
        m_scaleMenu->addAction(calibrateTool->getAction());
    }
    QAction* customScaleAction = m_scaleMenu->addAction(tr("&Custom Scale..."));
    connect(customScaleAction, &QAction::triggered, this, &DimensionsPlugin::onCustomScaleTriggered);

    // Measurements drawn before the scale was set, which were not measured again
    std::vector<MeasurementAnnotation> outdatedMeasurements = getMeasurementsWithOtherScale();
    if (!outdatedMeasurements.empty())
    {
        QAction* measureAgainAction = m_scaleMenu->addAction(tr("Measure Again with the Current Scale (%1)").arg(outdatedMeasurements.size()));
        measureAgainAction->setObjectName("dimensiontool_MeasureAgainAction");
        measureAgainAction->setToolTip(tr("%n measurement(s) of this document were not made with the scale of their sheet, their values are computed again", nullptr, int(outdatedMeasurements.size())));
        connect(measureAgainAction, &QAction::triggered, this, [this, measurements = qMove(outdatedMeasurements)]() { updateMeasurementAnnotations(measurements); });
    }
    m_scaleMenu->addSeparator();

    // Presets in the units of the measurements are the first ones
    std::vector<DimensionScale> presets(m_settingsStorage.getPresets().cbegin(), m_settingsStorage.getPresets().cend());
    const QByteArray measurementUnitId = getSettings().lengthUnit.isFeetAndInches() ? QByteArray("ft") : getSettings().lengthUnit.id;
    const bool isMeasurementImperial = DimensionScale(1.0, "in", 1.0, measurementUnitId).isImperial();
    std::stable_partition(presets.begin(), presets.end(), [isMeasurementImperial](const DimensionScale& preset) { return preset.isImperial() == isMeasurementImperial; });

    ScaleSource scaleSource = ScaleSource::Default;
    getScaleForPage(pageIndex, &scaleSource);
    const bool isScaleSet = drawingScale.isValid() || scaleSource != ScaleSource::Default;

    for (const DimensionScale& preset : presets)
    {
        QAction* action = m_scaleMenu->addAction(preset.getDisplayName());
        action->setCheckable(true);
        action->setToolTip(preset.getDescription().isEmpty() ? preset.getRatioText()
                                                             : QString("%1 (%2)").arg(preset.getRatioText(), preset.getDescription()));

        // The name of the preset is not a part of the scale itself, so only
        // the ratio is compared here
        action->setChecked(isScaleSet && qFuzzyCompare(preset.getScaleFactor(), currentScale.getScaleFactor()));

        connect(action, &QAction::triggered, this, [this, preset, pageIndex, drawingScale]() { setScale(preset, getSettings().isScaleAppliedPerSheet, pageIndex, drawingScale); });
    }

    QAction* managePresetsAction = m_scaleMenu->addAction(tr("&Manage Presets..."));
    connect(managePresetsAction, &QAction::triggered, this, &DimensionsPlugin::onManagePresetsTriggered);
    m_scaleMenu->addSeparator();

    if (DimensionTool* scaleRegionTool = m_dimensionTools[DimensionTool::ScaleRegion])
    {
        m_scaleMenu->addAction(scaleRegionTool->getAction());
    }

    // Scale regions of the sheet can be changed or removed here
    for (const ScaleRegion& region : getScaleRegions(pageIndex))
    {
        QMenu* regionMenu = m_scaleMenu->addMenu(tr("Region %1: %2").arg(region.name.isEmpty() ? tr("(unnamed)") : region.name,
                                                                         region.scale.isValid() ? region.scale.getDisplayName() : tr("no scale")));
        regionMenu->setObjectName("dimensiontool_ScaleRegionMenu");

        QAction* changeScaleAction = regionMenu->addAction(tr("Change Scale..."));
        connect(changeScaleAction, &QAction::triggered, this, [this, pageIndex, region]()
        {
            ScaleDialog dialog(m_widget, region.scale.isValid() ? region.scale : getScaleForPage(pageIndex), ScaleDialog::Mode::Edit);
            dialog.setRegionName(region.name);
            if (dialog.exec() == QDialog::Accepted && dialog.getScale().isValid())
            {
                const DimensionScale scale = dialog.getScale();
                if (!scale.getName().isEmpty())
                {
                    m_settingsStorage.addPreset(scale);
                    m_settingsStorage.save();
                }
                writeScaleRegion(pageIndex, region.index, region.rectangle, dialog.getRegionName(), scale);
            }
        });

        QAction* renameAction = regionMenu->addAction(tr("Rename..."));
        connect(renameAction, &QAction::triggered, this, [this, pageIndex, region]()
        {
            bool ok = false;
            const QString name = QInputDialog::getText(m_widget, tr("Rename Scale Region"), tr("Name"), QLineEdit::Normal, region.name, &ok).trimmed();
            if (ok && name != region.name)
            {
                writeScaleRegion(pageIndex, region.index, region.rectangle, name, region.scale);
            }
        });

        QAction* removeAction = regionMenu->addAction(tr("Remove"));
        connect(removeAction, &QAction::triggered, this, [this, pageIndex, region]() { removeScaleRegion(pageIndex, region.index); });
    }

    m_scaleMenu->addAction(m_scalePerSheetAction);
    m_scaleMenu->addAction(m_snapToDrawingAction);
    m_scaleMenu->addAction(m_showScaleRegionsAction);

    const QString pageKey = getPageKey(pageIndex);
    if (findPageScale(pageIndex))
    {
        QAction* resetSheetScaleAction = m_scaleMenu->addAction(tr("Use the Scale of the Whole Document on This Sheet"));
        connect(resetSheetScaleAction, &QAction::triggered, this, [this, pageKey]()
        {
            const std::vector<MeasurementAnnotation> annotations = getMeasurementAnnotations();
            m_pageScales.erase(pageKey);
            m_settingsStorage.setPageScale(m_documentIdentity, pageKey, SheetScale());
            m_settingsStorage.save();
            updateDimensionScales();
            updateScaleAction();
            updateGraphics();
            offerMeasurementAnnotationsUpdate(annotations);
        });
    }

    if (m_drawingCorrection > 0.0 && !findPageScale(pageIndex) && getSingleRawViewportScale(pageIndex).isValid())
    {
        QAction* resetCorrectionAction = m_scaleMenu->addAction(tr("Use the Scales Defined by the Drawing"));
        resetCorrectionAction->setToolTip(tr("Removes the calibration of the scales defined by the drawings of this document"));
        connect(resetCorrectionAction, &QAction::triggered, this, [this]()
        {
            const std::vector<MeasurementAnnotation> annotations = getMeasurementAnnotations();
            m_drawingCorrection = 0.0;
            storeDocumentScale(true);
            m_settingsStorage.save();
            updateDimensionScales();
            updateScaleAction();
            updateGraphics();
            offerMeasurementAnnotationsUpdate(annotations);
        });
    }
}

void DimensionsPlugin::onExportTriggered()
{
    std::vector<QStringList> rows;
    const QLocale locale;

    for (const Dimension& dimension : m_dimensions)
    {
        double value = 0.0;
        QString unit;
        const bool hasValue = Dimension::splitMeasurementText(getDimensionText(dimension), locale, value, unit);

        rows.push_back(QStringList() << QString::number(dimension.getPageIndex() + 1)
                                     << getDimensionTypeName(dimension.getType())
                                     << (hasValue ? QString::number(value, 'g', 12) : QString())
                                     << unit
                                     << getDimensionText(dimension)
                                     << getEffectiveScale(dimension).getDisplayName());
    }

    std::vector<QStringList> annotationRows = getAnnotationExportRows();
    rows.insert(rows.end(), annotationRows.begin(), annotationRows.end());

    if (rows.empty())
    {
        QMessageBox::information(m_widget, tr("Export Measurements"), tr("The document does not contain any measurement."));
        return;
    }

    // The file is offered next to the document, named after it
    QString defaultFileName;
    const QString documentFileName = m_dataExchangeInterface ? m_dataExchangeInterface->getOriginalFileName() : QString();
    if (!documentFileName.isEmpty())
    {
        const QFileInfo documentFileInfo(documentFileName);
        defaultFileName = documentFileInfo.dir().filePath(tr("%1 - measurements.csv").arg(documentFileInfo.completeBaseName()));
    }

    QString fileName = QFileDialog::getSaveFileName(m_widget, tr("Export Measurements"), defaultFileName, tr("Comma separated values (*.csv)"));

    if (fileName.isEmpty())
    {
        return;
    }

    QFile file(fileName);

    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        QMessageBox::critical(m_widget, tr("Export Measurements"), tr("File '%1' cannot be opened for writing.").arg(fileName));
        return;
    }

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream.setGenerateByteOrderMark(true);

    // Separator and decimal point of the spreadsheets of this system (Excel in
    // the locales with the decimal comma expects a semicolon and the decimal
    // comma), with CRLF line endings and plain numbers, so the file opens
    // in columns in a spreadsheet and the values can be summed
    const QChar separator = pdf::PDFSysUtils::getSystemListSeparator();
    const QString decimalPoint = QLocale::system().decimalPoint();

    QStringList header;
    header << escapeCsvField(tr("Page"));
    header << escapeCsvField(tr("Type"));
    header << escapeCsvField(tr("Value"));
    header << escapeCsvField(tr("Unit"));
    header << escapeCsvField(tr("Measurement"));
    header << escapeCsvField(tr("Scale"));
    stream << header.join(separator) << "\r\n";

    for (const QStringList& row : rows)
    {
        QStringList escapedRow;
        escapedRow << escapeCsvField(row[0]);
        escapedRow << escapeCsvField(row[1]);
        QString valueText = row[2];
        valueText.replace(QChar('.'), decimalPoint);
        escapedRow << escapeCsvField(valueText);
        escapedRow << escapeCsvField(row[3]);
        escapedRow << escapeCsvField(row[4]);
        escapedRow << escapeCsvField(row[5]);
        stream << escapedRow.join(separator) << "\r\n";
    }

    file.close();
}

std::vector<QStringList> DimensionsPlugin::getAnnotationExportRows() const
{
    std::vector<QStringList> rows;
    const QLocale locale;

    if (!m_document)
    {
        return rows;
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFCatalog* catalog = m_document->getCatalog();

    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        const pdf::PDFPage* page = catalog->getPage(pageIndex);

        for (const pdf::PDFObjectReference& reference : page->getAnnotations())
        {
            pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(&storage, reference);

            if (!annotation)
            {
                continue;
            }

            pdf::PDFObject measureObject;

            if (const pdf::PDFLineAnnotation* lineAnnotation = dynamic_cast<const pdf::PDFLineAnnotation*>(annotation.data()))
            {
                if (lineAnnotation->getIntent() != pdf::PDFLineAnnotation::Intent::Dimension)
                {
                    continue;
                }

                measureObject = lineAnnotation->getMeasureDictionary();
            }
            else if (const pdf::PDFPolygonalGeometryAnnotation* polygonalAnnotation = dynamic_cast<const pdf::PDFPolygonalGeometryAnnotation*>(annotation.data()))
            {
                if (polygonalAnnotation->getIntent() != pdf::PDFPolygonalGeometryAnnotation::Intent::Dimension)
                {
                    continue;
                }

                measureObject = polygonalAnnotation->getMeasure();
            }
            else
            {
                continue;
            }

            const pdf::PDFMeasure measure = pdf::PDFMeasure::parse(&storage, measureObject);

            QString type;
            if (const pdf::PDFMarkupAnnotation* markupAnnotation = annotation->asMarkupAnnotation())
            {
                // The type of the measurement is stored in the subject
                // of the annotation, when it is created by this plugin
                type = markupAnnotation->getSubject();
            }

            double value = 0.0;
            QString unit;
            const bool hasValue = Dimension::getMeasurementValue(annotation.data(), measure, type == getDimensionTypeName(Dimension::Perimeter), locale, value, unit);

            rows.push_back(QStringList() << QString::number(qint64(pageIndex) + 1)
                                         << type
                                         << (hasValue ? QString::number(value, 'g', 12) : QString())
                                         << unit
                                         << annotation->getContents()
                                         << measure.getScaleRatio());
        }
    }

    return rows;
}

void DimensionsPlugin::createJoistGridController()
{
    auto scaleFunction = [this](pdf::PDFInteger pageIndex, const QPointF& point)
    {
        JoistGridController::ScaleInfo info;
        const DimensionsPluginSettings& settings = getSettings();
        ScaleSource source = ScaleSource::Default;
        const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);
        info.realPerPageUnit = getUserUnit(pageIndex) * scale.getScaleFactor() * settings.lengthUnit.scale;
        info.unitSymbol = settings.lengthUnit.isFeetAndInches() ? tr("ft") : settings.lengthUnit.symbol;
        info.scaleText = getScaleForDisplay(scale).getRatioText();
        if (source == ScaleSource::Default)
        {
            info.scaleText = tr("%1 (the sheet is not calibrated)").arg(info.scaleText);
        }
        return info;
    };

    m_joistGridController = new JoistGridController(m_widget, scaleFunction, this);
}

DimensionUnit DimensionsPlugin::getElevationUnit(const DimensionUnit& lengthUnit)
{
    const bool isMetric = lengthUnit.id == "mm" || lengthUnit.id == "cm" || lengthUnit.id == "m" || lengthUnit.id == "km";
    const DimensionUnit unit = DimensionUnit::getLengthUnit(isMetric ? "m" : "ft");
    return unit.isValid() ? unit : lengthUnit;
}

void DimensionsPlugin::createEarthworkController()
{
    auto scaleFunction = [this](pdf::PDFInteger pageIndex, const QPointF& point)
    {
        EarthworkController::ScaleInfo info;
        ScaleSource source = ScaleSource::Default;
        const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);

        // Elevations of a site plan are feet (meters on metric sheets), whatever unit is chosen
        // for the lengths: a spot elevation 102.5 is not 102.5 inches, when lengths are shown in inches
        const DimensionUnit elevationUnit = getElevationUnit(getSettings().lengthUnit);
        info.realPerPageUnit = getUserUnit(pageIndex) * scale.getScaleFactor() * elevationUnit.scale;
        info.unitSymbol = elevationUnit.symbol;
        info.scaleText = getScaleForDisplay(scale).getRatioText();
        if (source == ScaleSource::Default)
        {
            info.scaleText = tr("%1 (the sheet is not calibrated)").arg(info.scaleText);
        }
        return info;
    };

    m_earthworkController = new EarthworkController(m_widget, scaleFunction, this);
}

void DimensionsPlugin::createMarkupShapeController()
{
    auto scaleFunction = [this](pdf::PDFInteger pageIndex, const QPointF& point)
    {
        MarkupShapeController::ScaleInfo info;
        const DimensionsPluginSettings& settings = getSettings();
        ScaleSource source = ScaleSource::Default;
        const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);
        info.realPerPageUnit = getUserUnit(pageIndex) * scale.getScaleFactor() * settings.lengthUnit.scale;
        info.unitSymbol = settings.lengthUnit.isFeetAndInches() ? tr("ft") : settings.lengthUnit.symbol;
        info.scaleText = getScaleForDisplay(scale).getRatioText();
        if (source == ScaleSource::Default)
        {
            info.scaleText = tr("%1 (the sheet is not calibrated)").arg(info.scaleText);
        }
        return info;
    };

    auto measurementFunction = [this](pdf::PDFInteger pageIndex, pdf::PDFMarkupShapes::Target target, const std::vector<QPointF>& points)
    {
        return createShapeMeasurement(pageIndex, target, points);
    };

    // Subjects given to the markups by default, they are replaced by the subject of the measurement
    QStringList genericSubjects = { "Line", "Arrow", "Polyline", "PolyLine", "Polygon", "Square", "Rectangle", "Cloud",
                                    "Length", "Perimeter", "Area", "Polyline Length", "Polygon Area", "Rectangle Area", "Distance" };
    for (Dimension::Type type : { Dimension::Linear, Dimension::Perimeter, Dimension::Area, Dimension::Angular, Dimension::Polyline })
    {
        genericSubjects << getDimensionTypeName(type);
    }

    m_markupShapeController = new MarkupShapeController(m_widget, scaleFunction, measurementFunction, genericSubjects, this);
    m_markupShapeController->setLineFunctions([this](pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea)
    {
        const Dimension dimension = createShapeDimension(pageIndex, points, isArea);
        if (dimension.getPolygon().empty())
        {
            return false;
        }

        onDimensionCreated(dimension);
        return true;
    },
    [this](pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea)
    {
        return getDimensionText(createShapeDimension(pageIndex, points, isArea));
    });
}

void DimensionsPlugin::createAutoTakeoffController()
{
    auto scaleFunction = [this](pdf::PDFInteger pageIndex, const QPointF& point)
    {
        AutoTakeoffController::ScaleInfo info;
        const DimensionsPluginSettings& settings = getSettings();
        ScaleSource source = ScaleSource::Default;
        const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);
        const pdf::PDFReal userUnit = getUserUnit(pageIndex);
        const pdf::PDFReal scaleFactor = scale.getScaleFactor();
        info.realPerPageUnit = userUnit * scaleFactor * settings.lengthUnit.scale;
        info.areaPerPageUnit = userUnit * userUnit * scaleFactor * scaleFactor * settings.areaUnit.scale;
        info.lengthSymbol = settings.lengthUnit.isFeetAndInches() ? tr("ft") : settings.lengthUnit.symbol;
        info.areaSymbol = settings.areaUnit.symbol;
        info.isCalibrated = source != ScaleSource::Default;
        return info;
    };

    auto createFunction = [this](const std::vector<AutoTakeoffController::Markup>& markups, const pdf::PDFTakeoffItemLibrary& library)
    {
        return createAutoTakeoffMarkups(markups, library);
    };

    m_autoTakeoffController = new AutoTakeoffController(m_widget, scaleFunction, createFunction, [this]() { return getCurrentPageIndex(); }, this);
}

std::vector<pdf::PDFObjectReference> DimensionsPlugin::createAutoTakeoffMarkups(const std::vector<AutoTakeoffController::Markup>& markups, const pdf::PDFTakeoffItemLibrary& library)
{
    std::vector<pdf::PDFObjectReference> result;
    if (markups.empty() || !canCreateAnnotations())
    {
        return result;
    }

    const pdf::PDFCatalog* catalog = m_document->getCatalog();

    // All the markups are created in a single modification, so they are a single
    // step in the undo history of the document
    pdf::PDFDocumentModifier modifier(m_document);
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();

    std::map<QString, std::vector<pdf::PDFObjectReference>> annotationsOfItems;
    for (const AutoTakeoffController::Markup& markup : markups)
    {
        const pdf::PDFInteger pageIndex = markup.pageIndex;
        if (pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount() || markup.points.size() < (markup.isArea ? 3 : 2))
        {
            continue;
        }

        const pdf::PDFReal userUnit = getUserUnit(pageIndex);
        Dimension dimension;
        if (markup.isArea)
        {
            const std::vector<QPointF> outline = getClosedPolygon(markup.points);
            std::vector<std::vector<QPointF>> cutouts;
            for (const std::vector<QPointF>& hole : markup.holes)
            {
                if (hole.size() >= 3)
                {
                    cutouts.push_back(getClosedPolygon(hole));
                }
            }

            const pdf::PDFReal area = Dimension::computeMeasuredValue(Dimension::Area, outline, userUnit) - Dimension::computeCutoutsArea(outline, cutouts, userUnit);
            dimension = Dimension(Dimension::Area, pageIndex, qMax(area, 0.0), outline);
            dimension.setCutouts(qMove(cutouts));
        }
        else
        {
            const Dimension::Type type = markup.points.size() == 2 ? Dimension::Linear : Dimension::Polyline;
            dimension = Dimension(type, pageIndex, Dimension::computeMeasuredValue(type, markup.points, userUnit), markup.points);
        }

        dimension.setScale(getScaleFromViewport(pageIndex, dimension.getPolygon().front()));

        m_lastCreatedAnnotation = pdf::PDFObjectReference();
        if (createDimensionAnnotation(builder, dimension) && m_lastCreatedAnnotation.isValid())
        {
            result.push_back(m_lastCreatedAnnotation);
            annotationsOfItems[markup.itemId].push_back(m_lastCreatedAnnotation);
        }
    }

    if (result.empty())
    {
        return result;
    }

    // The takeoff items read the annotations from the document, so they are
    // assigned in the document with the created annotations
    pdf::PDFDocument createdDocument = builder->build();
    for (const auto& [itemId, annotations] : annotationsOfItems)
    {
        if (const pdf::PDFTakeoffItem* item = library.findItem(itemId))
        {
            pdf::PDFTakeoffItems::assignItem(builder, &createdDocument, annotations, *item);
        }
    }

    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return {};
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    return result;
}

Dimension DimensionsPlugin::createShapeDimension(pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea) const
{
    if (points.size() < (isArea ? 3 : 2))
    {
        return Dimension();
    }

    const Dimension::Type type = isArea ? Dimension::Area : (points.size() == 2 ? Dimension::Linear : Dimension::Polyline);
    const std::vector<QPointF> polygon = isArea ? getClosedPolygon(points) : points;
    Dimension dimension(type, pageIndex, Dimension::computeMeasuredValue(type, polygon, getUserUnit(pageIndex)), polygon);
    dimension.setScale(getScaleFromViewport(pageIndex, polygon.front()));
    return dimension;
}

pdf::PDFMarkupShapes::Measurement DimensionsPlugin::createShapeMeasurement(pdf::PDFInteger pageIndex, pdf::PDFMarkupShapes::Target target, const std::vector<QPointF>& points) const
{
    pdf::PDFMarkupShapes::Measurement measurement;
    const Dimension dimension = createShapeDimension(pageIndex, points, target == pdf::PDFMarkupShapes::Target::AreaMeasurement);
    if (dimension.getPolygon().empty())
    {
        return measurement;
    }

    measurement.measure = createMeasureDictionary(dimension);
    measurement.contents = getDimensionText(dimension);
    measurement.subject = getDimensionTypeName(dimension.getType());
    return measurement;
}

void DimensionsPlugin::onDimensionCreated(Dimension dimension)
{
    if (!dimension.getPolygon().empty())
    {
        // If the measurement lies in a viewport, which defines its own measure,
        // then the scale of the viewport applies and the scale selected by the
        // user is ignored for this measurement. A measurement, which crosses
        // the border of a viewport, belongs to the viewport of its first point.
        dimension.setScale(getScaleFromViewport(dimension.getPageIndex(), dimension.getPolygon().front()));
    }

    storeDimension(qMove(dimension));
}

void DimensionsPlugin::onDynamicFillDimensionCreated(Dimension dimension, QPointF scalePoint)
{
    // The boundary of a filled area can lie on the border of a viewport, so the
    // scale is taken at the point clicked inside of the area
    const DimensionScale scale = getScaleFromViewport(dimension.getPageIndex(), scalePoint);

    // When the scale is changed, it is looked up at the first point of the measurement,
    // so the boundary starts at a point, which has the scale of the clicked point
    std::vector<QPointF> polygon = dimension.getPolygon();
    if (polygon.size() > 3 && polygon.front() == polygon.back())
    {
        polygon.pop_back();
        auto hasSameScale = [this, &scale, &dimension](const QPointF& point)
        {
            const DimensionScale pointScale = getScaleFromViewport(dimension.getPageIndex(), point);
            return pointScale.isValid() == scale.isValid() && (!scale.isValid() || qFuzzyCompare(pointScale.getScaleFactor(), scale.getScaleFactor()));
        };

        auto it = std::find_if(polygon.begin(), polygon.end(), hasSameScale);
        if (it != polygon.begin() && it != polygon.end())
        {
            std::rotate(polygon.begin(), it, polygon.end());
            polygon.push_back(polygon.front());

            std::vector<std::vector<QPointF>> cutouts = dimension.getCutouts();
            dimension = Dimension(dimension.getType(), dimension.getPageIndex(), dimension.getMeasuredValue(), qMove(polygon));
            dimension.setCutouts(qMove(cutouts));
        }
    }

    dimension.setScale(scale);
    storeDimension(qMove(dimension));
}

void DimensionsPlugin::storeDimension(Dimension dimension)
{
    if (getSettings().storageMode == DimensionsPluginSettings::StorageMode::Annotations)
    {
        if (createDimensionAnnotations({ dimension }))
        {
            // The measurement is a part of the document now, it is drawn
            // by the annotation manager and not by this plugin
            return;
        }

        QMessageBox::warning(m_widget, tr("Measurement"), tr("The measurement cannot be stored in the document as an annotation. "
                                                             "It is displayed as a temporary measurement instead."));
    }

    m_dimensions.emplace_back(qMove(dimension));
    updateActions();
    updateGraphics();
}

bool DimensionsPlugin::canCreateAnnotations() const
{
    return m_document && m_document->getStorage().getSecurityHandler()->isAllowed(pdf::PDFSecurityHandler::Permission::ModifyInteractiveItems);
}

bool DimensionsPlugin::createDimensionAnnotations(const std::vector<Dimension>& dimensions, std::vector<Dimension>* notCreated)
{
    if (notCreated)
    {
        notCreated->clear();
    }

    if (dimensions.empty())
    {
        return false;
    }

    if (!canCreateAnnotations())
    {
        if (notCreated)
        {
            *notCreated = dimensions;
        }

        return false;
    }

    // All the measurements are written in a single modification, so the whole
    // conversion is a single step in the undo history of the document
    pdf::PDFDocumentModifier modifier(m_document);
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();

    size_t createdAnnotations = 0;
    for (const Dimension& dimension : dimensions)
    {
        if (createDimensionAnnotation(builder, dimension))
        {
            ++createdAnnotations;
        }
        else if (notCreated)
        {
            notCreated->push_back(dimension);
        }
    }

    if (createdAnnotations > 0)
    {
        modifier.markAnnotationsChanged();
    }

    if (createdAnnotations == 0 || !modifier.finalize())
    {
        if (notCreated)
        {
            *notCreated = dimensions;
        }

        return false;
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    return true;
}

bool DimensionsPlugin::createDimensionAnnotation(pdf::PDFDocumentBuilder* builder, const Dimension& dimension)
{
    const pdf::PDFCatalog* catalog = m_document->getCatalog();
    const pdf::PDFInteger pageIndex = dimension.getPageIndex();

    if (pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return false;
    }

    const pdf::PDFPage* page = catalog->getPage(size_t(pageIndex));

    const DimensionsPluginSettings& settings = getSettings();
    const QString author = pdf::PDFAuthorSettings::getAuthorName();
    const QString subject = getDimensionTypeName(dimension.getType());
    const QString contents = getDimensionText(dimension);
    const pdf::PDFObjectReference pageReference = page->getPageReference();
    const std::vector<QPointF>& polygon = dimension.getPolygon();

    // The measurements must be visible on a dense plan. The width is also
    // deliberately not 1.0 - the PDF engine of Qt, which creates the appearance
    // streams, draws the lines of the width exactly 1.0 as hairlines (0.1 pt).
    constexpr pdf::PDFReal lineWidth = 1.5;

    // The interior color of an annotation is a plain color array without an alpha
    // channel. The transparency of the background color is therefore expressed
    // by the filling opacity of the annotation, see below.
    const bool isFilled = settings.backgroundColor.isValid() && settings.backgroundColor.alphaF() > 0.0;
    const QColor fillColor = isFilled ? settings.backgroundColor : QColor();

    QPolygonF annotationPolygon;
    for (const QPointF& point : polygon)
    {
        annotationPolygon << point;
    }

    const bool isClosed = dimension.getType() == Dimension::Perimeter || dimension.getType() == Dimension::Area;
    if (isClosed && annotationPolygon.size() > 2 && annotationPolygon.front() == annotationPolygon.back())
    {
        // Vertices of a polygon annotation are implicitly closed, so the repeated
        // first point is not stored
        annotationPolygon.removeLast();
    }

    pdf::PDFObjectReference annotation;
    const char* intent = nullptr;
    bool isAnnotationFilled = false;
    QPainterPath curvePath;

    switch (dimension.getType())
    {
        case Dimension::Linear:
        {
            const QPointF startPoint = polygon.front();
            const QPointF endPoint = polygon.back();

            QRectF boundingRect(startPoint, endPoint);
            boundingRect = boundingRect.normalized().adjusted(-lineWidth, -lineWidth, lineWidth, lineWidth);

            // Butt line ending is a short line perpendicular to the measured line,
            // which is exactly the tick drawn at the end of a dimension line
            annotation = builder->createAnnotationLine(pageReference, boundingRect, startPoint, endPoint, lineWidth,
                                                       settings.textColor, settings.textColor, author, subject, contents,
                                                       pdf::AnnotationLineEnding::Butt, pdf::AnnotationLineEnding::Butt,
                                                       0.0, 0.0, 0.0, true, true);
            intent = "LineDimension";
            break;
        }

        case Dimension::Perimeter:
        case Dimension::Area:
        {
            isAnnotationFilled = isFilled;

            annotation = builder->createAnnotationPolygon(pageReference, annotationPolygon,
                                                          lineWidth, fillColor,
                                                          settings.textColor, author, subject, contents);
            intent = "PolygonDimension";
            break;
        }

        case Dimension::Polyline:
        case Dimension::Angular:
        {
            annotation = builder->createAnnotationPolyline(pageReference, annotationPolygon,
                                                           lineWidth, QColor(), settings.textColor, author, subject, contents,
                                                           pdf::AnnotationLineEnding::None, pdf::AnnotationLineEnding::None);
            intent = "PolyLineDimension";
            break;
        }

        case Dimension::Circle:
        case Dimension::Arc:
        {
            // Jakub Melka: the curve is stored exactly in the path (PDF 2.0) made of cubic
            // curves. Vertices hold the same shape as a fine polygon for the viewers, which
            // do not know the path.
            curvePath = Dimension::createCurvePath(dimension.getType(), polygon);
            if (curvePath.isEmpty())
            {
                return false;
            }

            const QPolygonF vertices = getCurveVertices(curvePath);
            if (dimension.getType() == Dimension::Circle)
            {
                isAnnotationFilled = isFilled;
                annotation = builder->createAnnotationPolygon(pageReference, vertices, lineWidth, fillColor, settings.textColor, author, subject, contents);
                intent = "PolygonDimension";
            }
            else
            {
                annotation = builder->createAnnotationPolyline(pageReference, vertices,
                                                               lineWidth, QColor(), settings.textColor, author, subject, contents,
                                                               pdf::AnnotationLineEnding::None, pdf::AnnotationLineEnding::None);
                intent = "PolyLineDimension";
            }
            break;
        }

        default:
            Q_ASSERT(false);
            return false;
    }

    // Mark the annotation as a measurement and describe the used scale, so other
    // applications are able to interpret it
    pdf::PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("IT");
    factory << pdf::WrapName(intent);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Measure");
    factory << createMeasureDictionary(dimension);
    factory.endDictionaryItem();

    if (!curvePath.isEmpty())
    {
        factory.beginDictionaryItem("Path");
        factory << createPathObject(curvePath);
        factory.endDictionaryItem();
    }

    if (dimension.getType() == Dimension::Area && !dimension.getCutouts().empty())
    {
        factory.beginDictionaryItem(pdf::PDFPolygonalGeometryAnnotation::CUTOUTS_KEY);
        factory.beginArray();
        for (const std::vector<QPointF>& cutout : dimension.getCutouts())
        {
            std::vector<pdf::PDFReal> coordinates;
            // The closing point is not repeated, as in the vertices of the polygon
            const size_t count = (cutout.size() > 1 && cutout.front() == cutout.back()) ? cutout.size() - 1 : cutout.size();
            for (size_t i = 0; i < count; ++i)
            {
                coordinates.push_back(cutout[i].x());
                coordinates.push_back(cutout[i].y());
            }
            factory << coordinates;
        }
        factory.endArray();
        factory.endDictionaryItem();
    }

    if (dimension.getType() == Dimension::Polyline || dimension.getType() == Dimension::Arc)
    {
        // A dimension polyline with three points is an angle by convention,
        // so the measured length is marked explicitly
        factory.beginDictionaryItem(pdf::PDFPolygonalGeometryAnnotation::MEASURED_QUANTITY_KEY);
        factory << pdf::WrapName(pdf::PDFPolygonalGeometryAnnotation::MEASURED_LENGTH);
        factory.endDictionaryItem();
    }

    if (isAnnotationFilled)
    {
        // The filled interior must not hide the drawing under it, nor the displayed
        // value. The stroking opacity (CA) is left untouched, so the outline and
        // the text stay fully opaque. The appearance stream is generated below,
        // after this entry is written, so the transparency becomes a part of it
        // and the annotation looks the same in the viewers, which ignore the
        // non-standard filling opacity.
        factory.beginDictionaryItem("ca");
        factory << pdf::PDFReal(settings.backgroundColor.alphaF());
        factory.endDictionaryItem();
    }

    factory.endDictionary();

    builder->mergeTo(annotation, factory.takeObject());
    if (!m_agentSubject.isEmpty())
    {
        builder->setAnnotationSubject(annotation, m_agentSubject);
    }
    builder->updateAnnotationAppearanceStreams(annotation);
    m_lastCreatedAnnotation = annotation;

    return true;
}

pdf::PDFObject DimensionsPlugin::getMeasureAt(pdf::PDFInteger pageIndex, QPointF point) const
{
    ScaleSource source = ScaleSource::Default;
    const DimensionScale scale = getScaleForPoint(pageIndex, point, &source);
    return source != ScaleSource::Default && scale.isValid() ? createMeasureDictionary(scale, getUserUnit(pageIndex)) : pdf::PDFObject();
}

pdf::PDFObject DimensionsPlugin::createMeasureDictionary(const Dimension& dimension) const
{
    return createMeasureDictionary(getEffectiveScale(dimension), getUserUnit(dimension.getPageIndex()));
}

pdf::PDFReal DimensionsPlugin::getUserUnit(pdf::PDFInteger pageIndex) const
{
    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return 1.0;
    }

    return m_document->getCatalog()->getPage(size_t(pageIndex))->getUserUnit();
}

QPainterPath DimensionsPlugin::getAreaPath(const Dimension& dimension)
{
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    const std::vector<QPointF>& polygon = dimension.getPolygon();
    path.addPolygon(QPolygonF(polygon.cbegin(), polygon.cend()));
    path.closeSubpath();

    for (const std::vector<QPointF>& cutout : dimension.getCutouts())
    {
        path.addPolygon(QPolygonF(cutout.cbegin(), cutout.cend()));
        path.closeSubpath();
    }

    return path;
}

QPolygonF DimensionsPlugin::getCurveVertices(const QPainterPath& path)
{
    // Each cubic curve spans at most 22.5 degrees, eight points per curve
    // deviate from the arc by less than 0.03 % of the radius
    constexpr int STEPS = 8;

    QPolygonF vertices;
    QPointF current;
    for (int i = 0; i < path.elementCount(); ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (element.isMoveTo() || element.isLineTo())
        {
            current = element;
            if (vertices.isEmpty() || vertices.back() != current)
            {
                vertices << current;
            }
        }
        else if (element.isCurveTo() && i + 2 < path.elementCount())
        {
            const QPointF p0 = current;
            const QPointF p1 = element;
            const QPointF p2 = path.elementAt(i + 1);
            const QPointF p3 = path.elementAt(i + 2);
            for (int step = 1; step <= STEPS; ++step)
            {
                const pdf::PDFReal t = pdf::PDFReal(step) / STEPS;
                const pdf::PDFReal u = 1.0 - t;
                vertices << p0 * (u * u * u) + p1 * (3.0 * u * u * t) + p2 * (3.0 * u * t * t) + p3 * (t * t * t);
            }
            current = p3;
            i += 2;
        }
    }

    if (vertices.size() > 2 && vertices.front() == vertices.back())
    {
        // Vertices of a polygon are closed implicitly
        vertices.removeLast();
    }

    return vertices;
}

pdf::PDFObject DimensionsPlugin::createPathObject(const QPainterPath& path)
{
    // Path entry: [x y] for the move to and the lines, [x1 y1 x2 y2 x3 y3] for the curves
    pdf::PDFObjectFactory factory;
    factory.beginArray();
    for (int i = 0; i < path.elementCount(); ++i)
    {
        const QPainterPath::Element element = path.elementAt(i);
        if (element.isCurveTo() && i + 2 < path.elementCount())
        {
            const QPainterPath::Element c2 = path.elementAt(i + 1);
            const QPainterPath::Element end = path.elementAt(i + 2);
            factory << std::vector<pdf::PDFReal>{ element.x, element.y, c2.x, c2.y, end.x, end.y };
            i += 2;
        }
        else
        {
            factory << std::vector<pdf::PDFReal>{ element.x, element.y };
        }
    }
    factory.endArray();
    return factory.takeObject();
}

std::vector<QPointF> DimensionsPlugin::getClosedPolygon(std::vector<QPointF> polygon)
{
    if (polygon.size() > 1 && polygon.front() != polygon.back())
    {
        polygon.push_back(polygon.front());
    }

    return polygon;
}

pdf::PDFObject DimensionsPlugin::createMeasureDictionary(const DimensionScale& scale, pdf::PDFReal userUnit) const
{
    const DimensionsPluginSettings& settings = getSettings();
    const pdf::PDFReal scaleFactor = scale.getScaleFactor();

    // Count of the length units, which correspond to a single unit
    // of the default user space
    const pdf::PDFReal unitsPerUserSpaceUnit = scaleFactor * settings.lengthUnit.scale * userUnit;

    // The area format converts from the square length units, so the conversion
    // factor is the count of the area units per one square length unit
    const pdf::PDFReal areaUnitsPerSquareLengthUnit = settings.areaUnit.scale / (settings.lengthUnit.scale * settings.lengthUnit.scale);

    auto createNumberFormat = [](pdf::PDFObjectFactory& factory, const QString& unitLabel, pdf::PDFReal conversionFactor, bool isFraction = false, int decimals = 2)
    {
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << pdf::WrapName("NumberFormat");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("U");
        factory << unitLabel;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("C");
        factory << conversionFactor;
        factory.endDictionaryItem();
        factory.beginDictionaryItem("F");
        factory << pdf::WrapName(isFraction ? "F" : "D");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("D");
        factory << pdf::PDFInteger(isFraction ? 16 : qRound64(std::pow(10.0, decimals)));
        factory.endDictionaryItem();
        factory.endDictionary();
    };

    // Feet and inches are expressed as an array of two number formats, the
    // second one formats the fractional part of the feet as inches with the
    // fractions of an inch, so the other applications display them the same way
    const bool isFeetAndInches = settings.lengthUnit.isFeetAndInches();
    const QString lengthLabel = isFeetAndInches ? QString("ft") : settings.lengthUnit.symbol;
    auto createLengthFormat = [&](pdf::PDFObjectFactory& factory, pdf::PDFReal conversionFactor)
    {
        factory.beginArray();
        createNumberFormat(factory, lengthLabel, conversionFactor);
        if (isFeetAndInches)
        {
            createNumberFormat(factory, QString("in"), 12.0, true);
        }
        factory.endArray();
    };

    pdf::PDFObjectFactory factory;
    factory.beginDictionary();

    factory.beginDictionaryItem("Type");
    factory << pdf::WrapName("Measure");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("Subtype");
    factory << pdf::WrapName("RL");
    factory.endDictionaryItem();

    factory.beginDictionaryItem("R");
    factory << scale.getDisplayName();
    factory.endDictionaryItem();

    factory.beginDictionaryItem("X");
    createLengthFormat(factory, unitsPerUserSpaceUnit);
    factory.endDictionaryItem();

    factory.beginDictionaryItem("D");
    createLengthFormat(factory, 1.0);
    factory.endDictionaryItem();

    factory.beginDictionaryItem("A");
    factory.beginArray();
    createNumberFormat(factory, settings.areaUnit.symbol, areaUnitsPerSquareLengthUnit, false, settings.areaUnit.getAreaDecimals());
    factory.endArray();
    factory.endDictionaryItem();

    factory.beginDictionaryItem("T");
    factory.beginArray();
    createNumberFormat(factory, settings.angleUnit.symbol, settings.angleUnit.scale);
    factory.endArray();
    factory.endDictionaryItem();

    factory.endDictionary();

    return factory.takeObject();
}

void DimensionsPlugin::setScale(const DimensionScale& scale, bool isThisSheetOnly, pdf::PDFInteger pageIndex, const DimensionScale& drawingScale)
{
    if (!scale.isValid())
    {
        return;
    }

    // The scale overrides the scale of the drawing, the scales of the drawing
    // are corrected in the same ratio (a plan with details in other scales
    // printed at the half size has all the scales two times smaller)
    pdf::PDFReal drawingCorrection = 0.0;
    if (drawingScale.isValid() && drawingScale.getScaleFactor() > 0.0)
    {
        drawingCorrection = scale.getScaleFactor() / drawingScale.getScaleFactor();

        if (qAbs(drawingCorrection - 1.0) < 1e-9)
        {
            drawingCorrection = 1.0;
        }
    }

    const QString pageKey = getPageKey(pageIndex);
    bool keepPageScales = true;

    if (!isThisSheetOnly || pageKey.isEmpty())
    {
        if (!m_pageScales.empty())
        {
            // The sheets with their own scale may be deliberate exceptions (details,
            // sheets in other scales), so they are not discarded silently
            QMessageBox messageBox(QMessageBox::Question, tr("Scale"),
                                   tr("%n sheet(s) of this document have their own scale. Should the new scale apply to them too?", nullptr, int(m_pageScales.size())),
                                   QMessageBox::NoButton, m_widget);
            QPushButton* keepButton = messageBox.addButton(tr("&Keep Their Scales"), QMessageBox::AcceptRole);
            QPushButton* replaceButton = messageBox.addButton(tr("&Apply to All Sheets"), QMessageBox::DestructiveRole);
            messageBox.addButton(QMessageBox::Cancel);
            messageBox.setDefaultButton(keepButton);
            messageBox.exec();

            if (messageBox.clickedButton() == replaceButton)
            {
                keepPageScales = false;
            }
            else if (messageBox.clickedButton() != keepButton)
            {
                return;
            }
        }
    }

    const std::vector<MeasurementAnnotation> annotations = getMeasurementAnnotations();

    if (isThisSheetOnly && !pageKey.isEmpty())
    {
        SheetScale& pageScale = m_pageScales[pageKey];
        pageScale.scale = scale;

        if (drawingCorrection > 0.0)
        {
            // A calibration outside of the drawing keeps the correction of the drawing
            pageScale.drawingCorrection = drawingCorrection;
        }

        if (getSettings().isScaleStoredPerDocument)
        {
            m_settingsStorage.setPageScale(m_documentIdentity, pageKey, pageScale);
        }
    }
    else
    {
        m_scale = scale;
        m_scaleSource = ScaleSource::Document;

        if (drawingCorrection > 0.0)
        {
            m_drawingCorrection = drawingCorrection;
        }

        if (!keepPageScales)
        {
            m_pageScales.clear();
        }

        if (getSettings().isScaleStoredPerDocument)
        {
            storeDocumentScale(keepPageScales);
        }
        else
        {
            // Without the per document scales there is a single scale for everything,
            // so it is stored as the default one
            m_settingsStorage.getSettings().defaultScale = scale;
        }
    }

    m_settingsStorage.save();

    updateDimensionScales();
    updateScaleAction();
    updateGraphics();

    offerMeasurementAnnotationsUpdate(annotations);
}

pdf::PDFReal DimensionsPlugin::getStoredScaleFactor(pdf::PDFObjectReference annotation, pdf::PDFInteger pageIndex) const
{
    const pdf::PDFObjectStorage* storage = &m_document->getStorage();
    const pdf::PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    const pdf::PDFMeasure measure = pdf::PDFMeasure::parse(storage, dictionary ? dictionary->get("Measure") : pdf::PDFObject());
    if (!measure.isRectilinear())
    {
        return 0.0;
    }

    const DimensionUnit unit = DimensionUnit::findLengthUnitByLabel(measure.getUnitLabel());
    const pdf::PDFReal userUnit = getUserUnit(pageIndex);
    return unit.isValid() && userUnit > 0.0 ? measure.getUnitsPerUserSpaceUnit() / (unit.scale * userUnit) : 0.0;
}

bool DimensionsPlugin::isStoredMeasureDifferent(pdf::PDFObjectReference annotation, const Dimension& dimension) const
{
    // Values differing less are the same for a takeoff
    constexpr pdf::PDFReal TOLERANCE = 1e-3;

    const pdf::PDFReal storedScaleFactor = getStoredScaleFactor(annotation, dimension.getPageIndex());
    const pdf::PDFReal scaleFactor = getEffectiveScale(dimension).getScaleFactor();
    if (storedScaleFactor <= 0.0 || scaleFactor <= 0.0)
    {
        return false;
    }

    if (qAbs(storedScaleFactor / scaleFactor - 1.0) > TOLERANCE)
    {
        return true;
    }

    // Older versions rounded the conversion factor of the acres and of other large
    // units of area, so the areas read from the saved document are wrong
    const pdf::PDFObjectStorage* storage = &m_document->getStorage();
    const pdf::PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    const pdf::PDFMeasure measure = pdf::PDFMeasure::parse(storage, dictionary->get("Measure"));
    if (measure.getAreaFormat().empty())
    {
        return false;
    }

    const pdf::PDFNumberFormat& areaFormat = measure.getAreaFormat().front();
    const DimensionUnit lengthUnit = DimensionUnit::findLengthUnitByLabel(measure.getUnitLabel());
    const DimensionUnits areaUnits = DimensionUnit::getAreaUnits();
    const auto it = std::find_if(areaUnits.cbegin(), areaUnits.cend(), [&areaFormat](const DimensionUnit& unit) { return unit.symbol == areaFormat.getUnitLabel(); });
    if (it == areaUnits.cend())
    {
        return false;
    }

    const pdf::PDFReal areaFactor = it->scale / (lengthUnit.scale * lengthUnit.scale);
    return qAbs(areaFormat.getConversionFactor() / areaFactor - 1.0) > TOLERANCE;
}

std::vector<DimensionsPlugin::MeasurementAnnotation> DimensionsPlugin::getMeasurementAnnotations(MeasurementSelection selection) const
{
    std::vector<MeasurementAnnotation> result;

    if (!m_document)
    {
        return result;
    }

    const pdf::PDFObjectStorage* storage = &m_document->getStorage();
    const pdf::PDFCatalog* catalog = m_document->getCatalog();

    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        const pdf::PDFPage* page = catalog->getPage(pageIndex);

        for (const pdf::PDFObjectReference& annotationReference : page->getAnnotations())
        {
            const pdf::PDFAnnotationPtr annotation = pdf::PDFAnnotation::parse(storage, annotationReference);
            if (!annotation || pdf::PDFAnnotationManipulator::isAngularMeasurement(annotation.data()))
            {
                // Angles do not depend on the scale
                continue;
            }

            std::vector<QPointF> points;
            std::vector<Dimension::Type> types;

            switch (annotation->getType())
            {
                case pdf::AnnotationType::Line:
                {
                    const pdf::PDFLineAnnotation* lineAnnotation = static_cast<const pdf::PDFLineAnnotation*>(annotation.data());
                    if (lineAnnotation->getIntent() == pdf::PDFLineAnnotation::Intent::Dimension)
                    {
                        points = { lineAnnotation->getLine().p1(), lineAnnotation->getLine().p2() };
                        types = { Dimension::Linear };
                    }
                    break;
                }

                case pdf::AnnotationType::Polygon:
                case pdf::AnnotationType::Polyline:
                {
                    const pdf::PDFPolygonalGeometryAnnotation* polygonalAnnotation = static_cast<const pdf::PDFPolygonalGeometryAnnotation*>(annotation.data());
                    const QPainterPath& path = polygonalAnnotation->getPath();
                    bool hasCurves = false;
                    for (int i = 0; i < path.elementCount() && !hasCurves; ++i)
                    {
                        hasCurves = path.elementAt(i).isCurveTo();
                    }

                    if (polygonalAnnotation->getIntent() == pdf::PDFPolygonalGeometryAnnotation::Intent::Dimension && hasCurves)
                    {
                        // Circle and arc created by this plugin, their defining points
                        // are taken from the curves of the path
                        if (annotation->getType() == pdf::AnnotationType::Polygon)
                        {
                            const QRectF boundingRect = path.boundingRect();
                            points = { boundingRect.center(), QPointF(boundingRect.right(), boundingRect.center().y()) };
                            types = { Dimension::Circle };
                        }
                        else
                        {
                            const QPainterPath::Element lastElement = path.elementAt(path.elementCount() - 1);
                            points = { QPointF(path.elementAt(0)), QPointF(lastElement), path.pointAtPercent(0.5) };
                            types = { Dimension::Arc };
                        }
                    }
                    else if (polygonalAnnotation->getIntent() == pdf::PDFPolygonalGeometryAnnotation::Intent::Dimension && polygonalAnnotation->getVertices().size() >= 2)
                    {
                        points = polygonalAnnotation->getVertices();

                        if (annotation->getType() == pdf::AnnotationType::Polygon)
                        {
                            // The vertices of a polygon are closed implicitly
                            points.push_back(points.front());
                            types = { Dimension::Perimeter, Dimension::Area };
                        }
                        else
                        {
                            types = { Dimension::Polyline };
                        }
                    }
                    break;
                }

                default:
                    break;
            }

            if (types.empty())
            {
                continue;
            }

            const DimensionScale scale = getScaleForPoint(pdf::PDFInteger(pageIndex), points.front());
            const pdf::PDFReal storedScaleFactor = getStoredScaleFactor(annotationReference, pdf::PDFInteger(pageIndex));
            auto isStoredScale = [storedScaleFactor](pdf::PDFReal scaleFactor)
            {
                // Older versions rounded the conversion factors in the saved document
                return storedScaleFactor > 0.0 && scaleFactor > 0.0 && qAbs(storedScaleFactor / scaleFactor - 1.0) < 0.02;
            };
            const bool isUnscaled = isStoredScale(1.0);

            bool isTextRecognized = false;
            for (Dimension::Type type : types)
            {
                Dimension dimension(type, pdf::PDFInteger(pageIndex), Dimension::computeMeasuredValue(type, points, page->getUserUnit()), points);
                dimension.setScale(scale);

                if (type == Dimension::Area || type == Dimension::Perimeter)
                {
                    const pdf::PDFPolygonalGeometryAnnotation* polygonalAnnotation = static_cast<const pdf::PDFPolygonalGeometryAnnotation*>(annotation.data());
                    std::vector<std::vector<QPointF>> cutouts;
                    for (std::vector<QPointF> cutout : polygonalAnnotation->getCutouts())
                    {
                        cutout.push_back(cutout.front());
                        cutouts.push_back(qMove(cutout));
                    }

                    if (type == Dimension::Area && !cutouts.empty())
                    {
                        const pdf::PDFReal area = dimension.getMeasuredValue() - Dimension::computeCutoutsArea(points, cutouts, page->getUserUnit());
                        dimension = Dimension(type, pdf::PDFInteger(pageIndex), qMax(area, 0.0), points);
                        dimension.setScale(scale);
                    }
                    dimension.setCutouts(qMove(cutouts));
                }

                // Only a text displaying exactly the value computed by this plugin
                // is replaced as a whole, a text edited by the user is kept
                bool isRecognized = getDimensionText(dimension) == annotation->getContents() ||
                                    (type == Dimension::Area && getDimensionText(dimension, false) == annotation->getContents());

                if (!isRecognized && type == Dimension::Circle)
                {
                    dimension.setDiameterShown(true);
                    isRecognized = getDimensionText(dimension) == annotation->getContents();
                }

                if (isRecognized)
                {
                    result.push_back(MeasurementAnnotation{ annotationReference, qMove(dimension), annotation->getContents(), true, isUnscaled });
                    isTextRecognized = true;
                    break;
                }
            }

            // The text was edited, or it was measured in other units or with another scale. The scale
            // stored in the annotation tells, if the measurement should follow the scale of the sheet.
            // Measurements in another scale (made by another application) are left alone.
            if (!isTextRecognized && storedScaleFactor > 0.0 &&
                (selection == MeasurementSelection::All || isUnscaled || isStoredScale(scale.getScaleFactor())))
            {
                const Dimension::Type type = types.back();
                Dimension dimension(type, pdf::PDFInteger(pageIndex), Dimension::computeMeasuredValue(type, points, page->getUserUnit()), points);
                dimension.setScale(scale);
                result.push_back(MeasurementAnnotation{ annotationReference, qMove(dimension), annotation->getContents(), false, isUnscaled });
            }
        }
    }

    return result;
}

std::vector<DimensionsPlugin::MeasurementAnnotation> DimensionsPlugin::getOutdatedMeasurements(const std::vector<MeasurementAnnotation>& annotations) const
{
    // The measured values are computed again with the scale now in effect
    std::vector<MeasurementAnnotation> changedAnnotations;
    for (const MeasurementAnnotation& annotation : annotations)
    {
        Dimension dimension = annotation.dimension;
        dimension.setScale(getScaleForPoint(dimension.getPageIndex(), dimension.getPolygon().front()));

        // An area can be displayed without its perimeter
        const bool isTextDifferent = annotation.isTextRecognized && getDimensionText(dimension) != annotation.contents &&
                                     (dimension.getType() != Dimension::Area || getDimensionText(dimension, false) != annotation.contents);
        if (isTextDifferent || isStoredMeasureDifferent(annotation.reference, dimension))
        {
            MeasurementAnnotation changedAnnotation = annotation;
            changedAnnotation.dimension = qMove(dimension);
            changedAnnotations.push_back(qMove(changedAnnotation));
        }
    }

    return changedAnnotations;
}

std::vector<DimensionsPlugin::MeasurementAnnotation> DimensionsPlugin::getMeasurementsWithOtherScale() const
{
    if (!canCreateAnnotations())
    {
        return std::vector<MeasurementAnnotation>();
    }

    std::vector<MeasurementAnnotation> annotations = getOutdatedMeasurements(getMeasurementAnnotations(MeasurementSelection::All));

    // Without a scale of the sheet there is nothing to measure with
    std::erase_if(annotations, [this](const MeasurementAnnotation& annotation)
    {
        ScaleSource source = ScaleSource::Default;
        getScaleForPoint(annotation.dimension.getPageIndex(), annotation.dimension.getPolygon().front(), &source);
        return source == ScaleSource::Default;
    });

    return annotations;
}

void DimensionsPlugin::offerMeasurementAnnotationsUpdate(const std::vector<MeasurementAnnotation>& annotations)
{
    if (!canCreateAnnotations())
    {
        return;
    }

    const std::vector<MeasurementAnnotation> changedAnnotations = getOutdatedMeasurements(annotations);

    // Joists and grids were laid at the spacing of the previous scale, their count and length are of that scale
    const std::vector<pdf::PDFObjectReference> staleLayouts = getStaleLayouts(changedAnnotations);

    if (changedAnnotations.empty() && staleLayouts.empty())
    {
        return;
    }

    QString question;
    if (changedAnnotations.empty())
    {
        question = tr("Another scale was used to lay %n layout(s) of joists or grids. Lay the members again with the new scale?", nullptr, int(staleLayouts.size()));
    }
    else
    {
        const int count = int(changedAnnotations.size());
        const bool isAllUnscaled = std::all_of(changedAnnotations.cbegin(), changedAnnotations.cend(), [](const MeasurementAnnotation& annotation) { return annotation.isUnscaled; });
        question = isAllUnscaled ? tr("%n measurement(s) were drawn before the scale was set. Measure again with the new scale?", nullptr, count)
                                 : tr("%n measurement(s) were made with another scale. Measure again with the new scale?", nullptr, count);
    }

    // The members of the layouts move to the spacing of the new scale
    QString information;
    if (changedAnnotations.empty())
    {
        information = tr("The members are laid at their spacing in the new scale.");
    }
    else if (staleLayouts.empty())
    {
        information = tr("The lines stay where they are, only the measured values change. You can do it later in the Scale menu.");
    }
    else
    {
        information = tr("The measured lines stay where they are, only their values change. The members of %n layout(s) of joists or grids are laid again too. You can do it later in the Scale menu.", nullptr, int(staleLayouts.size()));
    }

    QMessageBox messageBox(QMessageBox::Question, tr("Scale"), question, QMessageBox::NoButton, m_widget);
    messageBox.setInformativeText(information);
    QPushButton* measureButton = messageBox.addButton(changedAnnotations.empty() ? tr("&Lay Again") : tr("&Measure Again"), QMessageBox::AcceptRole);
    messageBox.addButton(changedAnnotations.empty() ? tr("&Keep Old Layouts") : tr("&Keep Old Values"), QMessageBox::RejectRole);
    messageBox.setDefaultButton(measureButton);
    messageBox.exec();

    if (messageBox.clickedButton() == measureButton)
    {
        updateMeasurementAnnotations(changedAnnotations);
    }
}

std::vector<pdf::PDFObjectReference> DimensionsPlugin::getStaleLayouts(const std::vector<MeasurementAnnotation>& changedAnnotations) const
{
    if (!m_joistGridController)
    {
        return std::vector<pdf::PDFObjectReference>();
    }

    std::set<pdf::PDFObjectReference> updatedAreas;
    for (const MeasurementAnnotation& annotation : changedAnnotations)
    {
        updatedAreas.insert(annotation.reference);
    }
    return m_joistGridController->getStaleLayouts(updatedAreas);
}

void DimensionsPlugin::updateMeasurementAnnotations(const std::vector<MeasurementAnnotation>& annotations)
{
    const std::vector<pdf::PDFObjectReference> staleLayouts = getStaleLayouts(annotations);
    if (annotations.empty() && staleLayouts.empty())
    {
        return;
    }

    // All the measurements are updated in a single modification, so the update
    // is a single step in the undo history
    pdf::PDFDocumentModifier modifier(m_document);
    pdf::PDFDocumentBuilder* builder = modifier.getBuilder();

    for (const MeasurementAnnotation& annotation : annotations)
    {
        if (!annotation.isTextRecognized)
        {
            pdf::PDFAnnotationManipulator::setMeasure(builder, annotation.reference, createMeasureDictionary(annotation.dimension));
            continue;
        }

        pdf::PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Contents");
        factory << getDimensionText(annotation.dimension);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Measure");
        factory << createMeasureDictionary(annotation.dimension);
        factory.endDictionaryItem();
        factory.endDictionary();

        builder->mergeTo(annotation.reference, factory.takeObject());
        builder->updateAnnotationAppearanceStreams(annotation.reference);
    }

    if (!staleLayouts.empty())
    {
        // After the measurements, so the layouts are laid at the new scale of their areas
        m_joistGridController->updateLayouts(builder, staleLayouts);
    }

    modifier.markAnnotationsChanged();
    if (modifier.finalize())
    {
        Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }
}

void DimensionsPlugin::storeDocumentScale(bool keepPageScales)
{
    if (!getSettings().isScaleStoredPerDocument)
    {
        return;
    }

    SheetScale documentScale;
    documentScale.scale = (m_scaleSource == ScaleSource::Document) ? m_scale : DimensionScale();
    documentScale.drawingCorrection = m_drawingCorrection;

    if (documentScale.isValid())
    {
        m_settingsStorage.setDocumentScale(m_documentIdentity, documentScale, keepPageScales);
    }
    else
    {
        // Nothing is set for the whole document, but the record must not keep
        // the scale or the correction, which were removed
        m_settingsStorage.setDocumentScale(m_documentIdentity, SheetScale{ DimensionScale(), 0.0 }, keepPageScales);
    }

    for (const auto& [pageKey, pageScale] : m_pageScales)
    {
        m_settingsStorage.setPageScale(m_documentIdentity, pageKey, pageScale);
    }
}

void DimensionsPlugin::applyUnitsOfDrawing()
{
    DimensionsPluginSettings& settings = m_settingsStorage.getSettings();

    if (settings.areUnitsSelectedByUser || !m_document)
    {
        return;
    }

    // The first scale defined by the drawings decides
    const size_t pageCount = m_document->getCatalog()->getPageCount();
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const std::vector<DimensionScale> scales = getViewportScales(pdf::PDFInteger(pageIndex));

        if (scales.empty())
        {
            continue;
        }

        const bool isImperial = scales.front().isImperial();
        const bool isCurrentImperial = settings.lengthUnit.id == "ft" || settings.lengthUnit.isFeetAndInches() || settings.lengthUnit.id == "in" ||
                                       settings.lengthUnit.id == "yd" || settings.lengthUnit.id == "mi";

        if (isImperial != isCurrentImperial)
        {
            settings.lengthUnit = DimensionUnit::getLengthUnit(isImperial ? "ft" : "m");
            settings.areaUnit = DimensionUnit::getAreaUnit(isImperial ? "sqft" : "sqm");
        }

        return;
    }
}

void DimensionsPlugin::applyDocumentScale()
{
    m_pageScales.clear();
    m_drawingCorrection = 0.0;

    applyUnitsOfDrawing();

    if (getSettings().isScaleStoredPerDocument)
    {
        m_pageScales = m_settingsStorage.getPageScales(m_documentIdentity);
        const SheetScale documentScale = m_settingsStorage.getDocumentScale(m_documentIdentity);
        m_drawingCorrection = documentScale.drawingCorrection;

        if (documentScale.scale.isValid())
        {
            m_scale = documentScale.scale;
            m_scaleSource = ScaleSource::Document;
            updateScaleAction();
            return;
        }
    }

    // The document was not calibrated yet, so the scale defined by the document
    // itself is used, if there is any
    DimensionScale documentScale = applyDrawingCorrection(getScaleFromDocument(), m_drawingCorrection);

    // Finally the default scale is used. It is assigned unconditionally, so
    // the scale of the previously opened document is never inherited.
    m_scaleSource = documentScale.isValid() ? ScaleSource::Drawing : ScaleSource::Default;
    m_scale = documentScale.isValid() ? qMove(documentScale) : getDefaultScale();

    updateScaleAction();
}

DimensionScale DimensionsPlugin::getScaleForPage(pdf::PDFInteger pageIndex, ScaleSource* source) const
{
    const SheetScale* pageScale = findPageScale(pageIndex);
    if (pageScale && pageScale->scale.isValid())
    {
        if (source)
        {
            *source = ScaleSource::Sheet;
        }

        return pageScale->scale;
    }

    if (m_scaleSource == ScaleSource::Drawing && m_document && pageIndex >= 0 && size_t(pageIndex) < m_document->getCatalog()->getPageCount() &&
        !getSingleRawViewportScale(pageIndex).isValid())
    {
        // The scale was defined by the drawing of another sheet. It must not be used silently
        // for a sheet, which does not define any scale - it can be drawn to another scale.
        if (source)
        {
            *source = ScaleSource::Default;
        }

        return getDefaultScale();
    }

    if (source)
    {
        *source = m_scaleSource;
    }

    return m_scale;
}

DimensionScale DimensionsPlugin::getDefaultScale() const
{
    return getSettings().defaultScale.isValid() ? getSettings().defaultScale : DimensionScale::createIdentity();
}

DimensionScale DimensionsPlugin::getScaleForPoint(pdf::PDFInteger pageIndex, const QPointF& point, ScaleSource* source) const
{
    DimensionScale viewportScale = getScaleFromViewport(pageIndex, point);

    if (viewportScale.isValid())
    {
        if (source)
        {
            *source = ScaleSource::Drawing;
        }

        return viewportScale;
    }

    return getScaleForPage(pageIndex, source);
}

std::vector<DimensionScale> DimensionsPlugin::getViewportScales(pdf::PDFInteger pageIndex, bool* isUnitAssumed, bool includeUserRegions) const
{
    std::vector<DimensionScale> scales;

    if (isUnitAssumed)
    {
        *isUnitAssumed = false;
    }

    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return scales;
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));

    const pdf::PDFReal correction = getDrawingCorrection(pageIndex);

    for (const pdf::PDFViewport& viewport : pdf::PDFViewport::parseViewports(&storage, page))
    {
        if (viewport.isUserRegion() && !includeUserRegions)
        {
            continue;
        }

        bool isViewportUnitAssumed = false;
        DimensionScale scale = getRawViewportScale(viewport, page->getUserUnit(), &isViewportUnitAssumed);
        if (!viewport.isUserRegion())
        {
            // The scale of a region was entered by the user exactly, it is never corrected
            scale = applyDrawingCorrection(scale, correction);
        }

        if (isUnitAssumed && scale.isValid() && isViewportUnitAssumed)
        {
            *isUnitAssumed = true;
        }

        if (scale.isValid() && std::none_of(scales.cbegin(), scales.cend(), [&scale](const DimensionScale& item) { return qFuzzyCompare(item.getScaleFactor(), scale.getScaleFactor()); }))
        {
            scales.push_back(qMove(scale));
        }
    }

    return scales;
}

QString DimensionsPlugin::getCurrentScaleText() const
{
    const pdf::PDFInteger pageIndex = getCurrentPageIndex();
    const QString text = getSheetScaleText(pageIndex);
    const int regionCount = int(getScaleRegions(pageIndex).size());

    if (regionCount > 0)
    {
        return tr("%1 + %n scale region(s)", nullptr, regionCount).arg(text);
    }

    return text;
}

QString DimensionsPlugin::getSheetScaleText(pdf::PDFInteger pageIndex) const
{
    bool isUnitAssumed = false;
    const std::vector<DimensionScale> viewportScales = getViewportScales(pageIndex, &isUnitAssumed);

    const bool isCorrected = !viewportScales.empty() && isDrawingCorrected(pageIndex);

    if (isUnitAssumed && !isCorrected)
    {
        // The drawing does not tell its unit, the user should know that the unit
        // is our estimate. A calibrated drawing was already checked by the user.
        return viewportScales.size() == 1 ? tr("%1 (from drawing, unit assumed)").arg(viewportScales.front().getDisplayName())
                                          : tr("%1 scales (from drawing, units assumed)").arg(viewportScales.size());
    }

    if (viewportScales.size() == 1)
    {
        return isCorrected ? tr("%1 (drawing, calibrated)").arg(viewportScales.front().getDisplayName())
                           : tr("%1 (from drawing)").arg(viewportScales.front().getDisplayName());
    }

    if (viewportScales.size() > 1)
    {
        return isCorrected ? tr("%1 scales (drawing, calibrated)").arg(viewportScales.size())
                           : tr("%1 scales (from drawing)").arg(viewportScales.size());
    }

    ScaleSource source = ScaleSource::Default;
    const DimensionScale scale = getScaleForDisplay(getScaleForPage(pageIndex, &source));

    switch (source)
    {
        case ScaleSource::Default:
            return tr("not set");

        case ScaleSource::Drawing:
            return tr("%1 (from drawing)").arg(scale.getDisplayName());

        case ScaleSource::Sheet:
            return tr("%1 (this sheet)").arg(scale.getDisplayName());

        case ScaleSource::Document:
            break;
    }

    return scale.getDisplayName();
}

DimensionScale DimensionsPlugin::getScaleForDisplay(const DimensionScale& scale) const
{
    if (!scale.isValid() || !scale.getName().isEmpty() || scale.getPaperUnitId() != scale.getRealUnitId())
    {
        return scale;
    }

    const QByteArray measurementUnitId = getSettings().lengthUnit.isFeetAndInches() ? QByteArray("ft") : getSettings().lengthUnit.id;
    const bool isMeasurementImperial = DimensionScale(1.0, "in", 1.0, measurementUnitId).isImperial();
    if (isMeasurementImperial == scale.isImperial())
    {
        return scale;
    }

    const QByteArray unitId = isMeasurementImperial ? QByteArray("in") : QByteArray("mm");
    return DimensionScale(scale.getPaperValue(), unitId, scale.getRealValue(), unitId, QString(), scale.getDescription());
}

DimensionScale DimensionsPlugin::getScaleFromDocument() const
{
    if (!m_document)
    {
        return DimensionScale();
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFCatalog* catalog = m_document->getCatalog();

    DimensionScale result;

    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        const pdf::PDFPage* page = catalog->getPage(pageIndex);
        const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&storage, page);

        for (const pdf::PDFViewport& viewport : viewports)
        {
            if (viewport.isUserRegion())
            {
                // A scale region applies only to its part of the sheet
                continue;
            }

            DimensionScale scale = getRawViewportScale(viewport, page->getUserUnit());

            if (!scale.isValid())
            {
                continue;
            }

            if (!result.isValid())
            {
                result = qMove(scale);
                continue;
            }

            if (!qFuzzyCompare(result.getScaleFactor(), scale.getScaleFactor()))
            {
                // The document defines more than one scale, for example a plan
                // with details drawn in a different scale. A single scale cannot
                // represent it, each measurement is resolved by its own viewport
                // instead, see getScaleFromViewport.
                return DimensionScale();
            }
        }
    }

    return result;
}

DimensionScale DimensionsPlugin::getScaleFromViewport(pdf::PDFInteger pageIndex, const QPointF& point) const
{
    bool isUserRegion = false;
    DimensionScale scale = getRawScaleFromViewport(pageIndex, point, &isUserRegion);

    // The scale of a region was entered by the user exactly, it is never corrected
    return isUserRegion ? scale : applyDrawingCorrection(scale, getDrawingCorrection(pageIndex));
}

DimensionScale DimensionsPlugin::getRawScaleFromViewport(pdf::PDFInteger pageIndex, const QPointF& point, bool* isUserRegion) const
{
    if (isUserRegion)
    {
        *isUserRegion = false;
    }

    if (!m_document)
    {
        return DimensionScale();
    }

    const pdf::PDFCatalog* catalog = m_document->getCatalog();

    if (pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return DimensionScale();
    }

    const pdf::PDFPage* page = catalog->getPage(size_t(pageIndex));

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&storage, page);

    // Overlapping viewports are resolved by the specification rule - the last
    // viewport of the array wins. Viewports without a usable scale are skipped,
    // drawings plotted by CAD applications contain a viewport of the whole sheet
    // (paper space), which would hide the scale of the drawing otherwise.
    for (auto it = viewports.crbegin(); it != viewports.crend(); ++it)
    {
        if (!it->getBoundingBox().contains(point))
        {
            continue;
        }

        DimensionScale scale = getRawViewportScale(*it, page->getUserUnit());
        if (scale.isValid())
        {
            if (isUserRegion)
            {
                *isUserRegion = it->isUserRegion();
            }

            return scale;
        }
    }

    return DimensionScale();
}

DimensionScale DimensionsPlugin::getEffectiveScale(const Dimension& dimension) const
{
    // The scale prescribed by the document has a priority over the scale
    // selected by the user
    return dimension.getScale().isValid() ? dimension.getScale() : getScaleForPage(dimension.getPageIndex());
}

void DimensionsPlugin::updateActions()
{
    if (m_showDimensionsAction)
    {
        m_showDimensionsAction->setEnabled(!m_dimensions.empty());
    }
    if (m_clearDimensionsAction)
    {
        m_clearDimensionsAction->setEnabled(!m_dimensions.empty());
    }
    if (m_convertToAnnotationsAction)
    {
        m_convertToAnnotationsAction->setEnabled(!m_dimensions.empty() && canCreateAnnotations());
    }
    if (m_exportAction)
    {
        m_exportAction->setEnabled(m_document || !m_dimensions.empty());
    }
}

void DimensionsPlugin::updateScaleAction()
{
    if (!m_scaleAction)
    {
        return;
    }

    const pdf::PDFInteger pageIndex = getCurrentPageIndex();
    const DimensionScale scale = getScaleForDisplay(getScaleForPage(pageIndex));
    const QString scaleText = getCurrentScaleText();
    m_statusBarPageIndex = pageIndex;

    m_scaleAction->setText(tr("Sca&le: %1").arg(scaleText));

    ScaleSource scaleSource = ScaleSource::Default;
    getScaleForPage(pageIndex, &scaleSource);
    const bool isScaleSet = scaleSource != ScaleSource::Default || !getViewportScales(pageIndex).empty();
    QString toolTip = isScaleSet ? tr("Scale of the drawing: %1").arg(scale.getRatioText())
                                 : tr("The scale of the drawing is not set, so lengths are measured on the paper.");
    if (!getViewportScales(pageIndex).empty())
    {
        toolTip += QChar('\n');
        toolTip += tr("The sheet defines its own scale, it is used for the measurements in the drawing. "
                      "The scale selected here applies outside of the drawing only.");
    }

    if (getSettings().isScaleStoredPerDocument && m_document && !m_documentIdentity.isValid())
    {
        // The document has neither a file name nor a permanent identifier,
        // so there is nothing we could remember its scale by
        toolTip += QChar('\n');
        toolTip += tr("The scale of this document cannot be remembered, because the document cannot be identified.");
    }

    m_scaleAction->setToolTip(toolTip);

    if (m_statusBarScaleButton)
    {
        m_statusBarScaleButton->setText(tr("Scale: %1").arg(scaleText));
        m_statusBarScaleButton->setToolTip(toolTip + QChar('\n') + tr("Click to change the scale or to calibrate it."));
    }
}

void DimensionsPlugin::updateGraphics()
{
    if (m_widget)
    {
        m_widget->getDrawWidget()->getWidget()->update();
    }
}

void DimensionsPlugin::onScaleRegionPicked(pdf::PDFInteger pageIndex, QRectF rectangle)
{
    if (DimensionTool* scaleRegionTool = m_dimensionTools[DimensionTool::ScaleRegion])
    {
        // A region is a single operation, the tool is not needed anymore
        scaleRegionTool->setActive(false);
    }

    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return;
    }

    if (!canCreateAnnotations())
    {
        QMessageBox::warning(m_widget, tr("Scale Region"), tr("The document does not permit changes, the scale region cannot be saved in it."));
        return;
    }

    rectangle = rectangle.normalized();
    if (rectangle.width() < MINIMAL_SCALE_REGION_SIZE || rectangle.height() < MINIMAL_SCALE_REGION_SIZE)
    {
        QMessageBox::warning(m_widget, tr("Scale Region"), tr("The region is too small. Drag a rectangle around the part of the sheet, which has its own scale."));
        return;
    }

    // The scale, which applies in the middle of the region now, is offered
    const DimensionScale currentScale = getScaleForDisplay(getScaleForPoint(pageIndex, rectangle.center())).getReadable();
    ScaleDialog dialog(m_widget, currentScale, ScaleDialog::Mode::Edit);
    dialog.setRegionName(tr("Region %1").arg(getScaleRegions(pageIndex).size() + 1));

    if (dialog.exec() != QDialog::Accepted || !dialog.getScale().isValid())
    {
        return;
    }

    const DimensionScale scale = dialog.getScale();
    if (!scale.getName().isEmpty())
    {
        m_settingsStorage.addPreset(scale);
        m_settingsStorage.save();
    }

    writeScaleRegion(pageIndex, std::nullopt, rectangle, dialog.getRegionName(), scale);
}

std::vector<DimensionsPlugin::ScaleRegion> DimensionsPlugin::getScaleRegions(pdf::PDFInteger pageIndex) const
{
    std::vector<ScaleRegion> regions;

    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return regions;
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));

    for (const pdf::PDFViewport& viewport : pdf::PDFViewport::parseViewports(&storage, page))
    {
        if (viewport.isUserRegion())
        {
            regions.push_back(ScaleRegion{ viewport.getIndex(), viewport.getBoundingBox(), viewport.getName(), getRawViewportScale(viewport, page->getUserUnit()) });
        }
    }

    return regions;
}

std::optional<DimensionsPlugin::ScaleRegion> DimensionsPlugin::getScaleRegionAt(pdf::PDFInteger pageIndex, const QPointF& point) const
{
    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return std::nullopt;
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));
    const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&storage, page);

    // The same rule as in getRawScaleFromViewport - the last viewport with a usable
    // scale wins, so the region is returned only, if its scale applies at the point
    for (auto it = viewports.crbegin(); it != viewports.crend(); ++it)
    {
        if (!it->getBoundingBox().contains(point))
        {
            continue;
        }

        DimensionScale scale = getRawViewportScale(*it, page->getUserUnit());
        if (!scale.isValid())
        {
            continue;
        }

        if (!it->isUserRegion())
        {
            break;
        }

        return ScaleRegion{ it->getIndex(), it->getBoundingBox(), it->getName(), qMove(scale) };
    }

    return std::nullopt;
}

bool DimensionsPlugin::writeScaleRegion(pdf::PDFInteger pageIndex, std::optional<size_t> index, const QRectF& rectangle, const QString& name, const DimensionScale& scale)
{
    if (!scale.isValid())
    {
        return false;
    }

    const pdf::PDFObject viewport = pdf::PDFViewport::createViewport(rectangle, name, createMeasureDictionary(scale, getUserUnit(pageIndex)), true);
    return modifyScaleRegions(pageIndex, [index, &viewport](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference page)
    {
        return index.has_value() ? pdf::PDFViewport::replaceViewport(builder, page, *index, viewport)
                                 : pdf::PDFViewport::addViewport(builder, page, viewport);
    });
}

bool DimensionsPlugin::removeScaleRegion(pdf::PDFInteger pageIndex, size_t index)
{
    return modifyScaleRegions(pageIndex, [index](pdf::PDFDocumentBuilder* builder, pdf::PDFObjectReference page)
    {
        return pdf::PDFViewport::removeViewport(builder, page, index);
    });
}

bool DimensionsPlugin::modifyScaleRegions(pdf::PDFInteger pageIndex, const std::function<bool(pdf::PDFDocumentBuilder*, pdf::PDFObjectReference)>& modification)
{
    if (!m_document || !m_widget || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount() || !canCreateAnnotations())
    {
        return false;
    }

    // Saved measurements, which display the value computed with the scale now in effect
    const std::vector<MeasurementAnnotation> annotations = getMeasurementAnnotations();

    // The region is a part of the document, so it is saved with it and the change
    // is a single step in the undo history
    pdf::PDFDocumentModifier modifier(m_document);
    const pdf::PDFObjectReference page = m_document->getCatalog()->getPage(size_t(pageIndex))->getPageReference();

    if (!modification(modifier.getBuilder(), page) || !modifier.finalize())
    {
        return false;
    }

    Q_EMIT m_widget->getToolManager()->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    updateDimensionScales();
    updateScaleAction();
    updateGraphics();
    offerMeasurementAnnotationsUpdate(annotations);
    return true;
}

void DimensionsPlugin::updateDimensionScales()
{
    // Temporary measurements follow the scale regions, which they lie in
    for (Dimension& dimension : m_dimensions)
    {
        if (!dimension.getPolygon().empty())
        {
            dimension.setScale(getScaleFromViewport(dimension.getPageIndex(), dimension.getPolygon().front()));
        }
    }
}

void DimensionsPlugin::drawScaleRegions(QPainter* painter,
                                        pdf::PDFInteger pageIndex,
                                        const QTransform& pagePointToDevicePointMatrix,
                                        const pdf::PDFColorConvertor& convertor) const
{
    if (!m_document || pageIndex < 0 || size_t(pageIndex) >= m_document->getCatalog()->getPageCount())
    {
        return;
    }

    const pdf::PDFObjectStorage& storage = m_document->getStorage();
    const pdf::PDFPage* page = m_document->getCatalog()->getPage(size_t(pageIndex));
    const std::vector<pdf::PDFViewport> viewports = pdf::PDFViewport::parseViewports(&storage, page);

    if (viewports.empty())
    {
        return;
    }

    const pdf::PDFReal correction = getDrawingCorrection(pageIndex);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    QFont font = getSettings().font;
    font.setPointSizeF(qMax(font.pointSizeF() * 0.9, 6.0));
    painter->setFont(font);
    const QFontMetricsF fontMetrics(painter->font());
    const qreal margin = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 3);

    for (const pdf::PDFViewport& viewport : viewports)
    {
        DimensionScale scale = getRawViewportScale(viewport, page->getUserUnit());
        if (!scale.isValid())
        {
            // Only the parts of the sheet with a usable scale are interesting
            continue;
        }

        if (!viewport.isUserRegion())
        {
            scale = applyDrawingCorrection(scale, correction);
        }

        // Scale regions of the user are blue, viewports of the drawing gray
        const QColor color = viewport.isUserRegion() ? QColor(0, 102, 204) : QColor(128, 128, 128);
        QPen pen(convertor.convert(color, false, true));
        pen.setCosmetic(true);
        pen.setWidthF(pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), viewport.isUserRegion() ? 1.5 : 1.0));
        pen.setStyle(Qt::DashLine);

        const QPolygonF devicePolygon = pagePointToDevicePointMatrix.map(QPolygonF(viewport.getBoundingBox()));
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPolygon(devicePolygon);

        QString text = scale.getDisplayName();
        if (!viewport.getName().isEmpty())
        {
            text = QString("%1: %2").arg(viewport.getName(), text);
        }
        if (!viewport.isUserRegion())
        {
            text = tr("%1 (drawing)").arg(text);
        }

        // Label is in the top left corner of the region, as it is displayed
        const QRectF deviceRect = devicePolygon.boundingRect();
        QRectF textRect = fontMetrics.boundingRect(text);
        textRect.moveTopLeft(deviceRect.topLeft() + QPointF(margin, margin));
        const QRectF backgroundRect = textRect.adjusted(-margin * 0.5, 0, margin * 0.5, 0);

        if (backgroundRect.width() > deviceRect.width() || backgroundRect.height() > deviceRect.height())
        {
            // The region is too small at this zoom for a label
            continue;
        }

        painter->setPen(Qt::NoPen);
        painter->setBrush(convertor.convert(QColor(255, 255, 255, 220), true, false));
        painter->drawRect(backgroundRect);
        painter->setPen(convertor.convert(color, false, true));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text);
    }

    painter->restore();
}

}   // namespace pdfplugin
