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

#include "dynamicfilltool.h"

#include "pdfcompiler.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetutils.h"
#include "pdfcms.h"

#include <QApplication>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>

DynamicFillTool::DynamicFillTool(pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent)
{
    setCursor(QCursor(Qt::PointingHandCursor));
    loadSettings();
}

void DynamicFillTool::setGapTolerance(pdf::PDFReal gapTolerance)
{
    m_settings.gapTolerance = qBound(0.1, gapTolerance, 50.0);
    saveSettings();
}

void DynamicFillTool::loadSettings()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("DynamicFill");
    m_settings.gapTolerance = qBound(0.1, settings.value("gapTolerance", m_settings.gapTolerance).toDouble(), 50.0);
    settings.endGroup();
}

void DynamicFillTool::saveSettings() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("DynamicFill");
    settings.setValue("gapTolerance", m_settings.gapTolerance);
    settings.endGroup();
}

void DynamicFillTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        // The geometry of the pages can be large, it is not kept while the tool is not used
        reset();
        m_cache.clear();
        m_cacheDocument = nullptr;
    }
}

std::shared_ptr<const pdf::PDFDynamicFill> DynamicFillTool::getDynamicFill(pdf::PDFInteger pageIndex)
{
    const pdf::PDFDocument* document = getDocument();
    if (!document)
    {
        return nullptr;
    }

    if (m_cacheDocument != document)
    {
        // The document has changed, the geometry of the pages can be different
        m_cache.clear();
        m_cacheDocument = document;
    }

    auto it = m_cache.find(pageIndex);
    if (it != m_cache.end())
    {
        return it->second;
    }

    const pdf::PDFPage* page = document->getCatalog()->getPage(pageIndex);
    pdf::PDFAsynchronousPageCompiler* compiler = getProxy()->getCompiler();
    if (!page || !compiler)
    {
        return nullptr;
    }

    pdf::PDFAsynchronousPageCompiler::PDFPrecompiledPageConstPointer compiledPage = compiler->getCompiledPageShared(pageIndex, pdf::PDFAsynchronousPageCompiler::CompileMode::None);
    if (!compiledPage)
    {
        return nullptr;
    }

    auto dynamicFill = std::make_shared<const pdf::PDFDynamicFill>(pdf::PDFDynamicFill::create(compiledPage.get(), page->getMediaBox()));

    // Only a few pages are kept, the geometry of a dense sheet takes a lot of memory
    if (m_cache.size() >= 3)
    {
        m_cache.clear();
    }

    m_cache[pageIndex] = dynamicFill;
    return dynamicFill;
}

QPointF DynamicFillTool::getScalePoint(const pdf::PDFDynamicFillRegion::Part& part, const std::vector<QPointF>& clickPoints)
{
    // The scale of the part is the scale at a point clicked inside of it
    // (its boundary can lie on the border of a viewport)
    pdf::PDFDynamicFillRegion partRegion;
    partRegion.setParts({ part });

    for (const QPointF& clickPoint : clickPoints)
    {
        if (partRegion.contains(clickPoint))
        {
            return clickPoint;
        }
    }

    return part.outer.isEmpty() ? QPointF() : part.outer.front();
}

void DynamicFillTool::pushState()
{
    m_undoStack.push_back(m_state);
}

void DynamicFillTool::showMessage(const QString& text)
{
    m_lastMessage = text;
    Q_EMIT messageDisplayRequest(text, 6000);
}

QString DynamicFillTool::getStatusText(pdf::PDFDynamicFill::Status status) const
{
    switch (status)
    {
        case pdf::PDFDynamicFill::Status::Found:
            return QString();

        case pdf::PDFDynamicFill::Status::NoGeometry:
            return tr("The page has no lines (it may be a scanned image), the area cannot be found.");

        case pdf::PDFDynamicFill::Status::PointOnLine:
            return tr("Click inside of an area, not on a line.");

        case pdf::PDFDynamicFill::Status::NotClosed:
            return tr("The area is not closed by lines. Press + to close larger gaps, or Shift + click to draw a boundary line across the opening.");

        case pdf::PDFDynamicFill::Status::Invalid:
            return tr("Click inside of the page.");
    }

    return QString();
}

