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

#include "dimensiontool.h"
#include "pdfwidgetutils.h"
#include "pdfdrawwidget.h"
#include "pdfcms.h"
#include "pdfmeasure.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfdynamicfill.h"
#include "pdfutils.h"

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QLocale>
#include <QRegularExpression>
#include <QMouseEvent>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>

DimensionTool::DimensionTool(Style style, pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_style(style),
    m_previewPointPixelSize(0),
    m_pickTool(nullptr)
{
    const bool isRectanglePicking = style == RectanglePerimeter || style == RectangleArea || style == ScaleRegion;
    const pdf::PDFPickTool::Mode pickingMode = isRectanglePicking ? pdf::PDFPickTool::Mode::Rectangles : pdf::PDFPickTool::Mode::Points;
    m_pickTool = new pdf::PDFPickTool(proxy, pickingMode, this);
    addTool(m_pickTool);
    connect(m_pickTool, &pdf::PDFPickTool::pointPicked, this, &DimensionTool::onPointPicked);
    connect(m_pickTool, &pdf::PDFPickTool::rectanglePicked, this, &DimensionTool::onRectanglePicked);
    m_previewPointPixelSize = pdf::PDFWidgetUtils::scaleDPI_x(proxy->getWidget(), 5);

    // Measuring on a plan is exact only when the points lie exactly on the drawing
    setSnapToDrawing(true);

    // Horizontal and vertical lines have their direction, only the length is typed
    m_lengthEntry.setAngleEnabled(style != LinearHorizontal && style != LinearVertical);

    // Ortho mode and polar tracking of the status bar (F8, F10) guide the next point
    m_pickTool->setDraftingAidsEnabled(!isRectanglePicking && style != LinearHorizontal && style != LinearVertical);
}

void DimensionTool::setSnapToDrawing(bool snapToDrawing)
{
    m_isSnapToDrawing = snapToDrawing;
    m_pickTool->setSnapToPageGeometry(snapToDrawing);
}

void DimensionTool::updateSnapSuppression(Qt::KeyboardModifiers modifiers)
{
    const bool isSnapSuppressed = modifiers.testFlag(Qt::ControlModifier);

    if (m_isSnapSuppressed != isSnapSuppressed)
    {
        m_isSnapSuppressed = isSnapSuppressed;
        m_pickTool->setSnapToPageGeometrySuppressed(isSnapSuppressed);
    }
}

void DimensionTool::updateAngleLock(Qt::KeyboardModifiers modifiers)
{
    const bool isAngleLocked = modifiers.testFlag(Qt::ShiftModifier) && isLengthEntryStyle() && m_lengthEntry.isAngleEnabled();

    if (m_isAngleLocked != isAngleLocked)
    {
        m_isAngleLocked = isAngleLocked;
        Q_EMIT getProxy()->repaintNeeded();
    }
}

bool DimensionTool::isLengthEntryStyle() const
{
    switch (m_style)
    {
        case LinearHorizontal:
        case LinearVertical:
        case Linear:
        case Polyline:
        case Perimeter:
        case Area:
            return true;

        default:
            return false;
    }
}

bool DimensionTool::isLengthEntryKey(const QKeyEvent* event) const
{
    // A length can be typed only after the first point is picked
    return isLengthEntryStyle() && !m_pickTool->getPickedPoints().empty() && m_lengthEntry.isKeyUsed(event);
}

pdf::PageRotation DimensionTool::getScreenRotation() const
{
    const pdf::PDFPage* page = getDocument() ? getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex()) : nullptr;
    if (!page)
    {
        return getProxy()->getPageRotation();
    }

    return pdf::getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
}

QPointF DimensionTool::getNextPoint(const QPointF& cursorPoint, const QPointF& previousPoint) const
{
    const QPointF adjustedPoint = adjustPagePoint(cursorPoint);

    if (!isLengthEntryStyle() || (m_lengthEntry.isEmpty() && !m_isAngleLocked))
    {
        return adjustedPoint;
    }

    // A polygon is closed by its first point, the lock must not move it away
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    const bool isClosed = getDimensionType() == Dimension::Perimeter || getDimensionType() == Dimension::Area;
    if (m_lengthEntry.isEmpty() && isClosed && !points.empty() && adjustedPoint == points.front())
    {
        return adjustedPoint;
    }

    return m_lengthEntry.getNextPoint(m_pickTool->getPageIndex(), previousPoint, adjustedPoint, getScreenRotation(), m_isAngleLocked);
}

bool DimensionTool::placeTypedPoint()
{
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    const pdf::PDFInteger pageIndex = m_pickTool->getPageIndex();
    if (points.empty() || pageIndex < 0)
    {
        return false;
    }

    const QPointF previousPoint = points.back();
    if (!m_lengthEntry.isValid(pageIndex, previousPoint))
    {
        Q_EMIT messageDisplayRequest(tr("'%1' is not a length, or the scale of the sheet is not known.").arg(m_lengthEntry.getLengthText()), 4000);
        return false;
    }

    // Without a typed angle, the point lies in the direction of the cursor
    QPointF cursorPoint = previousPoint + QPointF(1.0, 0.0);
    QPointF cursorPagePoint;
    if (getProxy()->getPageUnderPoint(m_pickTool->getSnappedPoint().toPoint(), &cursorPagePoint) == pageIndex)
    {
        cursorPoint = cursorPagePoint;
    }

    const QPointF point = getNextPoint(cursorPoint, previousPoint);
    m_lengthEntry.clear();
    m_pickTool->pickPoint(pageIndex, point);
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void DimensionTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    // Keys of the typed length must not trigger the shortcuts
    if (isLengthEntryKey(event))
    {
        event->accept();
        return;
    }

    BaseClass::shortcutOverrideEvent(widget, event);
}

void DimensionTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Control)
    {
        updateSnapSuppression(event->modifiers() & ~Qt::ControlModifier);
    }
    if (event->key() == Qt::Key_Shift)
    {
        updateAngleLock(event->modifiers() & ~Qt::ShiftModifier);
    }

    BaseClass::keyReleaseEvent(widget, event);
}

void DimensionTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    updateSnapSuppression(event->modifiers());
    updateAngleLock(event->modifiers());

    if (event->button() == Qt::RightButton)
    {
        // Right button resets the picking, the typed length too
        m_lengthEntry.clear();
    }

    BaseClass::mousePressEvent(widget, event);
}

void DimensionTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    updateSnapSuppression(event->modifiers());
    updateAngleLock(event->modifiers());
    BaseClass::mouseMoveEvent(widget, event);
}

bool DimensionTool::isMultiPointStyle() const
{
    return m_style == Polyline || m_style == Perimeter || m_style == Area || m_style == AreaWithCutouts;
}

void DimensionTool::setActiveImpl(bool active)
{
    // Contours of an unfinished area with cutouts are dropped with the tool
    resetContours();
    BaseClass::setActiveImpl(active);

    if (active)
    {
        Q_EMIT messageDisplayRequest(getHelpText(), 25000);
    }
}

QString DimensionTool::getHelpText() const
{
    switch (m_style)
    {
        case LinearHorizontal:
        case LinearVertical:
        case Linear:
            return tr("Click the start, then the end, or type a length and press Enter. Shift locks the angle, Esc stops.");

        case Polyline:
            return tr("Click the points of the line, double click or press Enter to finish. Backspace removes a point, Esc drops the line.");

        case Perimeter:
        case Area:
            return tr("Click the corners, double click or press Enter to finish. Backspace removes a corner, Esc drops the shape.");

        case AreaWithCutouts:
            return tr("Click the corners of the outline and press Enter, then each cutout the same way. Enter once more finishes the area.");

        case RectanglePerimeter:
        case RectangleArea:
            return tr("Click two opposite corners of the rectangle. Esc stops the tool.");

        case Angle:
            return tr("Click three points, the corner of the angle is the second one. Esc stops the tool.");

        case CircleRadius:
            return tr("Click the center of the circle, then a point on it. Esc stops the tool.");

        case CircleDiameter:
            return tr("Click the two ends of the diameter. Esc stops the tool.");

        case Arc:
            return tr("Click the start and the end of the arc, then any point on it. Esc stops the tool.");

        case Calibrate:
            return tr("Click the two ends of a line, whose real length you know (a dimension or a scale bar), then enter its length.");

        case ScaleRegion:
            return tr("Click two opposite corners around the detail, then enter its scale. Esc stops the tool.");

        case LastStyle:
            break;
    }

    return QString();
}

bool DimensionTool::cancelPendingInput()
{
    const bool hasInput = !m_pickTool->getPickedPoints().empty() || !m_contours.empty() || !m_lengthEntry.isEmpty();
    if (!hasInput)
    {
        return false;
    }

    m_lengthEntry.clear();
    resetContours();
    m_pickTool->resetTool();
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void DimensionTool::resetContours()
{
    m_contours.clear();
    m_contoursPageIndex = -1;
    m_isCutoutOutside = false;
}

bool DimensionTool::finishContour()
{
    std::vector<QPointF> points = m_pickTool->getPickedPoints();
    points.erase(std::unique(points.begin(), points.end()), points.end());

    if (points.size() > 1 && points.front() == points.back())
    {
        points.pop_back();
    }

    if (points.size() < 3)
    {
        if (m_contours.empty())
        {
            return false;
        }

        // Nothing is being picked (or just a single point by the first click of
        // a double click), the area is finished with the cutouts picked so far
        std::vector<QPointF> outline = m_contours.front();
        std::vector<std::vector<QPointF>> cutouts(std::next(m_contours.begin()), m_contours.end());
        cutouts = Dimension::getNetCutouts(outline, cutouts);
        const pdf::PDFInteger pageIndex = m_contoursPageIndex;
        const pdf::PDFReal userUnit = getDocument()->getCatalog()->getPage(pageIndex)->getUserUnit();
        const pdf::PDFReal area = Dimension::computeMeasuredValue(Dimension::Area, outline, userUnit) - Dimension::computeCutoutsArea(outline, cutouts, userUnit);

        Dimension dimension(Dimension::Area, pageIndex, qMax(area, 0.0), qMove(outline));
        dimension.setCutouts(qMove(cutouts));

        resetContours();
        m_pickTool->resetTool();
        Q_EMIT dimensionCreated(qMove(dimension));
        return true;
    }

    const pdf::PDFInteger pageIndex = m_pickTool->getPageIndex();
    if (!m_contours.empty() && pageIndex != m_contoursPageIndex)
    {
        // A contour on another page starts a new area
        resetContours();
    }

    points.push_back(points.front());
    m_isCutoutOutside = false;

    if (m_contours.empty())
    {
        m_contours.push_back(qMove(points));
        m_contoursPageIndex = pageIndex;
    }
    else if (!Dimension::getNetCutouts(m_contours.front(), { points }).empty())
    {
        // Only the part of the cutout inside of the area is subtracted
        m_contours.push_back(qMove(points));
    }
    else
    {
        // The cutout lies outside of the area, it is left out
        m_isCutoutOutside = true;
    }

    m_pickTool->resetTool();
    return true;
}

void DimensionTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Control)
    {
        updateSnapSuppression(event->modifiers() | Qt::ControlModifier);
    }
    if (event->key() == Qt::Key_Shift)
    {
        updateAngleLock(event->modifiers() | Qt::ShiftModifier);
    }

    // Typed length and angle of the next point (Enter places the point,
    // Esc clears the typed text, Backspace removes the last character)
    if (isLengthEntryKey(event))
    {
        if (m_lengthEntry.keyPressEvent(event) == pdf::PDFLengthEntry::KeyResult::Commit)
        {
            placeTypedPoint();
        }

        event->accept();
        Q_EMIT getProxy()->repaintNeeded();
        return;
    }

    if (isMultiPointStyle())
    {
        switch (event->key())
        {
            case Qt::Key_Return:
            case Qt::Key_Enter:
                if (m_style == AreaWithCutouts ? finishContour() : finishPicking())
                {
                    event->accept();
                    return;
                }
                break;

            case Qt::Key_Backspace:
                if (!m_pickTool->getPickedPoints().empty())
                {
                    m_pickTool->removeLastPickedPoint();
                    event->accept();
                    return;
                }

                if (m_style == AreaWithCutouts && !m_contours.empty())
                {
                    // The last closed contour is removed
                    m_contours.pop_back();
                    m_isCutoutOutside = false;
                    if (m_contours.empty())
                    {
                        resetContours();
                    }
                    Q_EMIT getProxy()->repaintNeeded();
                    event->accept();
                    return;
                }
                break;

            default:
                break;
        }
    }
    else if (event->key() == Qt::Key_Backspace && !m_pickTool->getPickedPoints().empty())
    {
        m_pickTool->removeLastPickedPoint();
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(widget, event);
}

void DimensionTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The first click of the double click has already picked the last point
    if (isMultiPointStyle() && event->button() == Qt::LeftButton && (m_style == AreaWithCutouts ? finishContour() : finishPicking()))
    {
        event->accept();
        return;
    }

    BaseClass::mouseDoubleClickEvent(widget, event);
}

bool DimensionTool::finishPicking()
{
    std::vector<QPointF> points = m_pickTool->getPickedPoints();

    // Points picked twice at the same place (for example by the double click)
    // do not define anything
    points.erase(std::unique(points.begin(), points.end()), points.end());

    const Dimension::Type type = getDimensionType();
    if (type == Dimension::Perimeter || type == Dimension::Area)
    {
        if (points.size() > 1 && points.front() == points.back())
        {
            points.pop_back();
        }

        if (points.size() < 3)
        {
            return false;
        }

        points.push_back(points.front());
    }

    if (!Dimension::canBeFinished(type, points))
    {
        return false;
    }

    createDimension(m_pickTool->getPageIndex(), qMove(points));
    return true;
}

void DimensionTool::createDimension(pdf::PDFInteger pageIndex, std::vector<QPointF> points)
{
    for (QPointF& point : points)
    {
        point = adjustPagePoint(point);
    }

    bool isDiameterShown = false;
    if (m_style == CircleDiameter && points.size() == 2)
    {
        // The circle is stored by its center and a point on it
        points = { (points.front() + points.back()) * 0.5, points.back() };
        isDiameterShown = true;
    }

    if (m_style == Arc)
    {
        QPointF center;
        pdf::PDFReal radius = 0.0;
        pdf::PDFReal startAngle = 0.0;
        pdf::PDFReal sweepAngle = 0.0;
        if (!Dimension::getArcGeometry(points, center, radius, startAngle, sweepAngle))
        {
            // Points on a line do not define an arc, the last point is picked again
            m_pickTool->removeLastPickedPoint();
            return;
        }
    }

    if ((m_style == CircleRadius || m_style == CircleDiameter) && points.front() == points.back())
    {
        // Circle without a radius
        m_pickTool->removeLastPickedPoint();
        return;
    }

    pdf::PDFReal measuredValue = getMeasuredValue(pageIndex, points);

    if (m_style == Calibrate)
    {
        // Calibration does not create a dimension, the picked length is only
        // used to derive the scale of the drawing
        Q_EMIT calibrationLinePicked(pageIndex, points, measuredValue);
    }
    else
    {
        Dimension dimension(getDimensionType(), pageIndex, measuredValue, qMove(points));
        dimension.setDiameterShown(isDiameterShown);
        Q_EMIT dimensionCreated(qMove(dimension));
    }

    m_pickTool->resetTool();
}

