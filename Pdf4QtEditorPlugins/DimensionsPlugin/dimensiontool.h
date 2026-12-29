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

#ifndef DIMENSIONTOOL_H
#define DIMENSIONTOOL_H

#include "dimensionunits.h"

#include "pdfwidgettool.h"
#include "pdflengthentry.h"

#include <QAction>
#include <QPainterPath>
#include <QPolygonF>

#include <functional>

class QLocale;

namespace pdf
{
class PDFAnnotation;
class PDFMeasure;
}

class Dimension
{
public:

    enum Type
    {
        Linear,
        Perimeter,
        Area,
        Angular,
        Polyline,   ///< Length of an open polyline, for example a run of a conduit
        Circle,     ///< Circle defined by its center and a point on it, the measured value is the radius
        Arc         ///< Arc of a circle defined by its start, end and a point on it, the measured value is its length
    };

    inline explicit Dimension() = default;
    inline explicit Dimension(Type type, pdf::PDFInteger pageIndex, pdf::PDFReal measuredValue, std::vector<QPointF> polygon) :
        m_type(type),
        m_pageIndex(pageIndex),
        m_measuredValue(measuredValue),
        m_polygon(qMove(polygon))
    {

    }

    Type getType() const { return m_type; }
    pdf::PDFInteger getPageIndex() const { return m_pageIndex; }
    void setPageIndex(pdf::PDFInteger pageIndex) { m_pageIndex = pageIndex; }
    pdf::PDFReal getMeasuredValue() const { return m_measuredValue; }
    const std::vector<QPointF>& getPolygon() const { return m_polygon; }

    /// Returns the scale, which is prescribed for this dimension by the document
    /// itself. It is set only for the dimensions measured inside a viewport, which
    /// defines its own measure - such a dimension must not be affected by the scale
    /// selected by the user. An invalid scale means, that the scale currently
    /// selected in the plugin applies.
    const DimensionScale& getScale() const { return m_scale; }
    void setScale(DimensionScale scale) { m_scale = qMove(scale); }

    /// Cutouts (holes) of an area, for example the islands of a parking lot.
    /// Each cutout is a closed polygon (its first point is repeated at its end).
    /// The measured value of the area is the area without the cutouts.
    const std::vector<std::vector<QPointF>>& getCutouts() const { return m_cutouts; }
    void setCutouts(std::vector<std::vector<QPointF>> cutouts) { m_cutouts = qMove(cutouts); }

    /// A circle displays its diameter instead of its radius (it was picked by its diameter)
    bool isDiameterShown() const { return m_isDiameterShown; }
    void setDiameterShown(bool isDiameterShown) { m_isDiameterShown = isDiameterShown; }

    /// Returns true, if definition fo given type is complete. A polyline is never
    /// complete by itself, it is finished by the user (see \p canBeFinished).
    static bool isComplete(Type type, const std::vector<QPointF>& polygon);

    /// Returns the measured value of the dimension defined by the points -
    /// the length in points, the area in square points or the angle in degrees
    /// \param type Type of the dimension
    /// \param points Points (closed polygon for the perimeter and the area)
    /// \param userUnit User unit of the page
    static pdf::PDFReal computeMeasuredValue(Type type, const std::vector<QPointF>& points, pdf::PDFReal userUnit);

    /// Returns the area of the cutouts (in square points), which is subtracted from the area.
    /// Cutouts overlapping each other are counted once and only inside of the outline.
    /// \param outline Closed polygon of the outline
    /// \param cutouts Closed polygons of the cutouts
    /// \param userUnit User unit of the page
    static pdf::PDFReal computeCutoutsArea(const std::vector<QPointF>& outline, const std::vector<std::vector<QPointF>>& cutouts, pdf::PDFReal userUnit);

    /// Returns the length of the edges of the cutouts (in points), which is a part of the perimeter
    /// \param outline Closed polygon of the outline
    /// \param cutouts Closed polygons of the cutouts
    /// \param userUnit User unit of the page
    static pdf::PDFReal computeCutoutsPerimeter(const std::vector<QPointF>& outline, const std::vector<std::vector<QPointF>>& cutouts, pdf::PDFReal userUnit);

    /// Computes the arc defined by its start point, end point and a point on it.
    /// Returns false, if the points lie on a line.
    /// \param points Start point, end point and a point of the arc
    /// \param[out] center Center of the circle
    /// \param[out] radius Radius of the circle
    /// \param[out] startAngle Angle of the start point (radians)
    /// \param[out] sweepAngle Signed sweep angle of the arc (radians)
    static bool getArcGeometry(const std::vector<QPointF>& points, QPointF& center, pdf::PDFReal& radius, pdf::PDFReal& startAngle, pdf::PDFReal& sweepAngle);

    /// Returns the path of a circle or of an arc (made of cubic curves) in the page
    /// coordinates, or an empty path for other types or invalid definitions
    static QPainterPath createCurvePath(Type type, const std::vector<QPointF>& points);

