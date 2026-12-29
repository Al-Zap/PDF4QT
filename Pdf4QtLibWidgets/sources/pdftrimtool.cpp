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

#include "pdftrimtool.h"
#include "pdfcompiler.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfmarkupcolumns.h"
#include "pdfpainter.h"
#include "pdfsnapper.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

#include "pdfdbgheap.h"

namespace pdf
{

PDFTrimTool::PDFTrimTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent)
{
    setCursor(QCursor(Qt::CrossCursor));
}

PDFTrimTool::~PDFTrimTool() = default;

PDFWidgetAnnotationManager* PDFTrimTool::getAnnotationManager() const
{
    return getProxy()->getAnnotationManager();
}

void PDFTrimTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    m_edges.clear();
    m_newEdges.clear();
    m_isMouseOver = false;
    m_isShiftPressed = false;
    clearFence();
    clearCaches();

    if (active)
    {
        // Handles of the selected markups would cover the lines
        if (PDFWidgetAnnotationManager* annotationManager = getAnnotationManager())
        {
            annotationManager->clearSelection();
        }
    }

    setStage(active ? Stage::Trim : Stage::Inactive);
}

void PDFTrimTool::updateActions()
{
    BaseClass::updateActions();

    // The document has been changed (also by an undo), the previewed markups can be gone
    m_preview.clear();
}

void PDFTrimTool::clearCaches()
{
    m_preview.clear();
    m_items.clear();
    m_itemsPageIndex = -1;
    m_index.reset();
    m_indexCompiledPage.reset();
}

void PDFTrimTool::setStage(Stage stage)
{
    m_stage = stage;
    updatePreview();
    showStageHelp();
}

void PDFTrimTool::showStageHelp()
{
    switch (m_stage)
    {
        case Stage::Inactive:
            break;

        case Stage::SelectEdges:
            Q_EMIT messageDisplayRequest(tr("Trim: click the cutting edges - markups or lines of the drawing - then press Enter. Enter alone uses all markups."), 20000);
            break;

        case Stage::Trim:
            if (m_edges.empty())
            {
                Q_EMIT messageDisplayRequest(tr("Trim: click the piece to remove, or drag across more lines. Shift + click extends a line. T chooses the cutting edges, Enter ends."), 20000);
            }
            else
            {
                Q_EMIT messageDisplayRequest(tr("Trim to %n chosen edge(s): click the piece to remove, or drag across more lines. Shift + click extends a line. Enter ends.", nullptr, int(m_edges.size())), 20000);
            }
            break;
    }
}

void PDFTrimTool::finishLater()
{
    QMetaObject::invokeMethod(this, [this]() { setActive(false); }, Qt::QueuedConnection);
}

void PDFTrimTool::selectEdges()
{
    if (!isActive())
    {
        setActive(true);
    }

    clearFence();
    m_newEdges.clear();
    setStage(Stage::SelectEdges);
}

void PDFTrimTool::confirm()
{
    if (m_stage == Stage::SelectEdges)
    {
        m_edges = std::move(m_newEdges);
        m_newEdges.clear();
        setStage(Stage::Trim);
    }
    else if (m_stage == Stage::Trim)
    {
        finishLater();
    }
}

bool PDFTrimTool::cancelPendingInput()
{
    if (m_stage == Stage::SelectEdges)
    {
        // The edges chosen before stay
        m_newEdges.clear();
        setStage(Stage::Trim);
        return true;
    }

    if (m_isFenceStarted || m_isFenceDragged)
    {
        clearFence();
        updatePreview();
        return true;
    }

    return false;
}

void PDFTrimTool::clearFence()
{
    m_fence.clear();
    m_fencePageIndex = -1;
    m_isPressed = false;
    m_isFenceDragged = false;
    m_isFenceStarted = false;
}

