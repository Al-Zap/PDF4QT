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

#include "formdesignertool.h"

#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfdocumentbuilder.h"
#include "pdfwidgetutils.h"
#include "pdfcompiler.h"
#include "pdfpainterutils.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QApplication>

#include <cmath>

namespace pdfplugin
{

FormDesignerController::FormDesignerController(pdf::PDFToolManager* toolManager, QObject* parent) :
    QObject(parent),
    m_toolManager(toolManager)
{

}

void FormDesignerController::setDocument(const pdf::PDFDocument* document)
{
    if (m_document == document)
    {
        return;
    }

    m_document = document;
    m_widgetCacheValid = false;
    m_widgetCache.clear();

    // Widgets, which no longer exist, are removed from the selection
    std::vector<pdf::PDFObjectReference> selection;
    for (pdf::PDFObjectReference widget : m_selection)
    {
        if (getWidget(widget))
        {
            selection.push_back(widget);
        }
    }

    if (selection != m_selection)
    {
        m_selection = std::move(selection);
    }

    Q_EMIT selectionChanged();
}

void FormDesignerController::updateWidgetCache() const
{
    if (m_widgetCacheValid)
    {
        return;
    }

    m_widgetCacheValid = true;
    m_widgetCache.clear();

    if (!m_document)
    {
        return;
    }

    const size_t pageCount = m_document->getCatalog()->getPageCount();
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        std::vector<pdf::PDFObjectReference> widgets = pdf::PDFFormDesigner::getWidgets(m_document, pdf::PDFInteger(pageIndex));
        if (widgets.empty())
        {
            continue;
        }

        std::vector<WidgetInfo>& infos = m_widgetCache[pdf::PDFInteger(pageIndex)];
        for (pdf::PDFObjectReference widget : widgets)
        {
            std::optional<pdf::PDFFormFieldDesign> design = pdf::PDFFormDesigner::readField(m_document, widget);
            if (!design || design->rect.isEmpty())
            {
                continue;
            }

            WidgetInfo info;
            info.widget = widget;
            info.pageIndex = pdf::PDFInteger(pageIndex);
            info.rect = design->rect;
            info.name = pdf::PDFFormDesigner::getFieldName(&m_document->getStorage(), widget);
            info.type = design->type;
            if (info.type == pdf::PDFFormFieldDesign::Type::RadioButton)
            {
                info.name += QString(" (%1)").arg(design->exportValue);
            }
            infos.push_back(info);
        }
    }
}

const std::vector<FormDesignerController::WidgetInfo>& FormDesignerController::getWidgets(pdf::PDFInteger pageIndex) const
{
    static const std::vector<WidgetInfo> empty;
    updateWidgetCache();
    auto it = m_widgetCache.find(pageIndex);
    return it != m_widgetCache.cend() ? it->second : empty;
}

std::optional<FormDesignerController::WidgetInfo> FormDesignerController::getWidget(pdf::PDFObjectReference widget) const
{
    updateWidgetCache();
    for (const auto& [pageIndex, infos] : m_widgetCache)
    {
        for (const WidgetInfo& info : infos)
        {
            if (info.widget == widget)
            {
                return info;
            }
        }
    }
    return std::nullopt;
}

bool FormDesignerController::isSelected(pdf::PDFObjectReference widget) const
{
    return std::find(m_selection.cbegin(), m_selection.cend(), widget) != m_selection.cend();
}

void FormDesignerController::setSelection(std::vector<pdf::PDFObjectReference> selection)
{
    if (m_selection != selection)
    {
        m_selection = std::move(selection);
        Q_EMIT selectionChanged();
    }
}

void FormDesignerController::toggleSelection(pdf::PDFObjectReference widget)
{
    std::vector<pdf::PDFObjectReference> selection = m_selection;
    auto it = std::find(selection.begin(), selection.end(), widget);
    if (it != selection.end())
    {
        selection.erase(it);
    }
    else
    {
        selection.push_back(widget);
    }
    setSelection(std::move(selection));
}

void FormDesignerController::selectAll(pdf::PDFInteger pageIndex)
{
    std::vector<pdf::PDFObjectReference> selection;
    for (const WidgetInfo& info : getWidgets(pageIndex))
    {
        selection.push_back(info.widget);
    }
    setSelection(std::move(selection));
}

bool FormDesignerController::isModificationAllowed(const pdf::PDFDocument* document)
{
    return document && document->getStorage().getSecurityHandler()->isAllowed(pdf::PDFSecurityHandler::Permission::ModifyInteractiveItems);
}