    /// Returns the cutouts (closed polygons) without their parts outside of the closed outline,
    /// cutouts overlapping each other are merged. Separate cutouts inside of the outline are
    /// returned as they are.
    static std::vector<std::vector<QPointF>> getNetCutouts(const std::vector<QPointF>& outline, const std::vector<std::vector<QPointF>>& cutouts);

    /// Splits the text of a measurement (for example "A = 10,837.38 sq. ft" or
    /// "L = 12'-6 1/2\"") to its numeric value and its unit, so the exported
    /// values can be summed in a spreadsheet. Feet and inches are converted
    /// to decimal feet. Returns false, if no number was recognized.
    static bool splitMeasurementText(const QString& measurementText, const QLocale& locale, double& value, QString& unit);

    /// Returns the value of a measurement annotation, which is exported into a spreadsheet.
    /// The number of the text is used when it is the measured value (it can be displayed with
    /// other rounding), otherwise the text was edited and the measured value is returned.
    /// \param annotation Measurement annotation
    /// \param measure Measure of the annotation
    /// \param isPerimeter Measurement is a perimeter, not an area
    /// \param locale Locale of the text
    /// \param[out] value Value
    /// \param[out] unit Unit of the value
    static bool getMeasurementValue(const pdf::PDFAnnotation* annotation, const pdf::PDFMeasure& measure, bool isPerimeter, const QLocale& locale, double& value, QString& unit);

    /// Returns true, if the user can finish the definition of the given type
    /// (by a double click or by the Enter key) with the given picked points
    static bool canBeFinished(Type type, const std::vector<QPointF>& polygon);

private:
    Type m_type = Linear;
    pdf::PDFInteger m_pageIndex = -1;
    pdf::PDFReal m_measuredValue = 0.0;
    std::vector<QPointF> m_polygon;
    std::vector<std::vector<QPointF>> m_cutouts;
    bool m_isDiameterShown = false;
    DimensionScale m_scale;
};

class DimensionTool : public pdf::PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = pdf::PDFWidgetTool;