const std::vector<PDFTrimTool::Item>& PDFTrimTool::getItems(PDFInteger pageIndex) const
{
    std::vector<PDFWidgetAnnotationManager::EditableAnnotation> annotations;
    if (const PDFWidgetAnnotationManager* annotationManager = getAnnotationManager(); annotationManager && getDocument())
    {
        annotations = annotationManager->getEditableAnnotations(pageIndex);
    }

    // The parsed annotations are held, so an annotation parsed again is another object
    const bool isCurrent = m_itemsPageIndex == pageIndex &&
                           std::equal(m_items.cbegin(), m_items.cend(), annotations.cbegin(), annotations.cend(),
                                      [](const Item& item, const PDFWidgetAnnotationManager::EditableAnnotation& annotation) { return item.annotation == annotation.annotation && item.isLocked == annotation.isLocked; });
    if (!isCurrent)
    {
        m_items.clear();
        m_items.reserve(annotations.size());
        m_itemsPageIndex = pageIndex;
        for (const PDFWidgetAnnotationManager::EditableAnnotation& annotation : annotations)
        {
            Item item;
            item.annotation = annotation.annotation;
            item.isLocked = annotation.isLocked;
            item.markup = PDFMarkupTrim::getMarkup(&getDocument()->getStorage(), annotation.annotation->getSelfReference());
            m_items.push_back(std::move(item));
        }
    }

    return m_items;
}

PDFTrimTool::PathEdges PDFTrimTool::getEdges(PDFInteger pageIndex, const PDFMarkupTrim::Markup& markup, size_t pathIndex) const
{
    PathEdges result;
    result.isCutByItself = m_edges.empty();

    auto addMarkup = [&](const PDFMarkupTrim::Markup& edgeMarkup)
    {
        const bool isSame = edgeMarkup.annotation == markup.annotation;
        for (size_t i = 0; i < edgeMarkup.paths.size(); ++i)
        {
            if (isSame && i == pathIndex)
            {
                result.isCutByItself = true;
            }
            else
            {
                result.paths.push_back(&edgeMarkup.paths[i]);
            }
        }
    };

    const std::vector<Item>& items = getItems(pageIndex);
    if (m_edges.empty())
    {
        for (const Item& item : items)
        {
            addMarkup(item.markup);
        }
        return result;
    }

    for (const Edge& edge : m_edges)
    {
        if (edge.pageIndex != pageIndex)
        {
            continue;
        }

        if (!edge.annotation.isValid())
        {
            result.paths.push_back(&edge.path);
            continue;
        }

        // The edge is where the markup is now, it could have been trimmed too
        for (const Item& item : items)
        {
            if (item.markup.annotation == edge.annotation)
            {
                addMarkup(item.markup);
            }
        }
    }

    return result;
}

PDFReal PDFTrimTool::getPageLength(QPoint point, int pixels) const
{
    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(point, &pagePoint);
    if (pageIndex < 0)
    {
        return 0.0;
    }

    const std::optional<QPointF> otherPoint = mapToPage(pageIndex, point + QPoint(PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), pixels), 0));
    return otherPoint ? QLineF(pagePoint, *otherPoint).length() : 0.0;
}

std::optional<QPointF> PDFTrimTool::mapToPage(PDFInteger pageIndex, QPoint point) const
{
    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(pageIndex);
    if (!snapshotItem || !snapshotItem->pageToDeviceMatrix.isInvertible())
    {
        return std::nullopt;
    }

    return snapshotItem->pageToDeviceMatrix.inverted().map(QPointF(point));
}

QString PDFTrimTool::getRefusalText(PDFMarkupTrim::Refusal refusal)
{
    switch (refusal)
    {
        case PDFMarkupTrim::Refusal::None:
            break;

        case PDFMarkupTrim::Refusal::Shape:
            return tr("This markup is not a line, it can't be trimmed.");

        case PDFMarkupTrim::Refusal::Area:
            return tr("A measured area can't be trimmed, it would stop being closed. Move its points instead.");

        case PDFMarkupTrim::Refusal::Angle:
            return tr("A measured angle can't be trimmed.");

        case PDFMarkupTrim::Refusal::Cloud:
            return tr("A cloud can't be trimmed.");

        case PDFMarkupTrim::Refusal::Space:
            return tr("A space of the takeoff can't be trimmed. Move its points instead.");

        case PDFMarkupTrim::Refusal::Count:
            return tr("A count marker can't be trimmed.");

        case PDFMarkupTrim::Refusal::Layout:
            return tr("Joists and grids can't be trimmed, they follow their area.");
    }

    return QString();
}

