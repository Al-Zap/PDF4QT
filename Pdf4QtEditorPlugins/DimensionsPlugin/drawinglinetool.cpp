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

#include "drawinglinetool.h"

#include "pdfcms.h"
#include "pdfcompiler.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfpainter.h"
#include "pdfsnapper.h"
#include "pdfwidgetutils.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace pdfplugin
{

DrawingLineTool::DrawingLineTool(pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent)
{
    setCursor(QCursor(Qt::CrossCursor));
}

DrawingLineTool::~DrawingLineTool() = default;

void DrawingLineTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click a line of the drawing (curb, edge of pavement, property line) to measure it. "
                                        "A closed line is measured as an area, Shift + click measures its length."), 15000);
    }
    else
    {
        clearHighlight();
        m_index.reset();
        m_indexCompiledPage.reset();
        m_indexPageIndex = -1;
    }
}

const pdf::PDFPageGeometrySnapIndex* DrawingLineTool::getGeometryIndex(pdf::PDFInteger pageIndex)
{
    std::shared_ptr<const pdf::PDFPrecompiledPage> compiledPage = getProxy()->getCompiler()->getCompiledPageShared(pageIndex, pdf::PDFAsynchronousPageCompiler::CompileMode::None);
    if (!compiledPage || !compiledPage->isValid())
    {
        return nullptr;
    }

    if (m_indexPageIndex != pageIndex || m_indexCompiledPage != compiledPage || !m_index)
    {
        // The index of a large drawing takes a moment, it is built once for the compiled page
        m_index = std::make_shared<const pdf::PDFPageGeometrySnapIndex>(pdf::PDFPageGeometrySnapIndex::create(compiledPage.get()));
        m_indexCompiledPage = compiledPage;
        m_indexPageIndex = pageIndex;
    }

    return m_index.get();
}

std::vector<QPointF> DrawingLineTool::findLine(const QPoint& widgetPoint, pdf::PDFInteger* pageIndex, bool* isClosed)
{
    *pageIndex = -1;
    *isClosed = false;

    QPointF pagePoint;
    const pdf::PDFInteger page = getProxy()->getPageUnderPoint(widgetPoint, &pagePoint);
    if (page < 0)
    {
        return { };
    }

    // Tolerance of a few pixels converted to the page at the current zoom
    QPointF otherPagePoint;
    const int tolerancePixels = pdf::PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), int(PICK_TOLERANCE));
    if (getProxy()->getPageUnderPoint(widgetPoint + QPoint(tolerancePixels, 0), &otherPagePoint) != page &&
        getProxy()->getPageUnderPoint(widgetPoint - QPoint(tolerancePixels, 0), &otherPagePoint) != page)
    {
        return { };
    }

    const pdf::PDFReal tolerance = QLineF(pagePoint, otherPagePoint).length();
    const pdf::PDFPageGeometrySnapIndex* index = getGeometryIndex(page);
    if (!index || tolerance <= 0.0)
    {
        return { };
    }

    std::vector<QPointF> line = index->traceLine(pagePoint, tolerance, isClosed);
    if (line.size() >= 2)
    {
        *pageIndex = page;
    }
    else
    {
        line.clear();
    }

    return line;
}

void DrawingLineTool::clearHighlight()
{
    const bool hadLine = !m_line.empty();
    m_pageIndex = -1;
    m_line.clear();
    m_isClosed = false;
    m_isArea = false;

    if (hadLine)
    {
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void DrawingLineTool::updateHighlight(const QPoint& widgetPoint, Qt::KeyboardModifiers modifiers)
{
    pdf::PDFInteger pageIndex = -1;
    bool isClosed = false;
    std::vector<QPointF> line = findLine(widgetPoint, &pageIndex, &isClosed);
    const bool isArea = isClosed && !modifiers.testFlag(Qt::ShiftModifier);

    if (pageIndex == m_pageIndex && line == m_line && isArea == m_isArea)
    {
        return;
    }

    m_pageIndex = pageIndex;
    m_line = std::move(line);
    m_isClosed = isClosed;
    m_isArea = isArea;
    Q_EMIT getProxy()->repaintNeeded();

    if (!m_line.empty() && m_textFunction)
    {
        const QString value = m_textFunction(m_pageIndex, m_line, m_isArea);
        const QString hint = m_isClosed ? (m_isArea ? tr("Click measures the area, Shift + click its length.") : tr("Click measures the length."))
                                        : tr("Click measures the length.");
        Q_EMIT messageDisplayRequest(QString("%1 - %2").arg(value, hint), 10000);
    }
}

void DrawingLineTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    updateHighlight(event->pos(), event->modifiers());
}

void DrawingLineTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    updateHighlight(event->pos(), event->modifiers());
    if (m_line.empty())
    {
        Q_EMIT messageDisplayRequest(tr("There is no line of the drawing under the cursor."), 5000);
        event->accept();
        return;
    }

    std::vector<QPointF> points = m_line;
    if (m_isClosed && !m_isArea)
    {
        // The length of a closed line goes around back to its start
        points.push_back(points.front());
    }

    const pdf::PDFInteger pageIndex = m_pageIndex;
    const bool isArea = m_isArea;
    clearHighlight();
    event->accept();
    Q_EMIT linePicked(pageIndex, std::move(points), isArea);
}

void DrawingLineTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (event->key() == Qt::Key_Shift && !m_line.empty() && m_isClosed)
    {
        m_isArea = false;
        Q_EMIT getProxy()->repaintNeeded();
    }

    BaseClass::keyPressEvent(widget, event);
}

void DrawingLineTool::drawPage(QPainter* painter,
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

    if (pageIndex != m_pageIndex || m_line.size() < 2)
    {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPolygonF polygon;
    for (const QPointF& point : m_line)
    {
        polygon << pagePointToDevicePointMatrix.map(point);
    }

    const QColor color = convertor.convert(QColor(224, 90, 43), false, true);
    QColor highlightColor = color;
    highlightColor.setAlpha(110);

    QPen pen(highlightColor);
    pen.setWidthF(qMax(7.0, pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 9.0)));
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCosmetic(true);
    painter->setPen(pen);

    if (m_isArea)
    {
        QColor fillColor = color;
        fillColor.setAlpha(50);
        painter->setBrush(fillColor);
        painter->drawPolygon(polygon);
    }
    else
    {
        painter->setBrush(Qt::NoBrush);
        if (m_isClosed)
        {
            polygon << polygon.front();
        }
        painter->drawPolyline(polygon);
    }

    painter->restore();
}

}   // namespace pdfplugin