bool FormDesignerController::modify(const std::function<bool(pdf::PDFDocumentBuilder*)>& function)
{
    if (!isModificationAllowed())
    {
        return false;
    }

    pdf::PDFDocumentModifier modifier(m_document);
    if (!function(modifier.getBuilder()))
    {
        return false;
    }

    // Structure of the form is changed, the form is parsed again
    modifier.markReset();
    if (!modifier.finalize())
    {
        return false;
    }

    // A reset of the document turns the active tool off, the tool of the form designer stays active
    FormDesignerTool* activeTool = dynamic_cast<FormDesignerTool*>(m_toolManager->getActiveTool());

    const pdf::PDFModifiedDocument::ModificationFlags flags = modifier.getFlags() | pdf::PDFModifiedDocument::PreserveUndoRedo | pdf::PDFModifiedDocument::PreserveView;
    Q_EMIT m_toolManager->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, flags));

    if (activeTool && !activeTool->isActive() && m_document)
    {
        m_toolManager->setActiveTool(activeTool);
    }
    return true;
}

pdf::PDFObjectReference FormDesignerController::createField(const pdf::PDFFormFieldDesign& design)
{
    std::vector<pdf::PDFObjectReference> widgets = createFields({ design });
    return widgets.empty() ? pdf::PDFObjectReference() : widgets.front();
}

std::vector<pdf::PDFObjectReference> FormDesignerController::createFields(const std::vector<pdf::PDFFormFieldDesign>& designs)
{
    std::vector<pdf::PDFObjectReference> widgets;
    modify([&](pdf::PDFDocumentBuilder* builder)
    {
        for (const pdf::PDFFormFieldDesign& design : designs)
        {
            pdf::PDFObjectReference widget = pdf::PDFFormDesigner::createField(builder, design);
            if (widget.isValid())
            {
                widgets.push_back(widget);
            }
        }
        return !widgets.empty();
    });

    if (!widgets.empty())
    {
        setSelection(widgets);
    }
    return widgets;
}

bool FormDesignerController::moveSelection(const QPointF& offset)
{
    if (m_selection.empty() || offset.isNull())
    {
        return false;
    }

    return modify([&](pdf::PDFDocumentBuilder* builder)
    {
        bool modified = false;
        for (pdf::PDFObjectReference widget : m_selection)
        {
            if (std::optional<WidgetInfo> info = getWidget(widget))
            {
                modified = pdf::PDFFormDesigner::setWidgetRectangle(builder, widget, info->rect.translated(offset)) || modified;
            }
        }
        return modified;
    });
}

bool FormDesignerController::setWidgetRectangle(pdf::PDFObjectReference widget, const QRectF& rect)
{
    return modify([&](pdf::PDFDocumentBuilder* builder) { return pdf::PDFFormDesigner::setWidgetRectangle(builder, widget, rect); });
}

bool FormDesignerController::updateField(pdf::PDFObjectReference widget, const pdf::PDFFormFieldDesign& design)
{
    return modify([&](pdf::PDFDocumentBuilder* builder) { return pdf::PDFFormDesigner::updateField(builder, widget, design); });
}

bool FormDesignerController::deleteSelection()
{
    if (m_selection.empty())
    {
        return false;
    }

    const std::vector<pdf::PDFObjectReference> widgets = m_selection;
    m_selection.clear();
    const bool result = modify([&](pdf::PDFDocumentBuilder* builder)
    {
        pdf::PDFFormDesigner::removeWidgets(builder, widgets);
        return true;
    });
    Q_EMIT selectionChanged();
    return result;
}

bool FormDesignerController::duplicateSelection(const QPointF& offset)
{
    if (m_selection.empty())
    {
        return false;
    }

    std::vector<pdf::PDFObjectReference> copies;
    const bool result = modify([&](pdf::PDFDocumentBuilder* builder)
    {
        for (pdf::PDFObjectReference widget : m_selection)
        {
            pdf::PDFObjectReference copy = pdf::PDFFormDesigner::duplicateWidget(builder, widget, offset);
            if (copy.isValid())
            {
                copies.push_back(copy);
            }
        }
        return !copies.empty();
    });

    if (result)
    {
        setSelection(copies);
    }
    return result;
}

