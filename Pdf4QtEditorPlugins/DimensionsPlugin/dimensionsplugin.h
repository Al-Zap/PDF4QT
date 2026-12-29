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

#ifndef DIMENSIONSPLUGIN_H
#define DIMENSIONSPLUGIN_H

#include "autotakeoffcontroller.h"
#include "dimensionsettings.h"
#include "dimensiontool.h"
#include "dynamicfilltool.h"
#include "markupshapecontroller.h"
#include "joistgridcontroller.h"
#include "earthworkcontroller.h"
#include "multiplycontroller.h"

#include "pdfplugin.h"

#include <QObject>

#include <functional>
#include <map>
#include <optional>

class QMenu;
class QPainter;
class QToolButton;
class ScaleDialog;

namespace pdf
{
class PDFDocumentBuilder;
class PDFViewport;
}

namespace pdfplugin
{

class DimensionsPlugin : public pdf::PDFPlugin, public pdf::IDocumentDrawInterface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "PDF4QT.DimensionsPlugin" FILE "DimensionsPlugin.json")

private:
    using BaseClass = pdf::PDFPlugin;

public:
    Q_INVOKABLE DimensionsPlugin();

    virtual void setWidget(pdf::PDFWidget* widget) override;
    virtual void setDocument(const pdf::PDFModifiedDocument& document) override;
    virtual std::vector<QAction*> getActions() const override;
    virtual QString getPluginMenuName() const override;
    virtual QString getToolbarSection() const override;
    virtual std::vector<QAction*> getToolbarActions() const override;
    virtual pdf::PDFAssistantTools getAgentTools() override;

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    /// Origin of the scale, which applies at some place of the document
    enum class ScaleSource
    {
        Default,    ///< Nothing is known, the default scale from the settings is used
        Drawing,    ///< Scale is defined by the document itself (viewport with a measure dictionary)
        Sheet,      ///< Scale was set by the user for the single sheet (page)
        Document    ///< Scale was set by the user for the whole document
    };

    /// Returns the scale of the drawing at the given point. This is the single
    /// place, where the scale is resolved: the scale defined by the document
    /// itself (a viewport, typically from CAD or Bluebeam) has the highest
    /// priority, then the scale set by the user for the sheet, and finally
    /// the scale of the whole document. Other tools, which need to convert
    /// distances on a sheet, should use this function.
    /// \param pageIndex Page index
    /// \param point Point in the default user space of the page
    /// \param source If not nullptr, the origin of the scale is returned in it
    DimensionScale getScaleForPoint(pdf::PDFInteger pageIndex, const QPointF& point, ScaleSource* source = nullptr) const;

    /// Returns the scale set by the user for the sheet (page), or the scale
    /// of the whole document, if the sheet has no scale of its own. Viewports
    /// are not taken into account.
    /// \param pageIndex Page index
    /// \param source If not nullptr, the origin of the scale is returned in it
    DimensionScale getScaleForPage(pdf::PDFInteger pageIndex, ScaleSource* source = nullptr) const;

    virtual pdf::PDFObject getMeasureAt(pdf::PDFInteger pageIndex, QPointF point) const override;