pdf::PDFDynamicFill::Status DynamicFillTool::fillAt(pdf::PDFInteger pageIndex, QPointF pagePoint, bool subtract)
{
    if (pageIndex < 0)
    {
        return pdf::PDFDynamicFill::Status::Invalid;
    }

    if (m_state.pageIndex != -1 && m_state.pageIndex != pageIndex)
    {
        // A click on another page finishes the areas of the previous page,
        // so they are not lost
        finish();
    }

    std::shared_ptr<const pdf::PDFDynamicFill> dynamicFill = getDynamicFill(pageIndex);
    if (!dynamicFill)
    {
        showMessage(tr("The page is not drawn yet, try it again in a moment."));
        return pdf::PDFDynamicFill::Status::Invalid;
    }

    QElapsedTimer timer;
    timer.start();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const std::vector<QPolygonF> boundaries = (m_state.pageIndex == pageIndex) ? m_state.boundaries : std::vector<QPolygonF>();

    // Islands are cut out by their size on the ground, not by their share of the
    // area: a parking island is a tiny part of a large lot
    pdf::PDFDynamicFill::Settings settings = m_settings;
    settings.minimalHoleArea = pdf::PDFDynamicFill::getMinimalHoleArea(m_scaleProvider ? m_scaleProvider(pageIndex, pagePoint) : 0.0);
    settings.minimalHoleAreaRatio = 0.0;
    pdf::PDFDynamicFill::Result result = dynamicFill->findRegion(pagePoint, settings, boundaries);
    QApplication::restoreOverrideCursor();

    if (result.status != pdf::PDFDynamicFill::Status::Found)
    {
        showMessage(getStatusText(result.status));
        Q_EMIT getProxy()->repaintNeeded();
        return result.status;
    }

    pushState();
    m_state.pageIndex = pageIndex;
    m_state.isBoundaryOpen = false;

    if (subtract)
    {
        m_state.region = pdf::PDFDynamicFillRegion::subtract(m_state.region, result.region);
    }
    else
    {
        m_state.region = m_state.region.isEmpty() ? result.region : pdf::PDFDynamicFillRegion::unite(m_state.region, result.region);
        m_state.clickPoints.push_back(pagePoint);
        m_state.ignoredIslandCount += result.ignoredIslandCount;
        m_state.ignoredIslandArea += result.ignoredIslandArea;
    }

    if (m_state.region.isEmpty() && m_state.boundaries.empty())
    {
        m_state.pageIndex = -1;
        m_state.clickPoints.clear();
    }

    if (m_state.region.isEmpty())
    {
        m_state.ignoredIslandCount = 0;
        m_state.ignoredIslandArea = 0.0;
    }

    m_lastMessage.clear();
    QString message = tr("Area found in %1 ms. Click more areas to add them, Enter or double click to create the measurement.").arg(timer.elapsed());
    if (!subtract && result.ignoredIslandCount > 0)
    {
        message = tr("%1 - they are a part of the area. %2").arg(getIgnoredIslandsText(result.ignoredIslandCount, result.ignoredIslandArea, pageIndex, pagePoint), message);
    }
    Q_EMIT messageDisplayRequest(message, result.ignoredIslandCount > 0 ? 8000 : 4000);
    Q_EMIT getProxy()->repaintNeeded();
    return result.status;
}

void DynamicFillTool::addBoundaryPoint(pdf::PDFInteger pageIndex, QPointF pagePoint)
{
    if (pageIndex < 0)
    {
        return;
    }

    if (m_state.pageIndex != -1 && m_state.pageIndex != pageIndex)
    {
        finish();
    }

    pushState();
    m_state.pageIndex = pageIndex;

    if (!m_state.isBoundaryOpen || m_state.boundaries.empty())
    {
        m_state.boundaries.push_back(QPolygonF());
        m_state.isBoundaryOpen = true;
    }

    m_state.boundaries.back() << pagePoint;
    Q_EMIT getProxy()->repaintNeeded();
}

std::vector<Dimension> DynamicFillTool::createDimensions(const pdf::PDFDynamicFillRegion& region, pdf::PDFInteger pageIndex, pdf::PDFReal userUnit)
{
    std::vector<Dimension> dimensions;

    for (const pdf::PDFDynamicFillRegion::Part& part : region.getParts())
    {
        if (part.outer.size() < 3)
        {
            continue;
        }

        std::vector<QPointF> outline(part.outer.cbegin(), part.outer.cend());
        outline.push_back(outline.front());

        std::vector<std::vector<QPointF>> cutouts;
        for (const QPolygonF& hole : part.holes)
        {
            if (hole.size() < 3)
            {
                continue;
            }

            std::vector<QPointF> cutout(hole.cbegin(), hole.cend());
            cutout.push_back(cutout.front());
            cutouts.push_back(qMove(cutout));
        }

        const pdf::PDFReal area = Dimension::computeMeasuredValue(Dimension::Area, outline, userUnit) - Dimension::computeCutoutsArea(outline, cutouts, userUnit);
        Dimension dimension(Dimension::Area, pageIndex, qMax(area, 0.0), qMove(outline));
        dimension.setCutouts(qMove(cutouts));
        dimensions.push_back(qMove(dimension));
    }

    return dimensions;
}