bool FormDesignerController::alignSelection(Alignment alignment)
{
    if (m_selection.size() < 2)
    {
        return false;
    }

    std::optional<WidgetInfo> reference = getWidget(m_selection.front());
    if (!reference)
    {
        return false;
    }

    return modify([&](pdf::PDFDocumentBuilder* builder)
    {
        bool modified = false;
        for (size_t i = 1; i < m_selection.size(); ++i)
        {
            std::optional<WidgetInfo> info = getWidget(m_selection[i]);
            if (!info)
            {
                continue;
            }

            QRectF rect = info->rect;
            switch (alignment)
            {
                case Alignment::Left:
                    rect.moveLeft(reference->rect.left());
                    break;
                case Alignment::Right:
                    rect.moveRight(reference->rect.right());
                    break;
                case Alignment::Top:
                    rect.moveBottom(reference->rect.bottom());
                    break;
                case Alignment::Bottom:
                    rect.moveTop(reference->rect.top());
                    break;
                case Alignment::CenterHorizontally:
                    rect.moveCenter(QPointF(reference->rect.center().x(), rect.center().y()));
                    break;
                case Alignment::CenterVertically:
                    rect.moveCenter(QPointF(rect.center().x(), reference->rect.center().y()));
                    break;
            }

            if (rect != info->rect)
            {
                modified = pdf::PDFFormDesigner::setWidgetRectangle(builder, info->widget, rect) || modified;
            }
        }
        return modified;
    });
}

bool FormDesignerController::matchSelectionSize(SizeMatch match)
{
    if (m_selection.size() < 2)
    {
        return false;
    }

    std::optional<WidgetInfo> reference = getWidget(m_selection.front());
    if (!reference)
    {
        return false;
    }

    return modify([&](pdf::PDFDocumentBuilder* builder)
    {
        bool modified = false;
        for (size_t i = 1; i < m_selection.size(); ++i)
        {
            std::optional<WidgetInfo> info = getWidget(m_selection[i]);
            if (!info)
            {
                continue;
            }

            // The top left corner (as displayed on an upright page) stays
            QRectF rect = info->rect;
            const qreal top = rect.bottom();
            if (match != SizeMatch::Height)
            {
                rect.setWidth(reference->rect.width());
            }
            if (match != SizeMatch::Width)
            {
                rect.setHeight(reference->rect.height());
                rect.moveBottom(top);
            }

            if (rect != info->rect)
            {
                modified = pdf::PDFFormDesigner::setWidgetRectangle(builder, info->widget, rect) || modified;
            }
        }
        return modified;
    });
}

pdf::PDFFormFieldDesign FormDesignerController::getDefaultDesign(pdf::PDFFormFieldDesign::Type type) const
{
    auto it = m_defaultDesigns.find(type);
    if (it != m_defaultDesigns.cend())
    {
        return it->second;
    }

    // Like in other applications, text fields have no border and no background
    // by default (the fields are drawn over the boxes of the form), check boxes
    // and radio buttons have a thin border, so they are visible on blank paper.
    pdf::PDFFormFieldDesign design = pdf::PDFFormFieldDesign::createDefault(type);
    switch (type)
    {
        case pdf::PDFFormFieldDesign::Type::CheckBox:
        case pdf::PDFFormFieldDesign::Type::RadioButton:
            design.borderColor = Qt::black;
            design.backgroundColor = QColor();
            break;

        case pdf::PDFFormFieldDesign::Type::PushButton:
            break;

        default:
            design.borderColor = QColor();
            design.backgroundColor = QColor();
            break;
    }
    return design;
}

void FormDesignerController::setDefaultDesign(const pdf::PDFFormFieldDesign& design)
{
    // Only the appearance is remembered
    pdf::PDFFormFieldDesign defaultDesign = getDefaultDesign(design.type);
    defaultDesign.fontSize = design.fontSize;
    defaultDesign.textColor = design.textColor;
    defaultDesign.borderColor = design.borderColor;
    defaultDesign.backgroundColor = design.backgroundColor;
    defaultDesign.borderWidth = design.borderWidth;
    defaultDesign.borderStyle = design.borderStyle;
    defaultDesign.alignment = design.alignment;
    defaultDesign.checkStyle = design.checkStyle;
    m_defaultDesigns[design.type] = defaultDesign;
}