void DimensionTool::drawPage(QPainter* painter,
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

    if (m_style == AreaWithCutouts && m_contoursPageIndex == pageIndex)
    {
        drawContoursPreview(painter, pageIndex, pagePointToDevicePointMatrix, convertor);
    }

    const QString scaleWarning = getScaleWarning(pageIndex);
    const std::vector<QPointF>& pickedPoints = m_pickTool->getPickedPoints();
    const bool isRectangleStyle = m_style == RectanglePerimeter || m_style == RectangleArea || m_style == ScaleRegion;
    if (!scaleWarning.isEmpty() && (pickedPoints.empty() || isRectangleStyle))
    {
        // Nothing is measured yet, the warning is displayed alone
        drawCursorText(painter, scaleWarning);
    }

    if (m_pickTool->getPageIndex() != pageIndex)
    {
        // Other page, nothing to draw
        return;
    }

    if (isRectangleStyle)
    {
        // Nothing to draw, picking tool is already drawing picked rectangle
        return;
    }

    const bool isCircle = m_style == CircleRadius || m_style == CircleDiameter;
    const bool isArc = m_style == Arc;

    painter->setPen(convertor.convert(QColor(Qt::black), false, true));
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    for (size_t i = 1; i < points.size(); ++i)
    {
        painter->drawLine(pagePointToDevicePointMatrix.map(points[i - 1]), pagePointToDevicePointMatrix.map(points[i]));
    }

    std::vector<QPointF> previewPoints = points;

    if (!points.empty())
    {
        QTransform inverted = pagePointToDevicePointMatrix.inverted();
        QPointF adjustedPoint = getNextPoint(inverted.map(m_pickTool->getSnappedPoint()), points.back());
        previewPoints.push_back(adjustedPoint);

        const Dimension::Type type = getDimensionType();
        const bool isClosed = type == Dimension::Perimeter || type == Dimension::Area;

        if (isCircle)
        {
            // Circle as it would be created now, with its radius or diameter
            std::vector<QPointF> circlePoints = { points.front(), adjustedPoint };
            if (m_style == CircleDiameter)
            {
                circlePoints.front() = (points.front() + adjustedPoint) * 0.5;
            }
            painter->drawLine(pagePointToDevicePointMatrix.map(points.front()), pagePointToDevicePointMatrix.map(adjustedPoint));
            painter->save();
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(pagePointToDevicePointMatrix.map(Dimension::createCurvePath(Dimension::Circle, circlePoints)));
            painter->restore();
            previewPoints = qMove(circlePoints);
        }
        else if (isArc && previewPoints.size() == 3)
        {
            const QPainterPath arcPath = Dimension::createCurvePath(Dimension::Arc, previewPoints);
            painter->save();
            painter->setBrush(Qt::NoBrush);
            if (arcPath.isEmpty())
            {
                painter->drawLine(pagePointToDevicePointMatrix.map(points.front()), pagePointToDevicePointMatrix.map(points.back()));
            }
            else
            {
                painter->drawPath(pagePointToDevicePointMatrix.map(arcPath));
            }
            painter->restore();
        }
        else
        {
            painter->drawLine(pagePointToDevicePointMatrix.map(points.back()), pagePointToDevicePointMatrix.map(adjustedPoint));
        }

        if (isClosed && previewPoints.size() > 2)
        {
            // Closing edge of the polygon, as it would be created now
            QPen closingPen = painter->pen();
            closingPen.setStyle(Qt::DashLine);
            painter->save();
            painter->setPen(closingPen);
            painter->drawLine(pagePointToDevicePointMatrix.map(adjustedPoint), pagePointToDevicePointMatrix.map(points.front()));
            painter->restore();
            previewPoints.push_back(points.front());
        }

        // The measured value is displayed next to the cursor, so the user sees
        // the result before the point is picked
        bool isValueDefined = previewPoints.size() >= 2;
        if (type == Dimension::Angular)
        {
            isValueDefined = previewPoints.size() == 3;
        }
        else if (type == Dimension::Arc)
        {
            QPointF center;
            pdf::PDFReal radius = 0.0;
            pdf::PDFReal startAngle = 0.0;
            pdf::PDFReal sweepAngle = 0.0;
            isValueDefined = previewPoints.size() == 3 && Dimension::getArcGeometry(previewPoints, center, radius, startAngle, sweepAngle);
        }

        if (m_valueFormatter && m_style != Calibrate && isValueDefined)
        {
            Dimension previewDimension(type, pageIndex, getMeasuredValue(pageIndex, previewPoints), previewPoints);
            previewDimension.setDiameterShown(m_style == CircleDiameter);

            if (m_style == AreaWithCutouts && !m_contours.empty() && m_contoursPageIndex == pageIndex)
            {
                // A cutout is being picked, the area without it and without the other cutouts is displayed
                const pdf::PDFReal userUnit = getDocument()->getCatalog()->getPage(pageIndex)->getUserUnit();
                std::vector<std::vector<QPointF>> cutouts(std::next(m_contours.begin()), m_contours.end());
                cutouts.push_back(previewPoints);
                const pdf::PDFReal area = Dimension::computeMeasuredValue(Dimension::Area, m_contours.front(), userUnit) - Dimension::computeCutoutsArea(m_contours.front(), cutouts, userUnit);
                previewDimension = Dimension(Dimension::Area, pageIndex, qMax(area, 0.0), m_contours.front());
                previewDimension.setCutouts(qMove(cutouts));
            }

            QString text = m_valueFormatter(previewDimension);

            if (type == Dimension::Polyline || type == Dimension::Perimeter)
            {
                // Length of the current segment helps to place the next point
                Dimension segmentDimension(Dimension::Linear, pageIndex, getMeasuredValue(pageIndex, { points.back(), adjustedPoint }), { points.back(), adjustedPoint });
                text = tr("%1  (segment %2)").arg(text, m_valueFormatter(segmentDimension));
            }

            const QString hintText = getHintText();
            if (!hintText.isEmpty())
            {
                text += QChar('\n');
                text += hintText;
            }

            if (isLengthEntryStyle())
            {
                text += QChar('\n');
                if (m_lengthEntry.isEmpty())
                {
                    text += pdf::PDFLengthEntry::getHelpText(m_lengthEntry.isAngleEnabled());
                }
                else
                {
                    text += m_lengthEntry.getText();
                    if (!m_lengthEntry.isValid(pageIndex, points.back()))
                    {
                        text += tr("  (not a length)");
                    }
                    text += QChar('\n');
                    text += tr("Enter places the point, Backspace corrects the typed text");
                }
            }

            if (!scaleWarning.isEmpty())
            {
                text += QChar('\n');
                text += scaleWarning;
            }

            drawCursorText(painter, text);
        }
        else if (isArc && previewPoints.size() == 2)
        {
            drawCursorText(painter, scaleWarning.isEmpty() ? getHintText() : getHintText() + QChar('\n') + scaleWarning);
        }
        else if (!scaleWarning.isEmpty())
        {
            drawCursorText(painter, scaleWarning);
        }
    }

    QPen pen = painter->pen();
    pen.setWidth(m_previewPointPixelSize);
    pen.setCapStyle(Qt::RoundCap);
    painter->setPen(pen);

    for (size_t i = 0; i < points.size(); ++i)
    {
        painter->drawPoint(pagePointToDevicePointMatrix.map(points[i]));
    }
}