std::optional<PDFTrimTool::Change> PDFTrimTool::createChange(PDFInteger pageIndex, const Item& item, const PDFMarkupTrim::Place& place, bool isExtend, QString* reason) const
{
    const PDFMarkupTrim::Markup& markup = item.markup;
    if (!markup.isTrimmable())
    {
        *reason = getRefusalText(markup.refusal);
        return std::nullopt;
    }

    if (item.isLocked)
    {
        *reason = tr("This markup is locked, it can't be changed.");
        return std::nullopt;
    }

    const PDFMarkupTrim::Path& path = markup.paths[place.path];
    const PathEdges edges = getEdges(pageIndex, markup, place.path);

    Change change;
    change.markup = markup;

    if (isExtend)
    {
        if (!markup.isExtendable)
        {
            *reason = tr("Only the end of a line or of a polyline can be extended.");
            return std::nullopt;
        }

        const std::optional<PDFMarkupTrim::Extension> extension = PDFMarkupTrim::findExtension(path, place.position, edges.paths);
        if (!extension)
        {
            *reason = tr("There is no edge in the direction of this end. Type T to choose a line of the drawing as the edge.");
            return std::nullopt;
        }

        change.operation = Operation::Extend;
        change.extension = *extension;
        change.extension.path = place.path;
        return change;
    }

    const std::vector<PDFReal> cuts = PDFMarkupTrim::findCuts(path, edges.paths, edges.isCutByItself);
    std::optional<PDFMarkupTrim::Piece> piece = PDFMarkupTrim::findPiece(path, cuts, place.position);
    if (!piece)
    {
        if (!cuts.empty())
        {
            *reason = tr("A closed shape must be crossed at two places to be trimmed.");
            return std::nullopt;
        }

        if (!m_edges.empty())
        {
            *reason = tr("The chosen edges do not cross this markup.");
            return std::nullopt;
        }

        // Nothing trims the line, so all of it is removed
        change.operation = Operation::Remove;
        piece = PDFMarkupTrim::getWholePiece(path);
    }

    piece->path = place.path;
    change.pieces = { *piece };
    return change;
}

PDFTrimTool::Changes PDFTrimTool::createChangesAtPoint(QPoint point, bool isExtend, QString* reason) const
{
    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(point, &pagePoint);
    const PDFReal tolerance = getPageLength(point, PICK_TOLERANCE);
    if (pageIndex < 0 || tolerance <= 0.0)
    {
        return { };
    }

    // The nearest line, which can be trimmed, wins over the other markups (areas, spaces)
    const Item* nearestItem = nullptr;
    std::optional<PDFMarkupTrim::Place> nearestPlace;
    for (const Item& item : getItems(pageIndex))
    {
        const std::optional<PDFMarkupTrim::Place> place = PDFMarkupTrim::findPlace(item.markup.paths, pagePoint, tolerance);
        if (!place)
        {
            continue;
        }

        const bool isTrimmable = item.markup.isTrimmable() && !item.isLocked;
        const bool isNearestTrimmable = nearestItem && nearestItem->markup.isTrimmable() && !nearestItem->isLocked;
        if (!nearestItem || (isTrimmable && !isNearestTrimmable) || (isTrimmable == isNearestTrimmable && place->distance <= nearestPlace->distance))
        {
            nearestItem = &item;
            nearestPlace = place;
        }
    }

    if (!nearestItem)
    {
        return { };
    }

    if (std::optional<Change> change = createChange(pageIndex, *nearestItem, *nearestPlace, isExtend, reason))
    {
        return { std::move(*change) };
    }

    return { };
}

