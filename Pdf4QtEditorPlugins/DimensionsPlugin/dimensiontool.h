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
#include <QPolygonF>

#include <functional>

class Dimension
{
public:

    enum Type
    {
        Linear,
        Perimeter,
        Area,
        Angular,
        Polyline    ///< Length of an open polyline, for example a run of a conduit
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

    /// Returns true, if definition fo given type is complete. A polyline is never
    /// complete by itself, it is finished by the user (see \p canBeFinished).
    static bool isComplete(Type type, const std::vector<QPointF>& polygon);

    /// Returns the measured value of the dimension defined by the points -
    /// the length in points, the area in square points or the angle in degrees
    /// \param type Type of the dimension
    /// \param points Points (closed polygon for the perimeter and the area)
    /// \param userUnit User unit of the page
    static pdf::PDFReal computeMeasuredValue(Type type, const std::vector<QPointF>& points, pdf::PDFReal userUnit);

    /// Returns true, if the user can finish the definition of the given type
    /// (by a double click or by the Enter key) with the given picked points
    static bool canBeFinished(Type type, const std::vector<QPointF>& polygon);

private:
    Type m_type = Linear;
    pdf::PDFInteger m_pageIndex = -1;
    pdf::PDFReal m_measuredValue = 0.0;
    std::vector<QPointF> m_polygon;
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

    Style m_style;
    int m_previewPointPixelSize;
    pdf::PDFPickTool* m_pickTool;
    bool m_isSnapToDrawing = false;
    bool m_isSnapSuppressed = false;
    bool m_isAngleLocked = false;
    ValueFormatter m_valueFormatter;
    pdf::PDFLengthEntry m_lengthEntry;
};

#endif // DIMENSIONTOOL_H