QString DimensionTool::getScaleWarning(pdf::PDFInteger pageIndex) const
{
    if (!m_scaleWarningProvider || m_style == Calibrate || m_style == ScaleRegion || m_style == Angle)
    {
        return QString();
    }

    // The scale of the first picked point is used by the measurement, before
    // the first point the scale of the place under the cursor is shown
    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (!points.empty())
    {
        return m_pickTool->getPageIndex() == pageIndex ? m_scaleWarningProvider(pageIndex, points.front()) : QString();
    }

    QPointF pagePoint;
    const pdf::PDFInteger cursorPageIndex = getProxy()->getPageUnderPoint(m_pickTool->getSnappedPoint().toPoint(), &pagePoint);
    if (cursorPageIndex != pageIndex || pageIndex < 0)
    {
        return QString();
    }

    return m_scaleWarningProvider(pageIndex, pagePoint);
}

QString DimensionTool::getHintText() const
{
    QStringList hints;

    switch (m_style)
    {
        case AreaWithCutouts:
            if (m_isCutoutOutside)
            {
                hints << tr("The cutout was left out, it must lie inside of the area");
            }

            if (m_contours.empty())
            {
                hints << tr("Pick the outline of the area, double click or Enter to close it");
            }
            else
            {
                hints << tr("Pick a cutout, double click or Enter to close it");
                hints << tr("Enter without a cutout finishes the area");
                hints << tr("Backspace removes a point or a cutout");
            }
            break;

        case Arc:
            hints << (m_pickTool->getPickedPoints().size() < 2 ? tr("Pick the start and the end of the arc, then a point on the arc")
                                                               : tr("Pick a point on the arc"));
            break;

        default:
            if (isMultiPointStyle())
            {
                hints << tr("Double click or Enter to finish, Backspace to undo a point");
            }
            break;
    }

    if (m_isSnapToDrawing)
    {
        hints << (m_isSnapSuppressed ? tr("Snapping to the drawing is off while Ctrl is held") : tr("Hold Ctrl to place a point freely"));
    }

    return hints.join(QChar('\n'));
}

void DimensionTool::drawCursorText(QPainter* painter, const QString& text) const
{
    const QPointF cursorPoint = m_pickTool->getSnappedPoint();
    const qreal offset = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 16);

    painter->save();
    QFontMetricsF fontMetrics(painter->font());
    QRectF textRect = fontMetrics.boundingRect(QRectF(0, 0, 10000, 10000), Qt::AlignLeft | Qt::AlignTop, text);
    textRect.moveTopLeft(cursorPoint + QPointF(offset, offset));

    // The text stays inside of the view also near its right and bottom edges,
    // where it was cut off
    const QRectF bounds = painter->window();
    if (textRect.right() + 4 > bounds.right())
    {
        textRect.moveRight(qMax(cursorPoint.x() - offset, bounds.left() + 4 + textRect.width()));
    }
    if (textRect.bottom() + 2 > bounds.bottom())
    {
        textRect.moveBottom(qMax(cursorPoint.y() - offset, bounds.top() + 2 + textRect.height()));
    }

    const QRectF backgroundRect = textRect.adjusted(-4, -2, 4, 2);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 225, 235));
    painter->drawRect(backgroundRect);
    painter->setPen(QColor(Qt::black));
    painter->drawText(textRect, Qt::AlignLeft | Qt::AlignTop, text);
    painter->restore();
}

void DimensionTool::drawContoursPreview(QPainter* painter, pdf::PDFInteger pageIndex, const QTransform& pagePointToDevicePointMatrix, const pdf::PDFColorConvertor& convertor) const
{
    if (m_contours.empty())
    {
        return;
    }

    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const std::vector<QPointF>& contour : m_contours)
    {
        path.addPolygon(QPolygonF(contour.cbegin(), contour.cend()));
        path.closeSubpath();
    }

    painter->save();
    QPen pen(convertor.convert(QColor(Qt::black), false, true));
    pen.setCosmetic(true);
    painter->setPen(pen);
    painter->setBrush(convertor.convert(QColor(64, 128, 255, 64), true, false));
    painter->drawPath(pagePointToDevicePointMatrix.map(path));
    painter->restore();

    if (m_pickTool->getPickedPoints().empty() && m_valueFormatter)
    {
        // The cursor is not tied to a contour being picked, the area so far
        // and the hints are displayed
        const pdf::PDFReal userUnit = getDocument()->getCatalog()->getPage(pageIndex)->getUserUnit();
        std::vector<std::vector<QPointF>> cutouts(std::next(m_contours.begin()), m_contours.end());
        const pdf::PDFReal area = Dimension::computeMeasuredValue(Dimension::Area, m_contours.front(), userUnit) - Dimension::computeCutoutsArea(m_contours.front(), cutouts, userUnit);
        Dimension dimension(Dimension::Area, pageIndex, qMax(area, 0.0), m_contours.front());
        dimension.setCutouts(qMove(cutouts));
        drawCursorText(painter, m_valueFormatter(dimension) + QChar('\n') + getHintText());
    }
}