PDFTrimTool::Changes PDFTrimTool::createChangesByFence(PDFInteger pageIndex, const std::vector<QPointF>& fence, bool isExtend) const
{
    Changes changes;
    if (pageIndex < 0 || fence.size() < 2)
    {
        return changes;
    }

    for (const Item& item : getItems(pageIndex))
    {
        if (!item.markup.isTrimmable() || item.isLocked)
        {
            continue;
        }

        std::optional<Change> itemChange;
        for (size_t pathIndex = 0; pathIndex < item.markup.paths.size(); ++pathIndex)
        {
            for (const PDFReal position : PDFMarkupTrim::findCrossings(item.markup.paths[pathIndex], fence))
            {
                QString reason;
                std::optional<Change> change = createChange(pageIndex, item, PDFMarkupTrim::Place{ pathIndex, position, 0.0 }, isExtend, &reason);
                if (!change)
                {
                    continue;
                }

                if (!itemChange)
                {
                    itemChange = std::move(change);
                    continue;
                }

                // A piece crossed twice is removed once
                for (const PDFMarkupTrim::Piece& piece : change->pieces)
                {
                    const bool isKnown = std::any_of(itemChange->pieces.cbegin(), itemChange->pieces.cend(),
                                                     [&piece](const PDFMarkupTrim::Piece& other) { return other.path == piece.path && other.from == piece.from; });
                    if (!isKnown)
                    {
                        itemChange->pieces.push_back(piece);
                    }
                }

                if (change->operation == Operation::Trim)
                {
                    itemChange->operation = Operation::Trim;
                }
            }
        }

        if (itemChange)
        {
            changes.push_back(std::move(*itemChange));
        }
    }

    return changes;
}

void PDFTrimTool::updatePreview()
{
    m_preview.clear();

    if (m_stage == Stage::Trim && m_isMouseOver && getDocument())
    {
        if (m_isFenceDragged)
        {
            m_preview = createChangesByFence(m_fencePageIndex, m_fence, m_isShiftPressed);
        }
        else if (m_isFenceStarted)
        {
            if (const std::optional<QPointF> point = mapToPage(m_fencePageIndex, m_mousePoint))
            {
                m_preview = createChangesByFence(m_fencePageIndex, { m_fence.front(), *point }, m_isShiftPressed);
            }
        }
        else
        {
            QString reason;
            m_preview = createChangesAtPoint(m_mousePoint, m_isShiftPressed, &reason);
        }
    }

    Q_EMIT getProxy()->repaintNeeded();
}

void PDFTrimTool::apply(const Changes& changes)
{
    const PDFDocument* document = getDocument();
    PDFWidgetAnnotationManager* annotationManager = getAnnotationManager();
    if (!document || !annotationManager || changes.empty())
    {
        return;
    }

    PDFDocumentModifier modifier(document);
    modifier.markAnnotationsChanged();

    const PDFMarkupColumns columns = PDFMarkupColumnSet::getColumns(document);
    int trimmedCount = 0;
    int removedCount = 0;
    int extendedCount = 0;
    for (const Change& change : changes)
    {
        if (change.operation == Operation::Extend)
        {
            extendedCount += PDFMarkupTrim::extend(modifier.getBuilder(), change.markup, change.extension) ? 1 : 0;
            continue;
        }

        const PDFMarkupTrim::Result result = PDFMarkupTrim::trim(modifier.getBuilder(), change.markup, change.pieces, columns);
        if (result.isChanged)
        {
            ++(result.isRemoved ? removedCount : trimmedCount);
        }
    }

    if (trimmedCount + removedCount + extendedCount == 0 || !modifier.finalize())
    {
        return;
    }

    m_preview.clear();
    Q_EMIT annotationManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));

    QStringList texts;
    if (trimmedCount > 0)
    {
        texts << tr("%n markup(s) trimmed.", nullptr, trimmedCount);
    }
    if (extendedCount > 0)
    {
        texts << tr("%n markup(s) extended.", nullptr, extendedCount);
    }
    if (removedCount > 0)
    {
        texts << tr("%n markup(s) removed.", nullptr, removedCount);
    }
    texts << tr("Click the next piece, Enter ends.");
    Q_EMIT messageDisplayRequest(texts.join(QChar(' ')), 10000);
}