public:

    enum Style
    {
        LinearHorizontal,
        LinearVertical,
        Linear,
        Polyline,   ///< Length of an open polyline
        Perimeter,
        RectanglePerimeter,
        Area,
        RectangleArea,
        Angle,
        AreaWithCutouts,    ///< Area of a polygon minus the polygons of its cutouts
        CircleRadius,       ///< Circle by its center and a point on it
        CircleDiameter,     ///< Circle by the two ends of its diameter
        Arc,                ///< Length of an arc by its start, end and a point on it
        Calibrate,  ///< Picks a line of a known real length to calibrate the scale
        ScaleRegion,///< Picks a rectangle of the sheet, which has its own scale (a detail, an enlarged plan)
        LastStyle
    };


    explicit DimensionTool(Style style, pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    /// Formatter of the measured value, which is displayed next to the cursor
    /// while the measurement is being picked. It gets the unfinished dimension.
    using ValueFormatter = std::function<QString(const Dimension&)>;

    /// Sets the formatter of the measured value displayed during picking
    void setValueFormatter(ValueFormatter formatter) { m_valueFormatter = qMove(formatter); }

    using ScaleWarningProvider = std::function<QString(pdf::PDFInteger, QPointF)>;

    /// Sets the function, which returns a warning about the scale at the point of a page
    /// (a sheet without a scale), or an empty text. The warning is displayed next to the
    /// cursor, so the user sees it before measuring a sheet in a wrong scale.
    void setScaleWarningProvider(ScaleWarningProvider provider) { m_scaleWarningProvider = qMove(provider); }

    /// Returns the warning about the scale displayed next to the cursor on the page,
    /// or an empty text (used by the tests)
    QString getScaleWarning(pdf::PDFInteger pageIndex) const;

    /// Enables snapping to the geometry of the drawing (end points, intersections, ...).
    /// While the Ctrl key is held, the snapping is suppressed, so a point can be
    /// placed freely.
    void setSnapToDrawing(bool snapToDrawing);

    /// Sets the function, which returns the scale of the sheet at a place. A length
    /// typed while the line, polyline, perimeter or area is being picked places the
    /// next point at this scale (see \ref pdf::PDFLengthEntry).
    void setLengthScaleProvider(pdf::PDFLengthEntry::ScaleProvider scaleProvider) { m_lengthEntry.setScaleProvider(qMove(scaleProvider)); }

    /// Returns the length and the angle typed by the user
    const pdf::PDFLengthEntry& getLengthEntry() const { return m_lengthEntry; }

    /// Returns true, if the direction of the next point is locked to multiples of 45 degrees (Shift is held)
    bool isAngleLocked() const { return m_isAngleLocked; }

    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;

    void drawPage(QPainter* painter,
                  pdf::PDFInteger pageIndex,
                  const pdf::PDFPrecompiledPage* compiledPage,
                  pdf::PDFTextLayoutGetter& layoutGetter,
                  const QTransform& pagePointToDevicePointMatrix,
                  const pdf::PDFColorConvertor& convertor,
                  QList<pdf::PDFRenderError>& errors) const override;

    /// Escape drops the picked points, the typed length and the contours of an
    /// unfinished area, the tool stays active (the next Escape stops it)
    virtual bool cancelPendingInput() override;

protected:
    virtual void setActiveImpl(bool active) override;

signals:
    void dimensionCreated(Dimension dimension);

    /// Emitted by the calibration tool, when the user picks a line, which has
    /// a known real length. The measured length is in points, i.e. the UserUnit
    /// of the page is already applied to it, exactly as in the measured value
    /// of a dimension.
    /// \param pageIndex Page, on which the line was picked
    /// \param points End points of the line in the page coordinates
    /// \param measuredLength Length of the line in points
    void calibrationLinePicked(pdf::PDFInteger pageIndex, std::vector<QPointF> points, pdf::PDFReal measuredLength);

    /// Emitted by the scale region tool, when the user picks the rectangle
    /// of a region of the sheet, which has its own scale
    /// \param pageIndex Page, on which the region was picked
    /// \param rectangle Region in the page coordinates
    void scaleRegionPicked(pdf::PDFInteger pageIndex, QRectF rectangle);

private:
    void onPointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint);
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);

    QPointF adjustPagePoint(QPointF pagePoint) const;

    /// Finishes the polygon or polyline being picked, if it has enough points.
    /// Returns true, if the dimension was created.
    bool finishPicking();

    /// Creates the dimension from the picked points and resets the picking
    void createDimension(pdf::PDFInteger pageIndex, std::vector<QPointF> points);

    /// Suppresses snapping to the drawing, while the Ctrl key is held
    void updateSnapSuppression(Qt::KeyboardModifiers modifiers);

    /// Locks the direction of the next point to multiples of 45 degrees, while the Shift key is held
    void updateAngleLock(Qt::KeyboardModifiers modifiers);

    /// Returns true, if the next point can be placed by a typed length
    bool isLengthEntryStyle() const;

    /// Returns true, if the length entry can process the key now
    bool isLengthEntryKey(const QKeyEvent* event) const;

    /// Returns the rotation of the page of the picked points on the screen
    pdf::PageRotation getScreenRotation() const;

    /// Returns the next point for the point under the cursor - adjusted by the style,
    /// placed by the typed length and angle, or locked to the angle
    /// \param cursorPoint Point under the cursor in the page coordinates
    /// \param previousPoint Previous picked point
    QPointF getNextPoint(const QPointF& cursorPoint, const QPointF& previousPoint) const;

    /// Places the point given by the typed length and angle. Returns true, if it was placed.
    bool placeTypedPoint();

    /// Returns true, if the dimension is defined by an arbitrary count of points
    bool isMultiPointStyle() const;
    Dimension::Type getDimensionType() const;
    pdf::PDFReal getMeasuredValue(pdf::PDFInteger pageIndex, const std::vector<QPointF>& pickedPoints) const;

    /// Area with cutouts: closes the contour being picked (the outline of the area
    /// first, then the cutouts), or creates the dimension, if no contour is picked.
    /// Returns true, if something was done.
    bool finishContour();

    /// Removes the contours of the area with cutouts picked so far
    void resetContours();

    /// Draws the preview of the area with cutouts
    void drawContoursPreview(QPainter* painter, pdf::PDFInteger pageIndex, const QTransform& pagePointToDevicePointMatrix, const pdf::PDFColorConvertor& convertor) const;

    /// Draws the text next to the cursor
    void drawCursorText(QPainter* painter, const QString& text) const;

    /// Returns the hints for the user displayed under the measured value
    QString getHintText() const;

    /// Returns help of the status bar displayed, when the tool is activated:
    /// what to click, how to finish and how to cancel
    QString getHelpText() const;

    Style m_style;
    int m_previewPointPixelSize;
    pdf::PDFPickTool* m_pickTool;

    /// Closed contours of the area with cutouts picked so far, the first
    /// is the outline of the area, the others are the cutouts
    std::vector<std::vector<QPointF>> m_contours;
    pdf::PDFInteger m_contoursPageIndex = -1;
    bool m_isCutoutOutside = false;     ///< The last cutout was refused, it was not inside of the area
    bool m_isSnapToDrawing = false;
    bool m_isSnapSuppressed = false;
    bool m_isAngleLocked = false;
    ValueFormatter m_valueFormatter;
    ScaleWarningProvider m_scaleWarningProvider;
    pdf::PDFLengthEntry m_lengthEntry;
};

#endif // DIMENSIONTOOL_H