QSizeF FormDesignerController::getDefaultSize(pdf::PDFFormFieldDesign::Type type)
{
    switch (type)
    {
        case pdf::PDFFormFieldDesign::Type::Text:
        case pdf::PDFFormFieldDesign::Type::ComboBox:
            return QSizeF(144.0, 20.0);
        case pdf::PDFFormFieldDesign::Type::CheckBox:
        case pdf::PDFFormFieldDesign::Type::RadioButton:
            return QSizeF(12.0, 12.0);
        case pdf::PDFFormFieldDesign::Type::ListBox:
            return QSizeF(144.0, 60.0);
        case pdf::PDFFormFieldDesign::Type::Signature:
            return QSizeF(180.0, 36.0);
        case pdf::PDFFormFieldDesign::Type::PushButton:
            return QSizeF(72.0, 22.0);
    }
    return QSizeF(144.0, 20.0);
}

FormDesignerTool::FormDesignerTool(pdf::PDFDrawWidgetProxy* proxy,
                                   pdf::PDFToolManager* toolManager,
                                   QAction* action,
                                   std::optional<pdf::PDFFormFieldDesign::Type> createType,
                                   FormDesignerController* controller,
                                   QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_createType(createType),
    m_controller(controller)
{
    connect(m_controller, &FormDesignerController::selectionChanged, this, [this]()
    {
        if (isActive())
        {
            Q_EMIT getProxy()->repaintNeeded();
        }
    });

    updateActions();
}

void FormDesignerTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    m_mode = Mode::None;
    if (active)
    {
        setCursor(m_createType ? QCursor(Qt::CrossCursor) : QCursor(Qt::ArrowCursor));
        if (m_createType)
        {
            Q_EMIT messageDisplayRequest(tr("Drag a rectangle on the page to create a %1, or click to create it in the default size. Hold Shift to create more fields.").arg(pdf::PDFFormFieldDesign::getTypeName(*m_createType).toLower()), 10000);
        }
        else
        {
            Q_EMIT messageDisplayRequest(tr("Click a field to select it, drag it to move it, drag a handle to resize it. Double-click opens its properties, Delete removes it."), 10000);
        }
    }
    else
    {
        unsetCursor();

        // Selection is shown only by the tools of the form designer. When the work
        // with the form fields ends (for example by Escape), the selection is cleared.
        QMetaObject::invokeMethod(this, [this]()
        {
            if (!dynamic_cast<FormDesignerTool*>(m_toolManager->getActiveTool()))
            {
                m_controller->clearSelection();
            }
        }, Qt::QueuedConnection);
    }

    Q_EMIT getProxy()->repaintNeeded();
}

void FormDesignerTool::updateActions()
{
    BaseClass::updateActions();

    if (QAction* action = getAction())
    {
        action->setEnabled(FormDesignerController::isModificationAllowed(getDocument()));
    }
}

QPointF FormDesignerTool::mapToPage(pdf::PDFInteger pageIndex, const QPoint& devicePoint) const
{
    const pdf::PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    if (const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(pageIndex))
    {
        return item->pageToDeviceMatrix.inverted().map(QPointF(devicePoint));
    }
    return QPointF();
}

std::optional<FormDesignerController::WidgetInfo> FormDesignerTool::hitTestWidget(pdf::PDFInteger pageIndex, const QPointF& pagePoint) const
{
    const std::vector<FormDesignerController::WidgetInfo>& widgets = m_controller->getWidgets(pageIndex);

    // Selected widgets have precedence, then the widgets drawn last
    for (auto it = widgets.crbegin(); it != widgets.crend(); ++it)
    {
        if (m_controller->isSelected(it->widget) && it->rect.adjusted(-1, -1, 1, 1).contains(pagePoint))
        {
            return *it;
        }
    }
    for (auto it = widgets.crbegin(); it != widgets.crend(); ++it)
    {
        if (it->rect.adjusted(-1, -1, 1, 1).contains(pagePoint))
        {
            return *it;
        }
    }
    return std::nullopt;
}

std::array<QPointF, FormDesignerTool::HANDLE_COUNT> FormDesignerTool::getHandles(const QRectF& deviceRect) const
{
    const QRectF r = deviceRect.normalized();
    return { r.topLeft(), QPointF(r.center().x(), r.top()), r.topRight(), QPointF(r.right(), r.center().y()),
             r.bottomRight(), QPointF(r.center().x(), r.bottom()), r.bottomLeft(), QPointF(r.left(), r.center().y()) };
}