void PDFTrimTool::applyFence(bool isExtend)
{
    const Changes changes = createChangesByFence(m_fencePageIndex, m_fence, isExtend);
    clearFence();

    if (changes.empty())
    {
        Q_EMIT messageDisplayRequest(isExtend ? tr("The fence crosses no line, which can be extended.") : tr("The fence crosses no line, which can be trimmed."), 8000);
    }

    apply(changes);
}

PDFMarkupTrim::Path PDFTrimTool::findDrawingLine(PDFInteger pageIndex, const QPointF& pagePoint, PDFReal tolerance)
{
    PDFMarkupTrim::Path path;
    std::shared_ptr<const PDFPrecompiledPage> compiledPage = getProxy()->getCompiler()->getCompiledPageShared(pageIndex, PDFAsynchronousPageCompiler::CompileMode::None);
    if (!compiledPage || !compiledPage->isValid())
    {
        return path;
    }

    if (!m_index || m_indexCompiledPage != compiledPage)
    {
        // The index of a large drawing takes a moment, it is built once for the compiled page
        m_index = std::make_shared<const PDFPageGeometrySnapIndex>(PDFPageGeometrySnapIndex::create(compiledPage.get()));
        m_indexCompiledPage = compiledPage;
    }

    path.points = m_index->traceLine(pagePoint, tolerance, &path.isClosed);
    if (path.isClosed && path.points.size() > 1 && QLineF(path.points.front(), path.points.back()).length() < PDFMarkupTrim::TOUCH_TOLERANCE)
    {
        path.points.pop_back();
    }

    if (!path.isValid())
    {
        path.isClosed = false;
    }
    return path;
}