private:
    void onShowDimensionsTriggered();
    void onClearDimensionsTriggered();
    void onConvertToAnnotationsTriggered();
    void onSettingsTriggered();
    void onExportTriggered();
    void onManagePresetsTriggered();
    void onCustomScaleTriggered();

    /// Reads the scales of the sheets from their text (scale notes, scale bars) and lets
    /// the user apply them to the sheets
    void onAutoScaleTriggered();

    /// Sets the scales of the sheets in one step (Auto Scale). A sheet, whose drawing
    /// defines its scale by viewports, gets the correction of the drawing scales.
    /// \param scales Pairs of the page index and the scale of the sheet
    void applySheetScales(const std::vector<std::pair<pdf::PDFInteger, DimensionScale>>& scales);
    void onScaleMenuAboutToShow();
    void onDrawSpaceChanged();
    void onCalibrationLinePicked(pdf::PDFInteger pageIndex, std::vector<QPointF> points, pdf::PDFReal measuredLength);
    void onScaleRegionPicked(pdf::PDFInteger pageIndex, QRectF rectangle);
    void onWindowTitleChanged();
    void onDimensionCreated(Dimension dimension);
    void onDynamicFillDimensionCreated(Dimension dimension, QPointF scalePoint);

    /// Stores the measurement (its scale is already set) as an annotation or as a temporary measurement
    void storeDimension(Dimension dimension);

    /// Creates the controller of Offset, Round Corners, Convert To and Measure Drawing Line
    void createMarkupShapeController();
    void createJoistGridController();
    void createEarthworkController();

    /// Returns the unit of the elevations and of the grid of the earthwork for the length
    /// unit of the measurements: feet for the imperial units, meters for the metric ones
    static DimensionUnit getElevationUnit(const DimensionUnit& lengthUnit);

    /// Creates the controller of Auto Takeoff (proposals of runs and areas of the drawing)
    void createAutoTakeoffController();

    /// Creates the measured markups of the accepted proposals of Auto Takeoff in one
    /// modification of the document and assigns their takeoff items
    std::vector<pdf::PDFObjectReference> createAutoTakeoffMarkups(const std::vector<AutoTakeoffController::Markup>& markups, const pdf::PDFTakeoffItemLibrary& library);

    /// Returns the measurement of a markup converted to a measurement, or of a line of the drawing
    pdf::PDFMarkupShapes::Measurement createShapeMeasurement(pdf::PDFInteger pageIndex, pdf::PDFMarkupShapes::Target target, const std::vector<QPointF>& points) const;

    /// Returns the dimension of the points (a closed area, or a length)
    Dimension createShapeDimension(pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea) const;

    void updateActions();
    void updateGraphics();
    void updateScaleAction();

    /// Creates the scale button in the status bar of the main window. The scale
    /// is then always visible and it can be changed by a single click.
    void createStatusBarButton();

    /// Returns the page, which the user is currently looking at - the page
    /// in the middle of the view, or the page, which occupies the largest
    /// part of the view
    pdf::PDFInteger getCurrentPageIndex() const;

    /// Returns the key of the sheet, under which its scale is remembered,
    /// see \p DocumentIdentity::createPageKey. The keys are cached.
    QString getPageKey(pdf::PDFInteger pageIndex) const;

    /// The key of a sheet is computed from its content, so a header, footer, Bates number,
    /// watermark, redaction or OCR layer changes it. Scales of the sheets, whose page objects
    /// stayed the same, are kept under their new keys. \p previousKeys maps the page objects
    /// to their keys before the change.
    void carryOverPageScales(const std::map<pdf::PDFObjectReference, QString>& previousKeys);

    /// Returns the scale set by the user for the sheet, or nullptr
    const SheetScale* findPageScale(pdf::PDFInteger pageIndex) const;

    /// Returns the correction of the scales defined by the drawing on the page
    /// (1.0, if the drawing is not corrected)
    pdf::PDFReal getDrawingCorrection(pdf::PDFInteger pageIndex) const;

    /// Returns true, if the scales of the drawing on the page are corrected
    bool isDrawingCorrected(pdf::PDFInteger pageIndex) const;

    /// Returns the single scale defined by the viewports of the page (without
    /// the correction), or an invalid scale, if the page defines no scale or
    /// more different scales
    DimensionScale getSingleRawViewportScale(pdf::PDFInteger pageIndex) const;

    /// Smallest width and height of a viewport (and of a scale region), in which
    /// a scale is recognized. CAD applications plot also viewports, which are just
    /// a sliver - nothing can be measured in them.
    static constexpr pdf::PDFReal MINIMAL_SCALE_REGION_SIZE = 4.0;

    /// Scale region of a sheet drawn by the user - a part of the sheet drawn
    /// in its own scale (a detail, an enlarged plan). It is stored in the document
    /// as a viewport with a measure dictionary (VP entry of the page), so other
    /// applications see its scale too.
    struct ScaleRegion
    {
        size_t index = 0;           ///< Index in the VP array of the page
        QRectF rectangle;           ///< Region in the page coordinates
        QString name;
        DimensionScale scale;       ///< Scale of the region (invalid, if it can't be interpreted)
    };

    /// Returns the scale regions drawn by the user on the page, in the order of the VP array
    std::vector<ScaleRegion> getScaleRegions(pdf::PDFInteger pageIndex) const;

    /// Returns the scale region, whose scale applies at the point, i.e. there is
    /// no viewport of the drawing with its own scale over it at the point
    std::optional<ScaleRegion> getScaleRegionAt(pdf::PDFInteger pageIndex, const QPointF& point) const;

    /// Adds a new scale region to the page (\p index has no value), or replaces
    /// the region at the index. The document is modified, the saved measurements
    /// are offered to be updated.
    bool writeScaleRegion(pdf::PDFInteger pageIndex, std::optional<size_t> index, const QRectF& rectangle, const QString& name, const DimensionScale& scale);

    /// Removes the scale region at the index of the VP array of the page
    bool removeScaleRegion(pdf::PDFInteger pageIndex, size_t index);

    /// Modifies the viewports of the page in a single modification of the document
    bool modifyScaleRegions(pdf::PDFInteger pageIndex, const std::function<bool(pdf::PDFDocumentBuilder*, pdf::PDFObjectReference)>& modification);

    /// Temporary measurements get the scales of the regions, in which they lie
    void updateDimensionScales();

    /// Outlines the scale regions and the viewports of the drawing with a scale
    void drawScaleRegions(QPainter* painter, pdf::PDFInteger pageIndex, const QTransform& pagePointToDevicePointMatrix, const pdf::PDFColorConvertor& convertor) const;

    /// Returns the UserUnit of the page (1.0 for an invalid page)
    pdf::PDFReal getUserUnit(pdf::PDFInteger pageIndex) const;

    /// Returns the polygon closed by its first point
    static std::vector<QPointF> getClosedPolygon(std::vector<QPointF> polygon);

    /// Returns the path of an area with its cutouts as further subpaths (even-odd rule)
    static QPainterPath getAreaPath(const Dimension& dimension);

    /// Returns the vertices of a polygon (polyline) approximating the path of a circle
    /// (an arc) for the viewers, which do not know the Path entry of the annotations
    static QPolygonF getCurveVertices(const QPainterPath& path);

    /// Returns the Path entry of an annotation (PDF 2.0) describing the path
    static pdf::PDFObject createPathObject(const QPainterPath& path);

    /// Returns the text describing the scale of the sheet without the scale regions
    QString getSheetScaleText(pdf::PDFInteger pageIndex) const;

    /// Measurement annotation, which should follow the scale in effect
    struct MeasurementAnnotation
    {
        pdf::PDFObjectReference reference;
        Dimension dimension;            ///< Dimension, which the annotation displays
        QString contents;               ///< Displayed text
        bool isTextRecognized = true;   ///< Text is exactly the value written by this plugin
        bool isUnscaled = false;        ///< The annotation was drawn before any scale was set
    };

    /// Measurement annotations selected by \ref getMeasurementAnnotations
    enum class MeasurementSelection
    {
        CurrentScale,   ///< Measured with the scale currently in effect, or without any scale
        All             ///< All measurements of the document
    };

    /// Returns the measurement annotations of the document
    /// \param selection Selection of the annotations
    std::vector<MeasurementAnnotation> getMeasurementAnnotations(MeasurementSelection selection = MeasurementSelection::CurrentScale) const;

    /// Returns the scale factor stored in the measure of the annotation (1.0 is the real
    /// size of the paper), or zero, if the annotation has no measure in a known unit
    pdf::PDFReal getStoredScaleFactor(pdf::PDFObjectReference annotation, pdf::PDFInteger pageIndex) const;

    /// Returns true, if the measure of the annotation gives other values, than the scale of the dimension
    bool isStoredMeasureDifferent(pdf::PDFObjectReference annotation, const Dimension& dimension) const;

    /// Returns the annotations, whose values differ from the values measured with the scale in effect
    std::vector<MeasurementAnnotation> getOutdatedMeasurements(const std::vector<MeasurementAnnotation>& annotations) const;

    /// Offers the user to update the measurement annotations, whose measured
    /// value has changed by the change of the scale
    /// \param annotations Annotations collected before the scale was changed
    void offerMeasurementAnnotationsUpdate(const std::vector<MeasurementAnnotation>& annotations);

    /// Returns the layouts of joists and grids laid at another scale than their sheet has now,
    /// and the layouts of the measurements, which are going to be measured again
    std::vector<pdf::PDFObjectReference> getStaleLayouts(const std::vector<MeasurementAnnotation>& changedAnnotations) const;

    /// Measures the annotations again with the scale in effect and lays the stale layouts
    /// of joists and grids again (a single step of the undo history)
    void updateMeasurementAnnotations(const std::vector<MeasurementAnnotation>& annotations);

    /// Returns the measurements of the sheets with a scale, which were not measured with it
    std::vector<MeasurementAnnotation> getMeasurementsWithOtherScale() const;

    /// Returns the text describing the scale of the current sheet, which
    /// is displayed in the status bar, for example "1 in = 20 ft (from drawing)"
    QString getCurrentScaleText() const;

    /// Returns the scale for the display to the user. A scale like 1 mm = 1 mm (a ratio,
    /// both sides in the same unit, for example the default scale of an unscaled sheet)
    /// is shown in the inches, if the measurements are in the imperial units.
    /// The ratio is not changed.
    DimensionScale getScaleForDisplay(const DimensionScale& scale) const;

    /// Returns the distinct scales defined by the viewports of the page
    /// \param includeUserRegions Include the scale regions drawn by the user
    std::vector<DimensionScale> getViewportScales(pdf::PDFInteger pageIndex, bool* isUnitAssumed = nullptr, bool includeUserRegions = false) const;

    /// Shows the scale dialog for the scale either calibrated or entered by the user
    /// and applies the result
    /// \param dialog Scale dialog
    /// \param pageIndex Sheet, on which the scale was calibrated or entered
    /// \param drawingScale Scale defined by the drawing at the calibrated line
    ///        (without the correction), see \p setScale
    /// \param isCalibration The scale was calibrated by a picked line
    void execScaleDialog(ScaleDialog& dialog, pdf::PDFInteger pageIndex, const DimensionScale& drawingScale, bool isCalibration);

    const DimensionsPluginSettings& getSettings() const { return m_settingsStorage.getSettings(); }

    /// Sets the scale currently in effect, remembers it for the current document,
    /// if it is requested by the settings, and stores everything to the application
    /// settings
    /// \param scale New scale
    /// \param isThisSheetOnly Apply the scale to the sheet (page) only
    /// \param pageIndex Sheet, on which the scale was calibrated or selected
    /// \param drawingScale Scale defined by the drawing itself (a viewport) at the
    ///        place, where the scale was calibrated, without the correction. If it is
    ///        valid, then the user overrides the scale of the drawing, for example
    ///        because the sheet was printed at a different size, so the scales of the
    ///        drawing are corrected in the same ratio.
    void setScale(const DimensionScale& scale, bool isThisSheetOnly, pdf::PDFInteger pageIndex, const DimensionScale& drawingScale);

    /// Stores the scale of the whole document and of the sheets in the settings
    void storeDocumentScale(bool keepPageScales);

    /// Selects the scale for the currently opened document. The scale remembered
    /// for the document has the highest priority, then the scale defined by the
    /// measure dictionary of the document, and finally the default scale from
    /// the settings. The scale of the previously opened document is never reused.
    void applyDocumentScale();

    /// Selects the units of the measurements by the scale defined by the
    /// drawing (feet for a drawing in feet), unless the user has selected
    /// the units in the settings
    void applyUnitsOfDrawing();

    /// Returns the scale defined by the measure dictionaries of the document.
    /// If the document defines more than one different scale, then a single
    /// scale cannot represent it and an invalid scale is returned - such
    /// measurements are resolved for each measurement separately,
    /// see \p getScaleFromViewport.
    DimensionScale getScaleFromDocument() const;

    /// Returns the scale of the settings used, when no scale is set
    DimensionScale getDefaultScale() const;

    /// Returns the scale prescribed by the viewport, in which the point lies,
    /// or an invalid scale, if the point does not lie in a viewport with
    /// a usable measure. The correction of the drawing set by the user is applied.
    /// \param pageIndex Page index
    /// \param point Point in the default user space of the page
    DimensionScale getScaleFromViewport(pdf::PDFInteger pageIndex, const QPointF& point) const;

    /// Returns the scale prescribed by the viewport, in which the point lies,
    /// exactly as it is defined by the document (without the correction)
    /// \param pageIndex Page index
    /// \param point Point in the default user space of the page
    /// \param isUserRegion If not nullptr, it is set to true, if the scale is defined by a scale region of the user
    DimensionScale getRawScaleFromViewport(pdf::PDFInteger pageIndex, const QPointF& point, bool* isUserRegion = nullptr) const;

    /// Returns the scale with the real value multiplied by the correction
    static DimensionScale applyDrawingCorrection(const DimensionScale& scale, pdf::PDFReal correction);

    /// Returns the scale defined by a viewport of a page, without the calibration.
    /// Returns an invalid scale, if the viewport does not define a usable scale.
    /// \param viewport Viewport
    /// \param userUnit Value of the UserUnit entry of the page
    /// \param[out] isUnitAssumed Set to true, if the drawing does not tell its
    ///             unit and the unit was estimated
    static DimensionScale getRawViewportScale(const pdf::PDFViewport& viewport, pdf::PDFReal userUnit, bool* isUnitAssumed = nullptr);

    /// Returns the scale, which applies to the dimension - either the scale
    /// prescribed by the document, or the scale currently selected by the user
    /// \param dimension Dimension
    DimensionScale getEffectiveScale(const Dimension& dimension) const;

    /// Returns true, if the measurements can be stored in the document
    /// as annotations
    bool canCreateAnnotations() const;

    /// Tools of the agent connection (scale and measurements by an AI agent)
    pdf::PDFAssistantToolResult agentGetSheetScale(const QJsonObject& input) const;
    pdf::PDFAssistantToolResult agentSetSheetScale(const QJsonObject& input);
    pdf::PDFAssistantToolResult agentAddMeasurement(const QJsonObject& input);

    /// Subject of the measurement annotations created by an agent (empty = the type of the measurement)
    QString m_agentSubject;

    /// Last measurement annotation created
    pdf::PDFObjectReference m_lastCreatedAnnotation;

    /// Stores the measurements in the document as measurement annotations.
    /// All of them are written in a single modification of the document, so
    /// the whole operation can be undone at once. Returns true, if at least
    /// one annotation was created and the document was really modified.
    /// \param dimensions Dimensions to be stored
    /// \param notCreated If it is not nullptr, then the dimensions, which were
    ///        not stored in the document, are returned in it
    bool createDimensionAnnotations(const std::vector<Dimension>& dimensions, std::vector<Dimension>* notCreated = nullptr);

    /// Creates a single measurement annotation using the builder. The caller is
    /// responsible for finalizing the modification of the document. Returns true,
    /// if the annotation was really created.
    /// \param builder Document builder
    /// \param dimension Dimension
    bool createDimensionAnnotation(pdf::PDFDocumentBuilder* builder, const Dimension& dimension);

    /// Creates the measure dictionary, which describes the scale and units used
    /// for the dimension, so external applications can interpret the created
    /// annotation
    /// \param dimension Dimension, for which is the measure created
    pdf::PDFObject createMeasureDictionary(const Dimension& dimension) const;

    /// Creates the measure dictionary, which describes the scale in the units of the measurements
    /// \param scale Scale
    /// \param userUnit UserUnit of the page
    pdf::PDFObject createMeasureDictionary(const DimensionScale& scale, pdf::PDFReal userUnit) const;

    /// Returns the text displayed for the dimension, for example "12.50 m"
    /// \param dimension Dimension
    /// \param isPerimeterOfAreaShown The text of an area contains its perimeter too
    QString getDimensionText(const Dimension& dimension, bool isPerimeterOfAreaShown = true) const;

    /// Returns the localized name of the dimension type
    /// \param type Dimension type
    static QString getDimensionTypeName(Dimension::Type type);

    /// Collects the measurements, which are stored in the document
    /// as measurement annotations
    std::vector<QStringList> getAnnotationExportRows() const;

    std::array<DimensionTool*, DimensionTool::LastStyle> m_dimensionTools;
    DynamicFillTool* m_dynamicFillTool = nullptr;
    MultiplyController* m_multiplyController = nullptr;
    MarkupShapeController* m_markupShapeController = nullptr;
    JoistGridController* m_joistGridController = nullptr;
    EarthworkController* m_earthworkController = nullptr;
    AutoTakeoffController* m_autoTakeoffController = nullptr;
    std::vector<Dimension> m_dimensions;

    QAction* m_showDimensionsAction;
    QAction* m_clearDimensionsAction;
    QAction* m_convertToAnnotationsAction;
    QAction* m_exportAction;
    QAction* m_scaleAction;
    QAction* m_autoScaleAction = nullptr;
    QAction* m_settingsAction;
    QMenu* m_scaleMenu;
    QAction* m_scalePerSheetAction;
    QAction* m_snapToDrawingAction;
    QAction* m_showScaleRegionsAction;
    QToolButton* m_statusBarScaleButton;
    pdf::PDFInteger m_statusBarPageIndex;

    DimensionsSettingsStorage m_settingsStorage;

    /// Identification of the currently opened document, under which its scale
    /// is remembered in the application settings
    DocumentIdentity m_documentIdentity;

    /// Scale currently in effect. It is not a part of the settings, because it
    /// belongs to the opened document and must not leak to another one.
    DimensionScale m_scale;

    /// Origin of the scale of the whole document
    ScaleSource m_scaleSource = ScaleSource::Default;

    /// Correction of the scales defined by the drawing for the whole document,
    /// zero, if it is not set (see \p SheetScale::drawingCorrection)
    pdf::PDFReal m_drawingCorrection = 0.0;

    /// Scales set by the user for single sheets (pages) of the current document,
    /// the key is the key of the sheet (see \p DocumentIdentity::createPageKey)
    std::map<QString, SheetScale> m_pageScales;

    /// Cached keys of the sheets of the current document, by page index
    mutable std::vector<QString> m_pageKeys;

    /// Page objects, whose keys are in m_pageKeys (same indices)
    mutable std::vector<pdf::PDFObjectReference> m_pageKeyReferences;
};

}   // namespace pdfplugin

#endif // DIMENSIONSPLUGIN_H