int FormDesignerTool::hitTestHandle(const QPoint& devicePoint, pdf::PDFObjectReference* widget) const
{
    if (m_controller->getSelection().size() != 1)
    {
        return -1;
    }

    std::optional<FormDesignerController::WidgetInfo> info = m_controller->getWidget(m_controller->getSelection().front());
    if (!info)
    {
        return -1;
    }

    const pdf::PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(info->pageIndex);
    if (!item)
    {
        return -1;
    }

    const qreal tolerance = pdf::PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 5);
    const std::array<QPointF, HANDLE_COUNT> handles = getHandles(item->pageToDeviceMatrix.mapRect(info->rect));
    for (int i = 0; i < HANDLE_COUNT; ++i)
    {
        if (qAbs(handles[i].x() - devicePoint.x()) <= tolerance && qAbs(handles[i].y() - devicePoint.y()) <= tolerance)
        {
            *widget = info->widget;
            return i;
        }
    }
    return -1;
}

QRectF FormDesignerTool::getResizedRect() const
{
    const pdf::PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(m_pageIndex);
    if (!item)
    {
        return m_resizedRect;
    }

    const QTransform& matrix = item->pageToDeviceMatrix;
    QRectF deviceRect = matrix.mapRect(m_resizedRect).normalized();
    const QPointF delta = matrix.map(m_currentPoint) - matrix.map(m_startPoint);

    const bool left = m_handle == 0 || m_handle == 6 || m_handle == 7;
    const bool right = m_handle == 2 || m_handle == 3 || m_handle == 4;
    const bool top = m_handle == 0 || m_handle == 1 || m_handle == 2;
    const bool bottom = m_handle == 4 || m_handle == 5 || m_handle == 6;

    if (left)
    {
        deviceRect.setLeft(deviceRect.left() + delta.x());
    }
    if (right)
    {
        deviceRect.setRight(deviceRect.right() + delta.x());
    }
    if (top)
    {
        deviceRect.setTop(deviceRect.top() + delta.y());
    }
    if (bottom)
    {
        deviceRect.setBottom(deviceRect.bottom() + delta.y());
    }

    QRectF rect = matrix.inverted().mapRect(deviceRect.normalized()).normalized();

    // Minimal size of a field
    if (rect.width() < 4.0)
    {
        rect.setWidth(4.0);
    }
    if (rect.height() < 4.0)
    {
        rect.setHeight(4.0);
    }
    return rect;
}

void FormDesignerTool::drawPage(QPainter* painter,
                                pdf::PDFInteger pageIndex,
                                const pdf::PDFPrecompiledPage* compiledPage,
                                pdf::PDFTextLayoutGetter& layoutGetter,
                                const QTransform& pagePointToDevicePointMatrix,
                                const pdf::PDFColorConvertor& convertor,
                                QList<pdf::PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(convertor);
    Q_UNUSED(errors);

    if (!isActive())
    {
        return;
    }

    pdf::PDFPainterStateGuard guard(painter);
    painter->setRenderHint(QPainter::Antialiasing, false);

    const QColor fieldColor(40, 110, 220);
    const QColor selectedColor(220, 90, 0);
    QFont font = painter->font();
    font.setPixelSize(qMax(9, int(pdf::PDFWidgetUtils::scaleDPI_y(getProxy()->getWidget(), 10))));
    painter->setFont(font);
    const QFontMetrics fontMetrics(font);

    const QPointF moveOffset = (m_mode == Mode::Move && m_dragged) ? m_currentPoint - m_startPoint : QPointF();

    for (const FormDesignerController::WidgetInfo& info : m_controller->getWidgets(pageIndex))
    {
        const bool selected = m_controller->isSelected(info.widget);
        QRectF rect = info.rect;
        if (selected && m_mode == Mode::Resize && info.widget == m_resizedWidget && m_dragged)
        {
            rect = getResizedRect();
        }
        else if (selected)
        {
            rect.translate(moveOffset);
        }

        const QRectF deviceRect = pagePointToDevicePointMatrix.mapRect(rect).normalized();
        QColor fill = selected ? selectedColor : fieldColor;
        fill.setAlpha(selected ? 45 : 28);
        painter->fillRect(deviceRect, fill);

        QPen pen(selected ? selectedColor : fieldColor);
        pen.setWidthF(selected ? 2.0 : 1.0);
        pen.setStyle(selected ? Qt::SolidLine : Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(deviceRect);

        // Name of the field
        if (deviceRect.width() > 24 && deviceRect.height() > fontMetrics.height() * 0.8)
        {
            const QString text = fontMetrics.elidedText(info.name, Qt::ElideRight, int(deviceRect.width()) - 4);
            painter->setPen(selected ? selectedColor.darker(130) : fieldColor.darker(130));
            painter->drawText(deviceRect.adjusted(3, 1, -2, -1), Qt::AlignLeft | Qt::AlignTop | Qt::TextSingleLine, text);
        }

        // Handles of a single selected widget
        if (selected && m_controller->getSelection().size() == 1)
        {
            const qreal handleSize = pdf::PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 6);
            painter->setPen(QPen(selectedColor, 1.0));
            painter->setBrush(Qt::white);
            for (const QPointF& handle : getHandles(deviceRect))
            {
                painter->drawRect(QRectF(handle.x() - handleSize * 0.5, handle.y() - handleSize * 0.5, handleSize, handleSize));
            }
        }
    }

    // Rectangle of the field being created, or of the rubber band selection
    if ((m_mode == Mode::Create || m_mode == Mode::RubberBand) && m_dragged && pageIndex == m_pageIndex)
    {
        const QRectF deviceRect = pagePointToDevicePointMatrix.mapRect(QRectF(m_startPoint, m_currentPoint).normalized()).normalized();
        QPen pen(m_mode == Mode::Create ? selectedColor : fieldColor);
        pen.setStyle(m_mode == Mode::Create ? Qt::SolidLine : Qt::DotLine);
        painter->setPen(pen);
        QColor fill = pen.color();
        fill.setAlpha(30);
        painter->setBrush(fill);
        painter->drawRect(deviceRect);
    }
}

void FormDesignerTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event->key() == Qt::Key_Escape && m_mode != Mode::None)
    {
        event->accept();
        return;
    }

    if (m_controller->getSelection().empty())
    {
        if (event == QKeySequence::SelectAll)
        {
            event->accept();
        }
        return;
    }

    switch (event->key())
    {
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Escape:
        case Qt::Key_Return:
        case Qt::Key_Enter:
            event->accept();
            return;

        default:
            break;
    }

    if (event == QKeySequence::SelectAll || (event->key() == Qt::Key_D && event->modifiers().testFlag(Qt::ControlModifier)))
    {
        event->accept();
    }
}

void FormDesignerTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);
    event->ignore();

    if (event->key() == Qt::Key_Escape)
    {
        if (m_mode != Mode::None)
        {
            m_mode = Mode::None;
            Q_EMIT getProxy()->repaintNeeded();
            event->accept();
        }
        else if (!m_controller->getSelection().empty())
        {
            m_controller->clearSelection();
            event->accept();
        }
        else if (m_createType && m_selectTool)
        {
            m_toolManager->setActiveTool(m_selectTool);
            event->accept();
        }
        return;
    }

    if (event == QKeySequence::SelectAll)
    {
        const std::vector<pdf::PDFInteger> pages = getProxy()->getWidget()->getDrawWidget()->getCurrentPages();
        if (!pages.empty())
        {
            m_controller->selectAll(pages.front());
        }
        event->accept();
        return;
    }

    if (m_controller->getSelection().empty())
    {
        return;
    }

    const qreal step = event->modifiers().testFlag(Qt::ShiftModifier) ? 10.0 : 1.0;
    switch (event->key())
    {
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            m_controller->deleteSelection();
            event->accept();
            return;

        case Qt::Key_Return:
        case Qt::Key_Enter:
            Q_EMIT m_controller->propertiesRequested(m_controller->getSelection().front());
            event->accept();
            return;

        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        {
            // Arrow keys move the fields in the direction on the screen
            std::optional<FormDesignerController::WidgetInfo> info = m_controller->getWidget(m_controller->getSelection().front());
            const pdf::PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
            const pdf::PDFWidgetSnapshot::SnapshotItem* item = info ? snapshot.getPageSnapshot(info->pageIndex) : nullptr;
            QPointF deviceDirection;
            switch (event->key())
            {
                case Qt::Key_Left:
                    deviceDirection = QPointF(-1, 0);
                    break;
                case Qt::Key_Right:
                    deviceDirection = QPointF(1, 0);
                    break;
                case Qt::Key_Up:
                    deviceDirection = QPointF(0, -1);
                    break;
                default:
                    deviceDirection = QPointF(0, 1);
                    break;
            }

            QPointF pageDirection(deviceDirection.x(), -deviceDirection.y());
            if (item)
            {
                const QTransform inverted = item->pageToDeviceMatrix.inverted();
                pageDirection = inverted.map(deviceDirection) - inverted.map(QPointF(0, 0));
                const qreal length = std::hypot(pageDirection.x(), pageDirection.y());
                if (length > 0.0)
                {
                    pageDirection /= length;
                }
            }

            m_controller->moveSelection(pageDirection * step);
            event->accept();
            return;
        }

        default:
            break;
    }

    if (event->key() == Qt::Key_D && event->modifiers().testFlag(Qt::ControlModifier))
    {
        m_controller->duplicateSelection(QPointF(10.0, -10.0));
        event->accept();
    }
}

void FormDesignerTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (!m_controller->getDocument())
    {
        return;
    }

    const QPoint devicePoint = event->position().toPoint();
    QPointF pagePoint;
    const pdf::PDFInteger pageIndex = getProxy()->getPageUnderPoint(devicePoint, &pagePoint);

    if (event->button() == Qt::RightButton)
    {
        if (pageIndex >= 0)
        {
            std::optional<FormDesignerController::WidgetInfo> info = hitTestWidget(pageIndex, pagePoint);
            if (info && !m_controller->isSelected(info->widget))
            {
                m_controller->setSelection({ info->widget });
            }
        }
        if (!m_controller->getSelection().empty())
        {
            Q_EMIT m_controller->contextMenuRequested(event->globalPosition().toPoint());
        }
        event->accept();
        return;
    }

    if (event->button() != Qt::LeftButton)
    {
        return;
    }

    event->accept();
    m_dragged = false;
    m_startDevicePoint = devicePoint;

    // Handles of the selected widget
    pdf::PDFObjectReference handleWidget;
    const int handle = hitTestHandle(devicePoint, &handleWidget);
    if (handle >= 0)
    {
        std::optional<FormDesignerController::WidgetInfo> info = m_controller->getWidget(handleWidget);
        m_mode = Mode::Resize;
        m_handle = handle;
        m_resizedWidget = handleWidget;
        m_resizedRect = info->rect;
        m_pageIndex = info->pageIndex;
        m_startPoint = mapToPage(m_pageIndex, devicePoint);
        m_currentPoint = m_startPoint;
        return;
    }

    if (pageIndex < 0)
    {
        m_mode = Mode::None;
        m_controller->clearSelection();
        return;
    }

    m_pageIndex = pageIndex;
    m_startPoint = pagePoint;
    m_currentPoint = pagePoint;

    const bool toggle = event->modifiers().testFlag(Qt::ControlModifier) || (event->modifiers().testFlag(Qt::ShiftModifier) && !m_createType);
    if (std::optional<FormDesignerController::WidgetInfo> info = hitTestWidget(pageIndex, pagePoint))
    {
        if (toggle)
        {
            m_controller->toggleSelection(info->widget);
            m_mode = Mode::None;
            return;
        }

        if (!m_controller->isSelected(info->widget))
        {
            m_controller->setSelection({ info->widget });
        }
        m_mode = Mode::Move;
        return;
    }

    // The creation keeps the selection until the field is created (a new radio
    // button joins the group of the selected radio button)
    if (!toggle && !m_createType)
    {
        m_controller->clearSelection();
    }
    m_mode = m_createType ? Mode::Create : Mode::RubberBand;
}

void FormDesignerTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    QPointF pagePoint;
    const pdf::PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->position().toPoint(), &pagePoint);
    if (pageIndex >= 0)
    {
        if (std::optional<FormDesignerController::WidgetInfo> info = hitTestWidget(pageIndex, pagePoint))
        {
            m_mode = Mode::None;
            m_controller->setSelection({ info->widget });
            Q_EMIT m_controller->propertiesRequested(info->widget);
            event->accept();
        }
    }
}

void FormDesignerTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    const QPoint devicePoint = event->position().toPoint();

    if (m_mode == Mode::None)
    {
        // Cursor shows, what can be done at the point
        pdf::PDFObjectReference handleWidget;
        const int handle = hitTestHandle(devicePoint, &handleWidget);
        if (handle >= 0)
        {
            static constexpr Qt::CursorShape shapes[HANDLE_COUNT] = { Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
                                                                     Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor };
            setCursor(QCursor(shapes[handle]));
        }
        else
        {
            QPointF pagePoint;
            const pdf::PDFInteger pageIndex = getProxy()->getPageUnderPoint(devicePoint, &pagePoint);
            if (pageIndex >= 0 && hitTestWidget(pageIndex, pagePoint))
            {
                setCursor(QCursor(Qt::SizeAllCursor));
            }
            else
            {
                setCursor(m_createType ? QCursor(Qt::CrossCursor) : QCursor(Qt::ArrowCursor));
            }
        }
        return;
    }

    event->accept();
    m_currentPoint = mapToPage(m_pageIndex, devicePoint);
    if (!m_dragged && (devicePoint - m_startDevicePoint).manhattanLength() >= QApplication::startDragDistance())
    {
        m_dragged = true;
    }

    if (m_dragged)
    {
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void FormDesignerTool::finishCreation(QMouseEvent* event)
{
    pdf::PDFFormFieldDesign design = m_controller->getDefaultDesign(*m_createType);
    design.pageIndex = m_pageIndex;

    if (m_dragged)
    {
        design.rect = QRectF(m_startPoint, m_currentPoint).normalized();
        if (design.rect.width() < 4.0 || design.rect.height() < 4.0)
        {
            return;
        }
    }
    else
    {
        // Click creates the field of the default size, the top left corner (on the screen) at the point
        const QSizeF size = FormDesignerController::getDefaultSize(*m_createType);
        const pdf::PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
        const pdf::PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(m_pageIndex);
        QRectF rect(m_startPoint.x(), m_startPoint.y() - size.height(), size.width(), size.height());
        if (item)
        {
            // Rotated page - the size is applied in the direction of the screen
            const QTransform& matrix = item->pageToDeviceMatrix;
            const QPointF deviceStart = matrix.map(m_startPoint);
            const qreal scale = std::hypot(matrix.m11(), matrix.m12());
            const QRectF deviceRect(deviceStart, QSizeF(size.width() * scale, size.height() * scale));
            rect = matrix.inverted().mapRect(deviceRect).normalized();
        }
        design.rect = rect;
    }

    const QString prefix = pdf::PDFFormFieldDesign::getDefaultNamePrefix(*m_createType);
    design.name = pdf::PDFFormDesigner::getUniqueName(&m_controller->getDocument()->getStorage(), prefix);
    if (design.type == pdf::PDFFormFieldDesign::Type::RadioButton)
    {
        // A new radio button joins the group of the selected radio button
        design.exportValue = QStringLiteral("Choice1");
        const pdf::PDFObjectStorage* storage = &m_controller->getDocument()->getStorage();
        for (pdf::PDFObjectReference selected : m_controller->getSelection())
        {
            std::optional<FormDesignerController::WidgetInfo> info = m_controller->getWidget(selected);
            if (info && info->type == pdf::PDFFormFieldDesign::Type::RadioButton)
            {
                design.name = pdf::PDFFormDesigner::getFieldName(storage, selected);
                const QStringList exportValues = pdf::PDFFormDesigner::getRadioGroupExportValues(storage, design.name);
                int index = 1;
                while (exportValues.contains(QString("Choice%1").arg(index)))
                {
                    ++index;
                }
                design.exportValue = QString("Choice%1").arg(index);
                break;
            }
        }
    }

    const bool keepTool = event->modifiers().testFlag(Qt::ShiftModifier);
    const pdf::PDFObjectReference widget = m_controller->createField(design);
    if (!widget.isValid())
    {
        return;
    }

    if (!keepTool && m_selectTool)
    {
        m_toolManager->setActiveTool(m_selectTool);
    }

    if (!keepTool && m_controller->isOpenPropertiesAfterCreation())
    {
        Q_EMIT m_controller->propertiesRequested(widget);
    }
}

void FormDesignerTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() != Qt::LeftButton || m_mode == Mode::None)
    {
        return;
    }

    event->accept();
    m_currentPoint = mapToPage(m_pageIndex, event->position().toPoint());
    const Mode mode = m_mode;
    m_mode = Mode::None;

    switch (mode)
    {
        case Mode::Create:
            finishCreation(event);
            break;

        case Mode::Move:
            if (m_dragged)
            {
                m_controller->moveSelection(m_currentPoint - m_startPoint);
            }
            break;

        case Mode::Resize:
            if (m_dragged)
            {
                m_controller->setWidgetRectangle(m_resizedWidget, getResizedRect());
            }
            break;

        case Mode::RubberBand:
        {
            if (m_dragged)
            {
                const QRectF rect = QRectF(m_startPoint, m_currentPoint).normalized();
                std::vector<pdf::PDFObjectReference> selection = m_controller->getSelection();
                for (const FormDesignerController::WidgetInfo& info : m_controller->getWidgets(m_pageIndex))
                {
                    if (rect.intersects(info.rect) && !m_controller->isSelected(info.widget))
                    {
                        selection.push_back(info.widget);
                    }
                }
                m_controller->setSelection(std::move(selection));
            }
            break;
        }

        default:
            break;
    }

    m_dragged = false;
    Q_EMIT getProxy()->repaintNeeded();
}

}   // namespace pdfplugin