void PDFTrimTool::toggleEdge(QPoint point)
{
    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(point, &pagePoint);
    const PDFReal tolerance = getPageLength(point, PICK_TOLERANCE);
    if (pageIndex < 0 || tolerance <= 0.0)
    {
        return;
    }

    Edge edge;
    edge.pageIndex = pageIndex;

    PDFReal nearestDistance = tolerance;
    for (const Item& item : getItems(pageIndex))
    {
        const std::optional<PDFMarkupTrim::Place> place = PDFMarkupTrim::findPlace(item.markup.paths, pagePoint, nearestDistance);
        if (place)
        {
            nearestDistance = place->distance;
            edge.annotation = item.markup.annotation;
        }
    }

    if (!edge.annotation.isValid())
    {
        edge.path = findDrawingLine(pageIndex, pagePoint, tolerance);
        if (!edge.path.isValid())
        {
            Q_EMIT messageDisplayRequest(tr("There is no markup and no line of the drawing here. Click the cutting edges, then press Enter."), 8000);
            return;
        }
    }

    // A second click takes the edge back
    auto it = std::find_if(m_newEdges.begin(), m_newEdges.end(), [&edge](const Edge& other)
    {
        return other.pageIndex == edge.pageIndex && other.annotation == edge.annotation && (edge.annotation.isValid() || other.path.points == edge.path.points ||
               std::equal(other.path.points.cbegin(), other.path.points.cend(), edge.path.points.crbegin(), edge.path.points.crend()));
    });
    if (it != m_newEdges.end())
    {
        m_newEdges.erase(it);
    }
    else
    {
        m_newEdges.push_back(std::move(edge));
    }

    Q_EMIT messageDisplayRequest(tr("%n cutting edge(s) chosen. Click the next one, or press Enter.", nullptr, int(m_newEdges.size())), 20000);
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFTrimTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    Q_UNUSED(rect);

    if (m_stage == Stage::Inactive)
    {
        return;
    }

    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const qreal unit = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 1);

    // The dashes are filled outlines, because the Blend2D engine draws dashed pens as solid lines
    auto drawPoints = [painter, unit](const QTransform& matrix, const std::vector<QPointF>& points, const QColor& color, qreal width, bool isDashed)
    {
        QPainterPath path;
        path.addPolygon(matrix.map(QPolygonF(QList<QPointF>(points.cbegin(), points.cend()))));

        QPainterPathStroker stroker;
        stroker.setWidth(width * unit);
        stroker.setCapStyle(Qt::FlatCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        if (isDashed)
        {
            const qreal dash = 6.0 / width;
            stroker.setDashPattern({ dash, dash * 0.7 });
        }
        painter->fillPath(stroker.createStroke(path), color);
    };

    auto drawEdge = [&drawPoints](const QTransform& matrix, const PDFMarkupTrim::Path& path)
    {
        std::vector<QPointF> points = path.points;
        if (path.isClosed && !points.empty())
        {
            points.push_back(points.front());
        }
        drawPoints(matrix, points, QColor(0, 120, 215, 170), 4.0, true);
    };

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setBrush(Qt::NoBrush);

    // Cutting edges chosen by the user
    for (const Edge& edge : m_stage == Stage::SelectEdges ? m_newEdges : m_edges)
    {
        const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(edge.pageIndex);
        if (!snapshotItem)
        {
            continue;
        }

        if (edge.annotation.isValid())
        {
            const PDFMarkupTrim::Markup markup = PDFMarkupTrim::getMarkup(&getDocument()->getStorage(), edge.annotation);
            for (const PDFMarkupTrim::Path& path : markup.paths)
            {
                drawEdge(snapshotItem->pageToDeviceMatrix, path);
            }
        }
        else
        {
            drawEdge(snapshotItem->pageToDeviceMatrix, edge.path);
        }
    }

    // What the click does
    QPointF pagePoint;
    const PDFInteger pageIndex = m_isFenceDragged || m_isFenceStarted ? m_fencePageIndex : getProxy()->getPageUnderPoint(m_mousePoint, &pagePoint);
    const PDFWidgetSnapshot::SnapshotItem* snapshotItem = pageIndex >= 0 ? snapshot.getPageSnapshot(pageIndex) : nullptr;
    if (snapshotItem)
    {
        const QTransform& matrix = snapshotItem->pageToDeviceMatrix;
        for (const Change& change : m_preview)
        {
            if (change.operation == Operation::Extend)
            {
                drawPoints(matrix, { change.extension.from, change.extension.to }, QColor(0, 150, 60), 2.5, true);
                continue;
            }

            for (const PDFMarkupTrim::Piece& piece : change.pieces)
            {
                // The removed piece fades and it is crossed out by a dashed line
                const std::vector<QPointF> points = PDFMarkupTrim::getPiecePoints(change.markup.paths[piece.path], piece.from, piece.to);
                drawPoints(matrix, points, QColor(255, 255, 255, 200), 6.0, false);
                drawPoints(matrix, points, QColor(220, 30, 30), 2.0, true);
            }
        }

        // Fence
        if (m_isFenceDragged || m_isFenceStarted)
        {
            std::vector<QPointF> fence = m_fence;
            if (m_isFenceStarted && !m_isFenceDragged)
            {
                if (const std::optional<QPointF> point = mapToPage(m_fencePageIndex, m_mousePoint))
                {
                    fence.push_back(*point);
                }
            }
            drawPoints(matrix, fence, QColor(90, 90, 90), 1.0, true);
        }

        // A whole markup is removed, when nothing crosses it: the label says it before the click
        if (!m_preview.empty())
        {
            const bool isRemoved = std::all_of(m_preview.cbegin(), m_preview.cend(), [](const Change& change) { return change.operation == Operation::Remove; });
            const QString label = m_preview.front().operation == Operation::Extend ? tr("Extend") : (isRemoved ? tr("Delete") : tr("Trim"));
            // Above the cursor, the tooltip with the comment of the markup is below it
            const QPointF textPosition = QPointF(m_mousePoint) + QPointF(14.0, -14.0) * unit;
            const QRectF textRectangle = QRectF(painter->fontMetrics().boundingRect(label)).adjusted(-4.0, -2.0, 4.0, 2.0).translated(textPosition);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(255, 255, 255, 230));
            painter->drawRoundedRect(textRectangle, 3.0, 3.0);
            painter->setPen(QColor(Qt::black));
            painter->drawText(textRectangle, Qt::AlignCenter, label);
        }
    }

    painter->restore();
}

void PDFTrimTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive || (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
    {
        return;
    }

    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            event->accept();
            break;

        case Qt::Key_T:
            if (m_isOptionKeyUsed && m_isOptionKeyUsed())
            {
                event->accept();
            }
            break;

        default:
            break;
    }
}

void PDFTrimTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive)
    {
        return;
    }

    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            event->accept();
            confirm();
            break;

        case Qt::Key_T:
            if (m_isOptionKeyUsed && m_isOptionKeyUsed() && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)))
            {
                event->accept();
                selectEdges();
            }
            break;

        case Qt::Key_Shift:
            m_isShiftPressed = true;
            updatePreview();
            break;

        default:
            break;
    }
}

void PDFTrimTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage != Stage::Inactive && event->key() == Qt::Key_Shift)
    {
        m_isShiftPressed = false;
        updatePreview();
    }
}

void PDFTrimTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive)
    {
        return;
    }

    if (event->button() == Qt::RightButton)
    {
        // The right button is Enter
        event->accept();
        confirm();
        return;
    }

    if (event->button() != Qt::LeftButton)
    {
        // The view is moved by the middle button
        return;
    }

    event->accept();
    m_mousePoint = event->pos();
    m_pressPoint = event->pos();
    m_isMouseOver = true;
    m_isShiftPressed = event->modifiers().testFlag(Qt::ShiftModifier);

    if (m_stage == Stage::Trim)
    {
        m_isPressed = true;
        if (!m_isFenceStarted)
        {
            QPointF pagePoint;
            m_fencePageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
            m_fence = { pagePoint };
        }
    }
}

void PDFTrimTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The second one of two quick clicks trims too
    mousePressEvent(widget, event);
}

void PDFTrimTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive)
    {
        return;
    }

    m_mousePoint = event->pos();
    m_isMouseOver = true;
    m_isShiftPressed = event->modifiers().testFlag(Qt::ShiftModifier);

    if (m_isPressed && m_fencePageIndex >= 0)
    {
        event->accept();

        const int fenceDistance = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), FENCE_DISTANCE);
        if (!m_isFenceDragged && !m_isFenceStarted && (event->pos() - m_pressPoint).manhattanLength() >= fenceDistance)
        {
            m_isFenceDragged = true;
        }

        if (m_isFenceDragged)
        {
            if (const std::optional<QPointF> point = mapToPage(m_fencePageIndex, event->pos()))
            {
                m_fence.push_back(*point);
            }
        }
    }

    updatePreview();
}

void PDFTrimTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive || (event->button() != Qt::LeftButton && event->button() != Qt::RightButton))
    {
        return;
    }

    event->accept();
    if (event->button() == Qt::RightButton)
    {
        return;
    }

    const bool isExtend = event->modifiers().testFlag(Qt::ShiftModifier);
    m_mousePoint = event->pos();

    if (m_stage == Stage::SelectEdges)
    {
        toggleEdge(m_pressPoint);
        return;
    }

    if (!m_isPressed)
    {
        return;
    }
    m_isPressed = false;

    if (m_fencePageIndex < 0)
    {
        clearFence();
        return;
    }

    if (m_isFenceDragged)
    {
        if (const std::optional<QPointF> point = mapToPage(m_fencePageIndex, event->pos()))
        {
            m_fence.push_back(*point);
        }
        applyFence(isExtend);
    }
    else if (m_isFenceStarted)
    {
        if (const std::optional<QPointF> point = mapToPage(m_fencePageIndex, event->pos()))
        {
            m_fence = { m_fence.front(), *point };
        }
        applyFence(isExtend);
    }
    else
    {
        // The click is where the button was pressed
        QString reason;
        const Changes changes = createChangesAtPoint(m_pressPoint, isExtend, &reason);
        if (!changes.empty())
        {
            clearFence();
            apply(changes);
        }
        else if (!reason.isEmpty())
        {
            clearFence();
            Q_EMIT messageDisplayRequest(reason, 8000);
        }
        else
        {
            m_isFenceStarted = true;
            Q_EMIT messageDisplayRequest(tr("There is no line here. Click the second point of a fence, all the lines crossed by it will be trimmed. Esc cancels the fence."), 10000);
        }
    }

    updatePreview();
}

}   // namespace pdf
