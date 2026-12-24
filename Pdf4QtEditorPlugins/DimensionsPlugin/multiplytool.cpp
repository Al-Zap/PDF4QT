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

#include "multiplytool.h"
#include "pdfcms.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetutils.h"

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

namespace pdfplugin
{

MultiplyTool::MultiplyTool(pdf::PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(proxy, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new pdf::PDFPickTool(proxy, pdf::PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setDraftingAidsEnabled(true);
    addTool(m_pickTool);
    connect(m_pickTool, &pdf::PDFPickTool::pointPicked, this, &MultiplyTool::onPointPicked);
    setSnapToDrawing(true);
}

void MultiplyTool::prepare(pdf::PDFInteger pageIndex, const QRectF& markupRectangle, PositionsFunction positionsFunction)
{
    m_pageIndex = pageIndex;
    m_markupRectangle = markupRectangle;
    m_positionsFunction = std::move(positionsFunction);
    m_pickTool->resetTool();
}

void MultiplyTool::setSnapToDrawing(bool snapToDrawing)
{
    m_pickTool->setSnapToPageGeometry(snapToDrawing);
}

const std::vector<QPointF>& MultiplyTool::getPickedPoints() const
{
    return m_pickTool->getPickedPoints();
}

void MultiplyTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click the points of the line, starting at the original markup. Double click or Enter places the copies, Escape cancels."), 15000);
    }
}

void MultiplyTool::updateSnapSuppression(Qt::KeyboardModifiers modifiers)
{
    const bool isSnapSuppressed = modifiers.testFlag(Qt::ControlModifier);
    if (m_isSnapSuppressed != isSnapSuppressed)
    {
        m_isSnapSuppressed = isSnapSuppressed;
        m_pickTool->setSnapToPageGeometrySuppressed(isSnapSuppressed);
    }
}

void MultiplyTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Control)
    {
        updateSnapSuppression(event->modifiers() | Qt::ControlModifier);
    }

    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (finishPath())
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

    BaseClass::keyPressEvent(widget, event);
}

void MultiplyTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Control)
    {
        updateSnapSuppression(event->modifiers() & ~Qt::ControlModifier);
    }

    BaseClass::keyReleaseEvent(widget, event);
}

void MultiplyTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    updateSnapSuppression(event->modifiers());
    BaseClass::mousePressEvent(widget, event);
}

void MultiplyTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    updateSnapSuppression(event->modifiers());
    BaseClass::mouseMoveEvent(widget, event);
}

void MultiplyTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The first click of the double click has already picked the last point
    if (event->button() == Qt::LeftButton && finishPath())
    {
        event->accept();
        return;
    }

    BaseClass::mouseDoubleClickEvent(widget, event);
}

bool MultiplyTool::finishPath()
{
    std::vector<QPointF> points = m_pickTool->getPickedPoints();

    // Points picked twice at the same place (for example by the double click)
    // do not define anything
    points.erase(std::unique(points.begin(), points.end()), points.end());
    if (points.size() < 2 || m_pickTool->getPageIndex() != m_pageIndex)
    {
        return false;
    }

    const pdf::PDFInteger pageIndex = m_pageIndex;
    QPolygonF path;
    path.reserve(points.size());
    for (const QPointF& point : points)
    {
        path << point;
    }

    m_pickTool->resetTool();
    Q_EMIT pathFinished(pageIndex, path);
    return true;
}

void MultiplyTool::onPointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint)
{
    Q_UNUSED(pagePoint);

    if (pageIndex != m_pageIndex)
    {
        // The copies belong to the page of the markups
        m_pickTool->resetTool();
        Q_EMIT messageDisplayRequest(tr("Draw the line on the page of the selected markups, the copies are placed on it."), 8000);
    }
}