bool DynamicFillTool::finish()
{
    if (m_state.region.isEmpty() || m_state.pageIndex < 0 || !getDocument())
    {
        return false;
    }

    const pdf::PDFPage* page = getDocument()->getCatalog()->getPage(m_state.pageIndex);
    if (!page)
    {
        reset();
        return false;
    }

    // State is cleared before the dimensions are emitted, because creating
    // an annotation changes the document
    State state = qMove(m_state);
    reset();

    std::vector<Dimension> dimensions = createDimensions(state.region, state.pageIndex, page->getUserUnit());
    const std::vector<pdf::PDFDynamicFillRegion::Part>& parts = state.region.getParts();
    for (size_t i = 0; i < dimensions.size() && i < parts.size(); ++i)
    {
        Q_EMIT dimensionCreated(dimensions[i], getScalePoint(parts[i], state.clickPoints));
    }

    return !dimensions.empty();
}

bool DynamicFillTool::undo()
{
    if (m_undoStack.empty())
    {
        return false;
    }

    m_state = qMove(m_undoStack.back());
    m_undoStack.pop_back();
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void DynamicFillTool::reset()
{
    m_state = State();
    m_undoStack.clear();
    m_lastMessage.clear();
    Q_EMIT getProxy()->repaintNeeded();
}

bool DynamicFillTool::cancelPendingInput()
{
    // Escape removes the areas found so far, the tool stays active
    if (!m_state.region.isEmpty() || !m_state.boundaries.empty())
    {
        reset();
        return true;
    }

    return false;
}

void DynamicFillTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            if (finish())
            {
                event->accept();
                return;
            }
            break;

        case Qt::Key_Backspace:
            if (undo())
            {
                event->accept();
                return;
            }
            break;

        case Qt::Key_Escape:
            if (!m_state.region.isEmpty() || !m_state.boundaries.empty())
            {
                reset();
                event->accept();
                return;
            }
            break;

        case Qt::Key_Plus:
        case Qt::Key_Equal:
            setGapTolerance(m_settings.gapTolerance * 2.0);
            showMessage(tr("Gaps up to %1 pt are closed").arg(QLocale().toString(m_settings.gapTolerance, 'g', 3)));
            Q_EMIT getProxy()->repaintNeeded();
            event->accept();
            return;

        case Qt::Key_Minus:
            setGapTolerance(m_settings.gapTolerance * 0.5);
            showMessage(tr("Gaps up to %1 pt are closed").arg(QLocale().toString(m_settings.gapTolerance, 'g', 3)));
            Q_EMIT getProxy()->repaintNeeded();
            event->accept();
            return;

        default:
            break;
    }

    BaseClass::keyPressEvent(widget, event);
}

void DynamicFillTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        m_isPressed = true;
        m_pressPosition = event->pos();
        event->accept();
        return;
    }

    BaseClass::mousePressEvent(widget, event);
}

void DynamicFillTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && m_isPressed)
    {
        m_isPressed = false;
        event->accept();

        // A drag is not a click
        if ((event->pos() - m_pressPosition).manhattanLength() > QApplication::startDragDistance())
        {
            return;
        }

        QPointF pagePoint;
        const pdf::PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex == -1)
        {
            return;
        }

        if (event->modifiers().testFlag(Qt::ShiftModifier))
        {
            addBoundaryPoint(pageIndex, pagePoint);
        }
        else
        {
            fillAt(pageIndex, pagePoint, event->modifiers().testFlag(Qt::ControlModifier));
        }
        return;
    }

    BaseClass::mouseReleaseEvent(widget, event);
}

void DynamicFillTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The first click of the double click has already added the area
    if (event->button() == Qt::LeftButton && !event->modifiers().testFlag(Qt::ShiftModifier))
    {
        m_isPressed = false;
        event->accept();
        finish();
        return;
    }

    if (event->button() == Qt::LeftButton && event->modifiers().testFlag(Qt::ShiftModifier))
    {
        // Double click ends the boundary line
        m_isPressed = false;
        m_state.isBoundaryOpen = false;
        event->accept();
        return;
    }

    BaseClass::mouseDoubleClickEvent(widget, event);
}

void DynamicFillTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    m_mousePosition = event->pos();
    Q_EMIT getProxy()->repaintNeeded();
    BaseClass::mouseMoveEvent(widget, event);
}

QString DynamicFillTool::getIgnoredIslandsText(size_t count, pdf::PDFReal area, pdf::PDFInteger pageIndex, QPointF scalePoint) const
{
    QString areaText;
    if (m_valueFormatter)
    {
        const pdf::PDFPage* page = getDocument() ? getDocument()->getCatalog()->getPage(pageIndex) : nullptr;
        const pdf::PDFReal userUnit = page ? page->getUserUnit() : 1.0;
        areaText = m_valueFormatter(Dimension(Dimension::Area, pageIndex, area * userUnit * userUnit, { scalePoint }), scalePoint).simplified();
    }

    if (areaText.isEmpty())
    {
        return tr("%n small island(s) not cut out", "", int(count));
    }

    return tr("%n small island(s) not cut out (%1)", "", int(count)).arg(areaText);
}

