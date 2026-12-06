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

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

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
    return m_style == Polyline || m_style == Perimeter || m_style == Area;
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
                if (finishPicking())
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
    if (isMultiPointStyle() && event->button() == Qt::LeftButton && finishPicking())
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

    pdf::PDFReal measuredValue = getMeasuredValue(pageIndex, points);

    if (m_style == Calibrate)
    {
        // Calibration does not create a dimension, the picked length is only
        // used to derive the scale of the drawing
        Q_EMIT calibrationLinePicked(pageIndex, points, measuredValue);
    }
    else
    {
        Q_EMIT dimensionCreated(Dimension(getDimensionType(), pageIndex, measuredValue, qMove(points)));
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

    if (m_pickTool->getPageIndex() != pageIndex)
    {
        // Other page, nothing to draw
        return;
    }

    if (m_style == RectanglePerimeter || m_style == RectangleArea || m_style == ScaleRegion)
    {
        // Nothing to draw, picking tool is already drawing picked rectangle
        return;
    }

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
        painter->drawLine(pagePointToDevicePointMatrix.map(points.back()), pagePointToDevicePointMatrix.map(adjustedPoint));
        previewPoints.push_back(adjustedPoint);

        const Dimension::Type type = getDimensionType();
        const bool isClosed = type == Dimension::Perimeter || type == Dimension::Area;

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
        const bool isValueDefined = (type == Dimension::Angular) ? previewPoints.size() == 3 : previewPoints.size() >= 2;
        if (m_valueFormatter && m_style != Calibrate && isValueDefined)
        {
            Dimension previewDimension(type, pageIndex, getMeasuredValue(pageIndex, previewPoints), previewPoints);
            QString text = m_valueFormatter(previewDimension);

            if (type == Dimension::Polyline || type == Dimension::Perimeter)
            {
                // Length of the current segment helps to place the next point
                Dimension segmentDimension(Dimension::Linear, pageIndex, getMeasuredValue(pageIndex, { points.back(), adjustedPoint }), { points.back(), adjustedPoint });
                text = tr("%1  (segment %2)").arg(text, m_valueFormatter(segmentDimension));
            }

            if (isMultiPointStyle())
            {
                text += QChar('\n');
                text += tr("Double click or Enter to finish, Backspace to undo a point");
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

            if (m_isSnapToDrawing)
            {
                text += QChar('\n');
                text += m_isSnapSuppressed ? tr("Snapping to the drawing is off while Ctrl is held") : tr("Hold Ctrl to place a point freely");
            }

            const QPointF cursorPoint = m_pickTool->getSnappedPoint();
            const qreal offset = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 16);

            painter->save();
            QFontMetricsF fontMetrics(painter->font());
            QRectF textRect = fontMetrics.boundingRect(QRectF(0, 0, 10000, 10000), Qt::AlignLeft | Qt::AlignTop, text);
            textRect.moveTopLeft(cursorPoint + QPointF(offset, offset));
            const QRectF backgroundRect = textRect.adjusted(-4, -2, 4, 2);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(255, 255, 225, 235));
            painter->drawRect(backgroundRect);
            painter->setPen(QColor(Qt::black));
            painter->drawText(textRect, Qt::AlignLeft | Qt::AlignTop, text);
            painter->restore();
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

    if (Dimension::isComplete(getDimensionType(), m_pickTool->getPickedPoints()))
    {
        createDimension(pageIndex, m_pickTool->getPickedPoints());
    }

    if ((m_style == Perimeter || m_style == Area) && m_pickTool->getPickedPoints().size() == 1)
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
            return Dimension::Type::Area;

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
            return polygon.size() == 3;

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