void DimensionTool::onPointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint)
{
    const std::vector<QPointF>& pickedPoints = m_pickTool->getPickedPoints();
    if (isLengthEntryStyle() && pickedPoints.size() >= 2)
    {
        // A clicked point gets the typed length (in the direction of the click),
        // or it is locked to the angle
        const QPointF point = getNextPoint(pagePoint, pickedPoints[pickedPoints.size() - 2]);
        if (point != pagePoint)
        {
            m_pickTool->replaceLastPickedPoint(point);
        }
    }
    m_lengthEntry.clear();

    m_isCutoutOutside = false;

    if (Dimension::isComplete(getDimensionType(), m_pickTool->getPickedPoints()))
    {
        createDimension(pageIndex, m_pickTool->getPickedPoints());
    }

    if ((m_style == Perimeter || m_style == Area || m_style == AreaWithCutouts) && m_pickTool->getPickedPoints().size() == 1)
    {
        m_pickTool->setCustomSnapPoints(pageIndex, m_pickTool->getPickedPoints());
    }
}

void DimensionTool::onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle)
{
    if (pageRectangle.isEmpty())
    {
        return;
    }

    if (m_style == ScaleRegion)
    {
        // The region does not measure anything, the scale is defined for it
        Q_EMIT scaleRegionPicked(pageIndex, pageRectangle.normalized());
        return;
    }

    std::vector<QPointF> points = { pageRectangle.topLeft(), pageRectangle.topRight(), pageRectangle.bottomRight(), pageRectangle.bottomLeft(), pageRectangle.topLeft() };
    Q_ASSERT(Dimension::isComplete(getDimensionType(), points));
    pdf::PDFReal measuredValue = getMeasuredValue(pageIndex, points);
    Q_EMIT dimensionCreated(Dimension(getDimensionType(), pageIndex, measuredValue, qMove(points)));
}

QPointF DimensionTool::adjustPagePoint(QPointF pagePoint) const
{
    switch (m_style)
    {
        case Style::LinearHorizontal:
        {
            const std::vector<QPointF>& pickedPoints = m_pickTool->getPickedPoints();
            if (!pickedPoints.empty())
            {
                const pdf::PDFPage* page = getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex());
                // Horizontal / vertical on the screen: the rotation of the view counts too
                const pdf::PageRotation rotation = pdf::getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
                const bool rotated = rotation == pdf::PageRotation::Rotate90 || rotation == pdf::PageRotation::Rotate270;

                if (rotated)
                {
                    pagePoint.setX(pickedPoints.front().x());
                }
                else
                {
                    pagePoint.setY(pickedPoints.front().y());
                }
            }
            break;
        }

        case Style::LinearVertical:
        {
            const std::vector<QPointF>& pickedPoints = m_pickTool->getPickedPoints();
            if (!pickedPoints.empty())
            {
                const pdf::PDFPage* page = getDocument()->getCatalog()->getPage(m_pickTool->getPageIndex());
                // Horizontal / vertical on the screen: the rotation of the view counts too
                const pdf::PageRotation rotation = pdf::getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
                const bool rotated = rotation == pdf::PageRotation::Rotate90 || rotation == pdf::PageRotation::Rotate270;

                if (!rotated)
                {
                    pagePoint.setX(pickedPoints.front().x());
                }
                else
                {
                    pagePoint.setY(pickedPoints.front().y());
                }
            }
            break;
        }

        default:
            break;
    }

    return pagePoint;
}

Dimension::Type DimensionTool::getDimensionType() const
{
    switch (m_style)
    {
        case DimensionTool::LinearHorizontal:
        case DimensionTool::LinearVertical:
        case DimensionTool::Linear:
        case DimensionTool::Calibrate:
            return Dimension::Type::Linear;

        case DimensionTool::Perimeter:
        case DimensionTool::RectanglePerimeter:
            return Dimension::Type::Perimeter;

        case DimensionTool::Area:
        case DimensionTool::RectangleArea:
        case DimensionTool::ScaleRegion:
        case DimensionTool::AreaWithCutouts:
            return Dimension::Type::Area;

        case DimensionTool::CircleRadius:
        case DimensionTool::CircleDiameter:
            return Dimension::Type::Circle;

        case DimensionTool::Arc:
            return Dimension::Type::Arc;

        case DimensionTool::Angle:
            return Dimension::Type::Angular;

        case DimensionTool::Polyline:
            return Dimension::Type::Polyline;

        case DimensionTool::LastStyle:
            break;
    }

    Q_ASSERT(false);
    return Dimension::Type::Linear;
}

pdf::PDFReal DimensionTool::getMeasuredValue(pdf::PDFInteger pageIndex, const std::vector<QPointF>& pickedPoints) const
{
    const pdf::PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
    Q_ASSERT(page);

    return Dimension::computeMeasuredValue(getDimensionType(), pickedPoints, page->getUserUnit());
}