void MultiplyTool::drawCopies(QPainter* painter,
                              const QRectF& markupRectangle,
                              const std::vector<QPointF>& positions,
                              const QTransform& pagePointToDevicePointMatrix,
                              const pdf::PDFColorConvertor& convertor)
{
    if (positions.empty())
    {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const QColor color = convertor.convert(QColor(224, 90, 43), false, true);
    QPen pen(color);
    pen.setWidthF(qMax(2.0, pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 2.0)));
    pen.setCosmetic(true);
    painter->setPen(pen);
    QColor fillColor = color;
    fillColor.setAlpha(90);
    painter->setBrush(fillColor);

    const qreal minimalSize = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 10);
    const QPointF center = markupRectangle.center();
    for (const QPointF& position : positions)
    {
        const QRectF rectangle = markupRectangle.translated(position - center);
        QPolygonF devicePolygon = pagePointToDevicePointMatrix.map(QPolygonF(rectangle));
        const QRectF deviceRectangle = devicePolygon.boundingRect();
        if (deviceRectangle.width() < minimalSize && deviceRectangle.height() < minimalSize)
        {
            // Too small to be seen at this zoom
            const QPointF devicePoint = pagePointToDevicePointMatrix.map(position);
            painter->drawEllipse(devicePoint, minimalSize * 0.5, minimalSize * 0.5);
        }
        else
        {
            painter->drawPolygon(devicePolygon);
        }
    }

    painter->restore();
}

void MultiplyTool::drawPage(QPainter* painter,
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

    if (pageIndex != m_pageIndex)
    {
        return;
    }

    if (!m_markupRectangle.isEmpty())
    {
        // Original markups, which are copied
        painter->save();
        QPen pen(convertor.convert(QColor(224, 90, 43), false, true));
        pen.setCosmetic(true);
        pen.setWidthF(2.0);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPolygon(pagePointToDevicePointMatrix.map(QPolygonF(m_markupRectangle)));
        painter->restore();
    }

    if (m_pickTool->getPageIndex() != pageIndex)
    {
        return;
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.empty())
    {
        return;
    }

    QPolygonF path;
    for (const QPointF& point : points)
    {
        path << point;
    }
    const QPointF cursorPoint = m_pickTool->getSnappedPoint();
    path << pagePointToDevicePointMatrix.inverted().map(cursorPoint);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    QPen pathPen(convertor.convert(QColor(Qt::black), false, true));
    pathPen.setCosmetic(true);
    pathPen.setWidthF(1.5);
    painter->setPen(pathPen);
    painter->drawPolyline(pagePointToDevicePointMatrix.map(path));
    painter->restore();

    QString text;
    std::vector<QPointF> positions;
    if (m_positionsFunction)
    {
        positions = m_positionsFunction(pageIndex, path, &text);
    }
    drawCopies(painter, m_markupRectangle, positions, pagePointToDevicePointMatrix, convertor);

    text += QChar('\n');
    text += tr("Double click or Enter to place the copies, Backspace to undo a point, Escape to cancel");

    const qreal offset = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 16);
    painter->save();
    QFontMetricsF fontMetrics(painter->font());
    QRectF textRect = fontMetrics.boundingRect(QRectF(0, 0, 10000, 10000), Qt::AlignLeft | Qt::AlignTop, text);
    textRect.moveTopLeft(cursorPoint + QPointF(offset, offset));

    // The text stays inside of the view also near its right and bottom edges
    const QRectF bounds = painter->window();
    if (textRect.right() + 4 > bounds.right())
    {
        textRect.moveRight(cursorPoint.x() - offset);
    }
    if (textRect.bottom() + 2 > bounds.bottom())
    {
        textRect.moveBottom(cursorPoint.y() - offset);
    }
    const QRectF backgroundRect = textRect.adjusted(-4, -2, 4, 2);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 225, 235));
    painter->drawRect(backgroundRect);
    painter->setPen(QColor(Qt::black));
    painter->drawText(textRect, Qt::AlignLeft | Qt::AlignTop, text);
    painter->restore();
}

}   // namespace pdfplugin