QString DynamicFillTool::getCursorText() const
{
    QStringList lines;

    if (!m_state.region.isEmpty() && m_valueFormatter)
    {
        // The text of a single part is the text of its measurement, the parts
        // are summed otherwise (the perimeters are then not displayed)
        const pdf::PDFPage* page = getDocument() ? getDocument()->getCatalog()->getPage(m_state.pageIndex) : nullptr;
        const pdf::PDFReal userUnit = page ? page->getUserUnit() : 1.0;
        std::vector<Dimension> dimensions = createDimensions(m_state.region, m_state.pageIndex, userUnit);

        if (dimensions.size() == 1)
        {
            lines << m_valueFormatter(dimensions.front(), getScalePoint(m_state.region.getParts().front(), m_state.clickPoints));
        }
        else if (!dimensions.empty())
        {
            pdf::PDFReal area = 0.0;
            for (const Dimension& dimension : dimensions)
            {
                area += dimension.getMeasuredValue();
            }

            const QPointF scalePoint = m_state.clickPoints.empty() ? dimensions.front().getPolygon().front() : m_state.clickPoints.front();
            lines << tr("%1 areas: %2").arg(dimensions.size()).arg(m_valueFormatter(Dimension(Dimension::Area, m_state.pageIndex, area, { scalePoint }), scalePoint));
        }

        const size_t holeCount = m_state.region.getHoleCount();
        if (holeCount > 0)
        {
            lines << tr("%n cutout(s)", nullptr, int(holeCount));
        }

        if (m_state.ignoredIslandCount > 0)
        {
            const QPointF scalePoint = m_state.clickPoints.empty() ? m_state.region.getParts().front().outer.front() : m_state.clickPoints.front();
            lines << getIgnoredIslandsText(m_state.ignoredIslandCount, m_state.ignoredIslandArea, m_state.pageIndex, scalePoint);
        }
    }

    if (!m_lastMessage.isEmpty())
    {
        lines << m_lastMessage;
    }

    if (m_state.region.isEmpty())
    {
        lines << tr("Click inside of an area enclosed by lines");
    }
    else
    {
        lines << tr("Click to add an area, Ctrl + click to remove one");
        lines << tr("Double click or Enter to create the measurement, Backspace to undo");
    }

    lines << tr("Shift + click draws a boundary line, gaps up to %1 pt are closed (+ / -)").arg(QLocale().toString(m_settings.gapTolerance, 'g', 3));
    return lines.join(QChar('\n'));
}

void DynamicFillTool::drawPage(QPainter* painter,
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

    if (pageIndex == m_state.pageIndex)
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        if (!m_state.region.isEmpty())
        {
            QPainterPath path = pagePointToDevicePointMatrix.map(m_state.region.toPainterPath());
            QColor fillColor = convertor.convert(QColor(0, 120, 215), true, false);
            fillColor.setAlpha(70);
            QPen pen(convertor.convert(QColor(0, 90, 180), false, true), pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 2));
            painter->setPen(pen);
            painter->setBrush(fillColor);
            painter->drawPath(path);
        }

        QPen boundaryPen(convertor.convert(QColor(220, 40, 40), false, true), pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 2));
        boundaryPen.setStyle(Qt::DashLine);
        painter->setPen(boundaryPen);
        painter->setBrush(Qt::NoBrush);
        for (const QPolygonF& boundary : m_state.boundaries)
        {
            const QPolygonF mapped = pagePointToDevicePointMatrix.map(boundary);
            painter->drawPolyline(mapped);

            for (const QPointF& point : mapped)
            {
                painter->drawEllipse(point, 3.0, 3.0);
            }
        }

        painter->restore();
    }

    // The text is drawn once, at the page under the cursor
    QPointF pagePoint;
    if (getProxy()->getPageUnderPoint(m_mousePosition, &pagePoint) != pageIndex)
    {
        return;
    }

    const QString text = getCursorText();
    const qreal offset = pdf::PDFWidgetUtils::scaleDPI_x(painter->device(), 16);

    painter->save();
    QFontMetricsF fontMetrics(painter->font());
    QRectF textRect = fontMetrics.boundingRect(QRectF(0, 0, 10000, 10000), Qt::AlignLeft | Qt::AlignTop, text);
    textRect.moveTopLeft(QPointF(m_mousePosition) + QPointF(offset, offset));
    const QRectF backgroundRect = textRect.adjusted(-4, -2, 4, 2);
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 225, 235));
    painter->drawRect(backgroundRect);
    painter->setPen(QColor(Qt::black));
    painter->drawText(textRect, Qt::AlignLeft | Qt::AlignTop, text);
    painter->restore();
}