pdf::PDFReal Dimension::computeMeasuredValue(Type type, const std::vector<QPointF>& pickedPoints, pdf::PDFReal userUnit)
{
    switch (type)
    {
        case Dimension::Linear:
        case Dimension::Perimeter:
        case Dimension::Polyline:
        {
            pdf::PDFReal length = 0.0;

            for (size_t i = 1; i < pickedPoints.size(); ++i)
            {
                QPointF vector = pickedPoints[i] - pickedPoints[i - 1];
                length += qSqrt(QPointF::dotProduct(vector, vector));
            }

            return length * userUnit;
        }

        case Dimension::Area:
        {
            pdf::PDFReal area = 0.0;

            // We calculate the area using standard formula for polygons.
            // We determine integral over perimeter (for each edge of the polygon).
            for (size_t i = 1; i < pickedPoints.size(); ++i)
            {
                const QPointF& p1 = pickedPoints[i - 1];
                const QPointF& p2 = pickedPoints[i];

                area += p1.x() * p2.y() - p1.y() * p2.x();
            }

            area = qAbs(area) * 0.5;

            // Lobes of a polygon crossing itself must not cancel each other
            if (pickedPoints.size() > 4)
            {
                area += pdf::PDFDynamicFillRegion::getCorrection(QPolygonF(pickedPoints.cbegin(), pickedPoints.cend()), { }).area;
            }

            return area * userUnit * userUnit;
        }

        case Dimension::Angular:
        {
            if (pickedPoints.size() != 3)
            {
                return 0.0;
            }

            QLineF line1(pickedPoints[1], pickedPoints.front());
            QLineF line2(pickedPoints[1], pickedPoints.back());
            return line1.angleTo(line2);
        }

        case Dimension::Circle:
        {
            if (pickedPoints.size() != 2)
            {
                return 0.0;
            }

            // Radius
            return QLineF(pickedPoints.front(), pickedPoints.back()).length() * userUnit;
        }

        case Dimension::Arc:
        {
            QPointF center;
            pdf::PDFReal radius = 0.0;
            pdf::PDFReal startAngle = 0.0;
            pdf::PDFReal sweepAngle = 0.0;
            if (!getArcGeometry(pickedPoints, center, radius, startAngle, sweepAngle))
            {
                return 0.0;
            }

            return radius * qAbs(sweepAngle) * userUnit;
        }

        default:
            Q_ASSERT(false);
            break;
    }

    return 0.0;
}

bool Dimension::isComplete(Type type, const std::vector<QPointF>& polygon)
{
    switch (type)
    {
        case Dimension::Linear:
            return polygon.size() == 2;

        case Dimension::Perimeter:
        case Dimension::Area:
            return polygon.size() > 2 && polygon.front() == polygon.back();

        case Dimension::Angular:
        case Dimension::Arc:
            return polygon.size() == 3;

        case Dimension::Circle:
            return polygon.size() == 2;

        case Dimension::Polyline:
            return false;

        default:
            Q_ASSERT(false);
            break;
    }

    return false;
}

bool Dimension::canBeFinished(Type type, const std::vector<QPointF>& polygon)
{
    switch (type)
    {
        case Dimension::Polyline:
            return polygon.size() >= 2;

        case Dimension::Perimeter:
        case Dimension::Area:
            return polygon.size() > 3 && polygon.front() == polygon.back();

        default:
            return isComplete(type, polygon);
    }
}

pdf::PDFReal Dimension::computeCutoutsArea(const std::vector<QPointF>& outline, const std::vector<std::vector<QPointF>>& cutouts, pdf::PDFReal userUnit)
{
    if (cutouts.empty())
    {
        return 0.0;
    }

    pdf::PDFReal area = 0.0;
    std::vector<QPolygonF> polygons;
    for (const std::vector<QPointF>& cutout : cutouts)
    {
        polygons.emplace_back(cutout.cbegin(), cutout.cend());
        area += qAbs(pdf::PDFDynamicFillRegion::getSignedArea(polygons.back()));
    }

    // The correction of the outline itself is a part of its measured value
    const QPolygonF outlinePolygon(outline.cbegin(), outline.cend());
    area += pdf::PDFDynamicFillRegion::getCorrection(outlinePolygon, { }).area - pdf::PDFDynamicFillRegion::getCorrection(outlinePolygon, polygons).area;
    return area * userUnit * userUnit;
}

pdf::PDFReal Dimension::computeCutoutsPerimeter(const std::vector<QPointF>& outline, const std::vector<std::vector<QPointF>>& cutouts, pdf::PDFReal userUnit)
{
    if (cutouts.empty())
    {
        return 0.0;
    }

    pdf::PDFReal perimeter = 0.0;
    std::vector<QPolygonF> polygons;
    for (const std::vector<QPointF>& cutout : cutouts)
    {
        polygons.emplace_back(cutout.cbegin(), cutout.cend());
        perimeter += pdf::PDFDynamicFillRegion::getClosedLength(polygons.back());
    }

    perimeter += pdf::PDFDynamicFillRegion::getCorrection(QPolygonF(outline.cbegin(), outline.cend()), polygons).perimeter;
    return perimeter * userUnit;
}

bool Dimension::getArcGeometry(const std::vector<QPointF>& points, QPointF& center, pdf::PDFReal& radius, pdf::PDFReal& startAngle, pdf::PDFReal& sweepAngle)
{
    if (points.size() != 3)
    {
        return false;
    }

    // Points: start, end, point on the arc
    const QPointF& start = points[0];
    const QPointF& end = points[1];
    const QPointF& throughPoint = points[2];

    if (!pdf::PDFGeometryUtils::getCircleThroughPoints(start, throughPoint, end, center, radius))
    {
        return false;
    }

    startAngle = std::atan2(start.y() - center.y(), start.x() - center.x());
    sweepAngle = pdf::PDFGeometryUtils::getArcSweep(center, start, end, throughPoint);
    return true;
}

QPainterPath Dimension::createCurvePath(Type type, const std::vector<QPointF>& points)
{
    switch (type)
    {
        case Circle:
        {
            if (points.size() != 2)
            {
                break;
            }

            const pdf::PDFReal radius = QLineF(points.front(), points.back()).length();
            if (qFuzzyIsNull(radius))
            {
                break;
            }

            QPainterPath path = pdf::PDFGeometryUtils::createArcPath(points.front(), radius, 0.0, 2.0 * M_PI);
            path.closeSubpath();
            return path;
        }

        case Arc:
        {
            QPointF center;
            pdf::PDFReal radius = 0.0;
            pdf::PDFReal startAngle = 0.0;
            pdf::PDFReal sweepAngle = 0.0;
            if (getArcGeometry(points, center, radius, startAngle, sweepAngle))
            {
                return pdf::PDFGeometryUtils::createArcPath(center, radius, startAngle, sweepAngle);
            }
            break;
        }

        default:
            break;
    }

    return QPainterPath();
}

std::vector<std::vector<QPointF>> Dimension::getNetCutouts(const std::vector<QPointF>& outline, const std::vector<std::vector<QPointF>>& cutouts)
{
    std::vector<QPolygonF> polygons;
    for (const std::vector<QPointF>& cutout : cutouts)
    {
        polygons.emplace_back(cutout.cbegin(), cutout.cend());
    }

    std::vector<std::vector<QPointF>> result;
    for (const QPolygonF& polygon : pdf::PDFDynamicFillRegion::getNetCutouts(QPolygonF(outline.cbegin(), outline.cend()), polygons))
    {
        std::vector<QPointF> cutout(polygon.cbegin(), polygon.cend());
        if (cutout.front() != cutout.back())
        {
            cutout.push_back(cutout.front());
        }
        result.push_back(qMove(cutout));
    }

    return result;
}

bool Dimension::splitMeasurementText(const QString& measurementText, const QLocale& locale, double& value, QString& unit)
{
    // An area is displayed together with its perimeter ("A = 120.00 sq ft, P = 44'-0\""),
    // the first quantity is the value of the measurement
    static const QRegularExpression nextQuantityExpression(QStringLiteral(",\\s+\\S+\\s*="));
    const QRegularExpressionMatch nextQuantityMatch = nextQuantityExpression.match(measurementText);
    const QString text = nextQuantityMatch.hasMatch() ? measurementText.left(nextQuantityMatch.capturedStart()) : measurementText;

    // Feet and inches with an optional fraction of an inch
    static const QRegularExpression feetAndInchesExpression(QStringLiteral("(-?)(\\d+)'-(\\d+)(?: (\\d+)/(\\d+))?\""));
    const QRegularExpressionMatch feetAndInchesMatch = feetAndInchesExpression.match(text);

    if (feetAndInchesMatch.hasMatch())
    {
        double inches = feetAndInchesMatch.captured(3).toDouble();
        const double denominator = feetAndInchesMatch.captured(5).toDouble();

        if (denominator > 0.0)
        {
            inches += feetAndInchesMatch.captured(4).toDouble() / denominator;
        }

        value = feetAndInchesMatch.captured(2).toDouble() + inches / 12.0;

        if (!feetAndInchesMatch.captured(1).isEmpty())
        {
            value = -value;
        }

        unit = QStringLiteral("ft");
        return true;
    }

    // The symbol of the quantity ("A = ") is skipped, the number is formatted
    // by the locale, the rest is the unit
    QString valueText = text;
    const qsizetype equalSignIndex = valueText.indexOf(QChar('='));
    if (equalSignIndex != -1)
    {
        valueText = valueText.mid(equalSignIndex + 1);
    }
    valueText = valueText.trimmed();

    // Some locales separate the thousands by a (non-breaking) space, so the longest
    // text, which is a number of the locale, is taken
    qsizetype numberLength = 0;
    for (qsizetype i = 1; i <= valueText.size(); ++i)
    {
        if (i < valueText.size() && !valueText[i].isSpace())
        {
            continue;
        }

        bool ok = false;
        const double number = locale.toDouble(valueText.left(i), &ok);
        if (ok)
        {
            value = number;
            numberLength = i;
        }
        else if (numberLength > 0)
        {
            break;
        }
    }

    if (numberLength == 0)
    {
        return false;
    }

    unit = valueText.mid(numberLength).trimmed();
    return true;
}

bool Dimension::getMeasurementValue(const pdf::PDFAnnotation* annotation, const pdf::PDFMeasure& measure, bool isPerimeter, const QLocale& locale, double& value, QString& unit)
{
    using Manipulator = pdf::PDFAnnotationManipulator;

    const QString text = annotation->getContents();
    const bool hasTextValue = splitMeasurementText(text, locale, value, unit);

    std::vector<Manipulator::MeasuredValue> measuredValues;
    if (measure.isRectilinear() && measure.getUnitsPerUserSpaceUnit() > 0.0)
    {
        measuredValues = Manipulator::getMeasuredValues(annotation, measure);
    }

    // Circles are described by the radius, by the area and by the circumference
    if (measuredValues.empty() || (hasTextValue && text.count(QChar('=')) >= 3))
    {
        return hasTextValue;
    }

    // The text can be edited by the user ("2 in conduit, 120 ft"), so its number is
    // the value only when it is really measured (up to the rounding of the text)
    for (const Manipulator::MeasuredValue& measuredValue : measuredValues)
    {
        if (hasTextValue && qAbs(measuredValue.value - value) <= qMax(0.05, qAbs(measuredValue.value) * 1e-4))
        {
            return true;
        }
    }

    const Manipulator::MeasuredQuantity quantity = isPerimeter ? Manipulator::MeasuredQuantity::Length : Manipulator::MeasuredQuantity::Area;
    auto it = std::find_if(measuredValues.cbegin(), measuredValues.cend(), [quantity](const Manipulator::MeasuredValue& measuredValue) { return measuredValue.quantity == quantity; });
    const Manipulator::MeasuredValue& result = it != measuredValues.cend() ? *it : measuredValues.front();
    value = result.value;
    unit = result.unit == QStringLiteral("'") ? QStringLiteral("ft") : result.unit;
    return true;
}
