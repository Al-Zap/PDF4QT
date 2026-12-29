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


#include "pdfmodifytool.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfwidgetannotation.h"
#include "pdfwidgetutils.h"
#include "pdfdocument.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QLocale>
#include <QtMath>

#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

PDFModifyTool::PDFModifyTool(PDFDrawWidgetProxy* proxy, Operation operation, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_operation(operation),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(true);
    m_pickTool->setSnapToPageGeometry(true);
    m_pickTool->setDraftingAidsEnabled(true);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFModifyTool::onPointPicked);
}

QString PDFModifyTool::getOperationName() const
{
    switch (m_operation)
    {
        case Operation::Move:
            return tr("Move");

        case Operation::Copy:
            return tr("Copy");

        case Operation::Rotate:
            return tr("Rotate");

        case Operation::Mirror:
            return tr("Mirror");

        case Operation::Scale:
            return tr("Scale");
    }

    return QString();
}

QString PDFModifyTool::getTypedText() const
{
    if (isLengthEntryUsed())
    {
        return m_lengthEntry.isEmpty() ? QString() : m_lengthEntry.getText();
    }

    return m_valueText;
}

QTransform PDFModifyTool::createTranslation(const QPointF& basePoint, const QPointF& targetPoint)
{
    return QTransform::fromTranslate(targetPoint.x() - basePoint.x(), targetPoint.y() - basePoint.y());
}

QTransform PDFModifyTool::createRotation(const QPointF& basePoint, PDFReal angleDegrees)
{
    // Jakub Melka: the page space has the y axis going up, where QTransform::rotate
    // rotates counterclockwise. The rotation of the page on the screen does not change
    // the direction of a rotation, so the angle is the same, as the user sees it.
    QTransform transform;
    transform.translate(basePoint.x(), basePoint.y());
    transform.rotate(angleDegrees);
    transform.translate(-basePoint.x(), -basePoint.y());
    return transform;
}

QTransform PDFModifyTool::createMirror(const QPointF& firstPoint, const QPointF& secondPoint)
{
    const QPointF vector = secondPoint - firstPoint;
    const PDFReal length = std::hypot(vector.x(), vector.y());
    if (qFuzzyIsNull(length))
    {
        return QTransform();
    }

    // Reflection R = 2 * d * d^T - I by the line of the direction d through the first point
    const PDFReal dx = vector.x() / length;
    const PDFReal dy = vector.y() / length;
    const PDFReal m11 = 2.0 * dx * dx - 1.0;
    const PDFReal m12 = 2.0 * dx * dy;
    const PDFReal m22 = 2.0 * dy * dy - 1.0;

    const PDFReal tx = firstPoint.x() - (m11 * firstPoint.x() + m12 * firstPoint.y());
    const PDFReal ty = firstPoint.y() - (m12 * firstPoint.x() + m22 * firstPoint.y());
    return QTransform(m11, m12, m12, m22, tx, ty);
}

QTransform PDFModifyTool::createScaling(const QPointF& basePoint, PDFReal factor)
{
    QTransform transform;
    transform.translate(basePoint.x(), basePoint.y());
    transform.scale(factor, factor);
    transform.translate(-basePoint.x(), -basePoint.y());
    return transform;
}

PDFReal PDFModifyTool::getScreenAngle(const QPointF& basePoint, const QPointF& point, PageRotation rotation)
{
    const QPointF screenVector = PDFLengthEntry::mapPageToScreen(point - basePoint, rotation);
    if (qFuzzyIsNull(screenVector.x()) && qFuzzyIsNull(screenVector.y()))
    {
        return 0.0;
    }

    return qRadiansToDegrees(std::atan2(-screenVector.y(), screenVector.x()));
}

PDFWidgetAnnotationManager* PDFModifyTool::getAnnotationManager() const
{
    return getProxy()->getAnnotationManager();
}

PageRotation PDFModifyTool::getScreenRotation() const
{
    const PDFDocument* document = getDocument();
    if (document && m_pageIndex >= 0 && m_pageIndex < PDFInteger(document->getCatalog()->getPageCount()))
    {
        return getPageRotationCombined(document->getCatalog()->getPage(m_pageIndex)->getPageRotation(), getProxy()->getPageRotation());
    }

    return getProxy()->getPageRotation();
}

bool PDFModifyTool::isLengthEntryUsed() const
{
    return m_stage == Stage::TargetPoint && (m_operation == Operation::Move || m_operation == Operation::Copy);
}

bool PDFModifyTool::isValueEntryUsed() const
{
    switch (m_operation)
    {
        case Operation::Rotate:
            return m_stage == Stage::TargetPoint;

        case Operation::Scale:
            return m_stage == Stage::ReferencePoint || m_stage == Stage::TargetPoint;

        default:
            break;
    }

    return false;
}

bool PDFModifyTool::isValueKey(const QKeyEvent* event) const
{
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
    {
        return false;
    }

    const QString text = event->text();
    if (text.size() != 1)
    {
        return false;
    }

    const QChar character = text.front();
    if (character.isDigit() || character == '.' || character == ',')
    {
        return true;
    }

    // Only an angle can be negative, and a factor can be typed as a ratio (1/2)
    if (m_operation == Operation::Rotate)
    {
        return character == '-' && m_valueText.isEmpty();
    }

    return character == '/' && !m_valueText.isEmpty() && !m_valueText.contains('/');
}

std::optional<PDFReal> PDFModifyTool::getTypedValue() const
{
    QString text = m_valueText.trimmed();
    text.replace(',', '.');
    if (text.isEmpty())
    {
        return std::nullopt;
    }

    bool ok = false;
    PDFReal value = 0.0;

    const QStringList parts = text.split('/');
    if (parts.size() == 2)
    {
        bool ok1 = false;
        bool ok2 = false;
        const PDFReal numerator = QLocale::c().toDouble(parts[0], &ok1);
        const PDFReal denominator = QLocale::c().toDouble(parts[1], &ok2);
        ok = ok1 && ok2 && denominator > 0.0;
        value = ok ? numerator / denominator : 0.0;
    }
    else
    {
        value = QLocale::c().toDouble(text, &ok);
    }

    if (!ok || !std::isfinite(value))
    {
        return std::nullopt;
    }

    if (m_operation == Operation::Scale && (value <= 0.0 || value > 1000.0))
    {
        return std::nullopt;
    }

    return value;
}

std::optional<QPointF> PDFModifyTool::getTypedTargetPoint() const
{
    if (!isLengthEntryUsed() || m_lengthEntry.isEmpty() || !m_lengthEntry.isValid(m_pageIndex, m_basePoint))
    {
        return std::nullopt;
    }

    // The distance is typed, the direction is the direction of the cursor (or the typed angle)
    QPointF cursorPoint;
    if (!m_pickTool->getCursorPagePoint(m_pageIndex, cursorPoint))
    {
        cursorPoint = m_basePoint + PDFLengthEntry::mapScreenToPage(QPointF(1.0, 0.0), getScreenRotation());
    }

    return m_lengthEntry.getNextPoint(m_pageIndex, m_basePoint, cursorPoint, getScreenRotation(), false);
}

std::optional<QTransform> PDFModifyTool::getTransform(const QPointF& pagePoint) const
{
    const QPointF vector = pagePoint - m_basePoint;
    const PDFReal distance = std::hypot(vector.x(), vector.y());

    switch (m_operation)
    {
        case Operation::Move:
        case Operation::Copy:
            return createTranslation(m_basePoint, pagePoint);

        case Operation::Rotate:
        {
            if (qFuzzyIsNull(distance))
            {
                return std::nullopt;
            }

            return createRotation(m_basePoint, getScreenAngle(m_basePoint, pagePoint, getScreenRotation()));
        }

        case Operation::Mirror:
        {
            if (qFuzzyIsNull(distance))
            {
                return std::nullopt;
            }

            return createMirror(m_basePoint, pagePoint);
        }

        case Operation::Scale:
        {
            const QPointF referenceVector = m_referencePoint - m_basePoint;
            const PDFReal referenceDistance = std::hypot(referenceVector.x(), referenceVector.y());
            if (m_stage != Stage::TargetPoint || qFuzzyIsNull(referenceDistance) || qFuzzyIsNull(distance))
            {
                return std::nullopt;
            }

            return createScaling(m_basePoint, distance / referenceDistance);
        }
    }

    return std::nullopt;
}

std::optional<QTransform> PDFModifyTool::getPreviewTransform() const
{
    if (m_stage != Stage::TargetPoint && m_stage != Stage::ReferencePoint)
    {
        return std::nullopt;
    }

    if (isLengthEntryUsed() && !m_lengthEntry.isEmpty())
    {
        if (const std::optional<QPointF> targetPoint = getTypedTargetPoint())
        {
            return createTranslation(m_basePoint, *targetPoint);
        }

        return std::nullopt;
    }

    if (isValueEntryUsed() && !m_valueText.isEmpty())
    {
        if (const std::optional<PDFReal> value = getTypedValue())
        {
            return m_operation == Operation::Rotate ? createRotation(m_basePoint, *value) : createScaling(m_basePoint, *value);
        }

        return std::nullopt;
    }

    if (m_stage != Stage::TargetPoint)
    {
        return std::nullopt;
    }

    PDFInteger pageIndex = -1;
    QPointF pagePoint;
    if (!m_pickTool->getSnappedPagePoint(pageIndex, pagePoint) || pageIndex != m_pageIndex)
    {
        return std::nullopt;
    }

    return getTransform(pagePoint);
}

QString PDFModifyTool::getCursorLabel() const
{
    if (isLengthEntryUsed() && !m_lengthEntry.isEmpty())
    {
        return m_lengthEntry.getText();
    }

    if (isValueEntryUsed() && !m_valueText.isEmpty())
    {
        return m_operation == Operation::Rotate ? tr("Angle: %1_").arg(m_valueText) : tr("Factor: %1_").arg(m_valueText);
    }

    if (m_stage != Stage::TargetPoint)
    {
        return QString();
    }

    PDFInteger pageIndex = -1;
    QPointF pagePoint;
    if (!m_pickTool->getSnappedPagePoint(pageIndex, pagePoint) || pageIndex != m_pageIndex)
    {
        return QString();
    }

    const QLocale locale;
    switch (m_operation)
    {
        case Operation::Rotate:
            return tr("Angle: %1°").arg(locale.toString(getScreenAngle(m_basePoint, pagePoint, getScreenRotation()), 'f', 1));

        case Operation::Scale:
        {
            const QPointF vector = pagePoint - m_basePoint;
            const QPointF referenceVector = m_referencePoint - m_basePoint;
            const PDFReal referenceDistance = std::hypot(referenceVector.x(), referenceVector.y());
            if (referenceDistance > 0.0)
            {
                return tr("Factor: %1").arg(locale.toString(std::hypot(vector.x(), vector.y()) / referenceDistance, 'f', 3));
            }
            break;
        }

        default:
            break;
    }

    return QString();
}

void PDFModifyTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    Q_UNUSED(rect);

    if (!isActive() || m_pageIndex == -1 || (m_stage != Stage::TargetPoint && m_stage != Stage::ReferencePoint))
    {
        return;
    }

    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(m_pageIndex);
    if (!snapshotItem)
    {
        return;
    }

    const QTransform& pageToDevice = snapshotItem->pageToDeviceMatrix;
    const std::optional<QTransform> transform = getPreviewTransform();

    // Markups, as they will look like
    if (transform)
    {
        if (PDFWidgetAnnotationManager* annotationManager = getAnnotationManager())
        {
            annotationManager->drawSelectionPreview(painter, m_pageIndex, pageToDevice, *transform);
        }
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPen pen(QColor(0, 120, 215), 1.0);
    pen.setCosmetic(true);
    pen.setStyle(Qt::DashLine);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);

    // Rubber line from the base point to the cursor (to the typed point)
    const QPointF deviceBasePoint = pageToDevice.map(m_basePoint);
    QPointF deviceTargetPoint = m_pickTool->getSnappedPoint();
    if (const std::optional<QPointF> typedTargetPoint = getTypedTargetPoint())
    {
        deviceTargetPoint = pageToDevice.map(*typedTargetPoint);
    }

    painter->drawLine(deviceBasePoint, deviceTargetPoint);

    if (m_operation == Operation::Scale && m_stage == Stage::TargetPoint)
    {
        // Reference length of the scale
        QPen referencePen(QColor(0, 150, 60), 1.0);
        referencePen.setCosmetic(true);
        painter->setPen(referencePen);
        painter->drawLine(deviceBasePoint, pageToDevice.map(m_referencePoint));
    }

    // Base point
    const qreal radius = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 3);
    painter->setPen(QPen(QColor(0, 120, 215), 1.5));
    painter->drawLine(deviceBasePoint - QPointF(radius * 2, 0), deviceBasePoint + QPointF(radius * 2, 0));
    painter->drawLine(deviceBasePoint - QPointF(0, radius * 2), deviceBasePoint + QPointF(0, radius * 2));

    // Typed value, angle or factor next to the cursor
    const QString label = getCursorLabel();
    if (!label.isEmpty())
    {
        const QPointF textPosition = m_pickTool->getSnappedPoint() + QPointF(18.0, 28.0);
        const QRectF textRectangle = QRectF(painter->fontMetrics().boundingRect(label)).adjusted(-4.0, -2.0, 4.0, 2.0).translated(textPosition);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(255, 255, 255, 230));
        painter->drawRoundedRect(textRectangle, 3.0, 3.0);
        painter->setPen(QColor(Qt::black));
        painter->drawText(textRectangle, Qt::AlignCenter, label);
    }

    painter->restore();
}

void PDFModifyTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive)
    {
        return;
    }

    // Enter and Space belong to the command (Space is Enter, as in the CAD programs)
    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            event->accept();
            return;

        case Qt::Key_Space:
            if (!isLengthEntryUsed() || m_lengthEntry.isEmpty())
            {
                event->accept();
                return;
            }
            break;

        default:
            break;
    }

    if (isLengthEntryUsed() && m_lengthEntry.isKeyUsed(event))
    {
        event->accept();
        return;
    }

    if (isValueEntryUsed() && (isValueKey(event) || (event->key() == Qt::Key_Backspace && !m_valueText.isEmpty())))
    {
        event->accept();
        return;
    }
}

void PDFModifyTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (m_stage == Stage::Inactive)
    {
        return;
    }

    const bool isEnter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    const bool isSpace = event->key() == Qt::Key_Space && (!isLengthEntryUsed() || m_lengthEntry.isEmpty());

    if (m_stage == Stage::SelectMarkups)
    {
        if (isEnter || isSpace)
        {
            confirmSelection();
            event->accept();
        }
        return;
    }

    if (isLengthEntryUsed() && m_lengthEntry.isKeyUsed(event))
    {
        if (m_lengthEntry.keyPressEvent(event) == PDFLengthEntry::KeyResult::Commit)
        {
            commitTypedText();
        }

        Q_EMIT getProxy()->repaintNeeded();
        return;
    }

    if (isValueEntryUsed())
    {
        if (event->key() == Qt::Key_Backspace && !m_valueText.isEmpty())
        {
            m_valueText.chop(1);
            event->accept();
            Q_EMIT getProxy()->repaintNeeded();
            return;
        }

        if (isValueKey(event))
        {
            m_valueText += event->text();
            event->accept();
            Q_EMIT getProxy()->repaintNeeded();
            return;
        }
    }

    if (isEnter || isSpace)
    {
        event->accept();

        if (isValueEntryUsed() && !m_valueText.isEmpty())
        {
            commitTypedText();
        }
        else if (m_operation == Operation::Copy && m_stage == Stage::TargetPoint)
        {
            // Enter without a typed distance ends the copying
            finishLater();
        }

        return;
    }
}

void PDFModifyTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    if (m_stage == Stage::SelectMarkups)
    {
        // The markups are selected by the annotation manager. The right button
        // confirms the selection, as Enter does.
        if (event->button() == Qt::RightButton)
        {
            confirmSelection();
            event->accept();
        }
        return;
    }

    if (event->button() == Qt::RightButton)
    {
        // The right button is Enter
        event->accept();

        if ((isLengthEntryUsed() && !m_lengthEntry.isEmpty()) || (isValueEntryUsed() && !m_valueText.isEmpty()))
        {
            commitTypedText();
        }
        else if (m_operation == Operation::Copy && m_stage == Stage::TargetPoint)
        {
            finishLater();
        }
        return;
    }

    BaseClass::mousePressEvent(widget, event);
}

void PDFModifyTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    if (m_stage == Stage::SelectMarkups)
    {
        return;
    }

    BaseClass::mouseDoubleClickEvent(widget, event);
}

void PDFModifyTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    if (m_stage == Stage::SelectMarkups)
    {
        return;
    }

    if (event->button() == Qt::RightButton)
    {
        event->accept();
        return;
    }

    BaseClass::mouseReleaseEvent(widget, event);
}

void PDFModifyTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    if (m_stage == Stage::SelectMarkups)
    {
        return;
    }

    BaseClass::mouseMoveEvent(widget, event);
}

bool PDFModifyTool::cancelPendingInput()
{
    // Escape clears the typed text first, then it returns to the base point
    if (!m_lengthEntry.isEmpty() || !m_valueText.isEmpty())
    {
        m_lengthEntry.clear();
        m_valueText.clear();
        Q_EMIT getProxy()->repaintNeeded();
        return true;
    }

    if (m_operation == Operation::Copy && m_copyCount > 0)
    {
        // The copies are done, Escape ends the command
        return false;
    }

    if (m_stage == Stage::TargetPoint || m_stage == Stage::ReferencePoint)
    {
        setStage(Stage::BasePoint);
        return true;
    }

    return false;
}

void PDFModifyTool::setActiveImpl(bool active)
{
    if (active)
    {
        m_copyCount = 0;
        m_lengthEntry.clear();
        m_valueText.clear();

        PDFWidgetAnnotationManager* annotationManager = getAnnotationManager();
        const bool hasSelection = annotationManager && !annotationManager->getTransformableSelectionPages().empty();
        setStage(hasSelection ? Stage::BasePoint : Stage::SelectMarkups);
    }
    else
    {
        setStage(Stage::Inactive);
    }

    BaseClass::setActiveImpl(active);
}

void PDFModifyTool::setStage(Stage stage)
{
    m_stage = stage;

    // The markups are selected by the annotation manager, with a rubber band
    // dragged without a modifier key
    PDFWidgetAnnotationManager* annotationManager = getAnnotationManager();
    const bool isSelectionMode = stage == Stage::SelectMarkups;
    if (annotationManager && m_isSelectionModeSet != isSelectionMode)
    {
        annotationManager->setSelectionModeEnabled(isSelectionMode);
        m_isSelectionModeSet = isSelectionMode;
    }

    const bool isPickToolUsed = stage == Stage::BasePoint || stage == Stage::ReferencePoint || stage == Stage::TargetPoint;
    if (isPickToolUsed && !m_isPickToolUsed)
    {
        addTool(m_pickTool);
        m_isPickToolUsed = true;
    }
    else if (!isPickToolUsed && m_isPickToolUsed)
    {
        removeTool();
        m_isPickToolUsed = false;
    }

    if (stage == Stage::BasePoint || stage == Stage::Inactive || stage == Stage::SelectMarkups)
    {
        m_pageIndex = -1;
        m_basePoint = QPointF();
        m_referencePoint = QPointF();
        m_lengthEntry.clear();
        m_valueText.clear();

        if (m_isPickToolUsed)
        {
            m_pickTool->resetTool();
        }
    }

    // A direction of a move by a typed distance can be typed too, other typed values are single numbers
    m_lengthEntry.setAngleEnabled(true);

    showStageHelp();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFModifyTool::showStageHelp()
{
    QString text;

    switch (m_stage)
    {
        case Stage::Inactive:
            return;

        case Stage::SelectMarkups:
            text = tr("%1: select the markups - click them, or drag a window to the right (markups inside) or to the left (markups touched) - then press Enter. Esc cancels.").arg(getOperationName());
            break;

        case Stage::BasePoint:
        {
            switch (m_operation)
            {
                case Operation::Rotate:
                    text = tr("Rotate: click the center of the rotation. Esc cancels.");
                    break;

                case Operation::Mirror:
                    text = tr("Mirror: click the first point of the mirror line. Esc cancels.");
                    break;

                default:
                    text = tr("%1: click the base point. Esc cancels.").arg(getOperationName());
                    break;
            }
            break;
        }

        case Stage::ReferencePoint:
            text = tr("Scale: type the factor (2, 0.5, 1/4) and press Enter, or click a reference point to scale by two lengths.");
            break;

        case Stage::TargetPoint:
        {
            switch (m_operation)
            {
                case Operation::Move:
                    text = tr("Move: click the second point, or type a distance (120', Tab for the angle) and press Enter. F8 locks the direction.");
                    break;

                case Operation::Copy:
                    text = tr("Copy: click the place of each copy, or type a distance and press Enter. Enter or Esc ends.");
                    break;

                case Operation::Rotate:
                    text = tr("Rotate: click the direction, or type the angle in degrees (counterclockwise) and press Enter.");
                    break;

                case Operation::Mirror:
                    text = tr("Mirror: click the second point of the mirror line - a mirrored copy is made, Ctrl + click mirrors the markups themselves.");
                    break;

                case Operation::Scale:
                    text = tr("Scale: click the point of the new length, or type the factor and press Enter.");
                    break;
            }
            break;
        }
    }

    Q_EMIT messageDisplayRequest(text, 20000);
}

void PDFModifyTool::confirmSelection()
{
    PDFWidgetAnnotationManager* annotationManager = getAnnotationManager();
    if (!annotationManager || annotationManager->getTransformableSelectionPages().empty())
    {
        Q_EMIT messageDisplayRequest(tr("%1: nothing is selected yet. Click a markup, or drag a window over the markups. Esc cancels.").arg(getOperationName()), 8000);
        return;
    }

    setStage(Stage::BasePoint);
}

void PDFModifyTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    if ((isLengthEntryUsed() && !m_lengthEntry.isEmpty()) || (isValueEntryUsed() && !m_valueText.isEmpty()))
    {
        // A click with a typed value confirms the value, as Enter does - the markups
        // go to the place, where the preview shows them, not to the clicked point
        QMetaObject::invokeMethod(this, [this]()
        {
            if (m_stage == Stage::TargetPoint || m_stage == Stage::ReferencePoint)
            {
                m_pickTool->removeLastPickedPoint();
                commitTypedText();
            }
        }, Qt::QueuedConnection);
        return;
    }

    switch (m_stage)
    {
        case Stage::BasePoint:
        {
            PDFWidgetAnnotationManager* annotationManager = getAnnotationManager();
            if (!annotationManager || !annotationManager->getTransformableSelectionRectangle(pageIndex).isValid())
            {
                Q_EMIT messageDisplayRequest(tr("%1: click the base point on the sheet with the selected markups.").arg(getOperationName()), 8000);
                QMetaObject::invokeMethod(this, [this]()
                {
                    if (m_stage == Stage::BasePoint)
                    {
                        m_pickTool->resetTool();
                    }
                }, Qt::QueuedConnection);
                return;
            }

            m_pageIndex = pageIndex;
            m_basePoint = pagePoint;
            setStage(m_operation == Operation::Scale ? Stage::ReferencePoint : Stage::TargetPoint);
            break;
        }

        case Stage::ReferencePoint:
        {
            const QPointF vector = pagePoint - m_basePoint;
            if (qFuzzyIsNull(std::hypot(vector.x(), vector.y())))
            {
                m_pickTool->removeLastPickedPoint();
                return;
            }

            m_referencePoint = pagePoint;
            m_valueText.clear();
            setStage(Stage::TargetPoint);
            break;
        }

        case Stage::TargetPoint:
        {
            const std::optional<QTransform> transform = getTransform(pagePoint);
            if (!transform)
            {
                // The point is the base point - it is not a direction, nor a length
                QMetaObject::invokeMethod(this, [this]()
                {
                    if (m_stage == Stage::TargetPoint && m_pickTool->getPickedPoints().size() > (m_operation == Operation::Scale ? 2u : 1u))
                    {
                        m_pickTool->removeLastPickedPoint();
                    }
                }, Qt::QueuedConnection);
                return;
            }

            const bool isCopy = m_operation == Operation::Copy ||
                                (m_operation == Operation::Mirror && !m_pickTool->getLastPickModifiers().testFlag(Qt::ControlModifier));

            // The pick tool is still processing the click
            const QTransform appliedTransform = *transform;
            QMetaObject::invokeMethod(this, [this, appliedTransform, isCopy]() { apply(appliedTransform, isCopy); }, Qt::QueuedConnection);
            break;
        }

        default:
            break;
    }
}

void PDFModifyTool::commitTypedText()
{
    if (isLengthEntryUsed())
    {
        const std::optional<QPointF> targetPoint = getTypedTargetPoint();
        if (!targetPoint)
        {
            Q_EMIT messageDisplayRequest(tr("'%1' is not a distance, or the scale of the sheet is not known.").arg(m_lengthEntry.getLengthText()), 6000);
            return;
        }

        m_lengthEntry.clear();
        apply(createTranslation(m_basePoint, *targetPoint), m_operation == Operation::Copy);
        return;
    }

    if (isValueEntryUsed())
    {
        const std::optional<PDFReal> value = getTypedValue();
        if (!value)
        {
            Q_EMIT messageDisplayRequest(m_operation == Operation::Rotate ? tr("'%1' is not an angle.").arg(m_valueText)
                                                                           : tr("'%1' is not a scale factor.").arg(m_valueText), 6000);
            return;
        }

        m_valueText.clear();
        apply(m_operation == Operation::Rotate ? createRotation(m_basePoint, *value) : createScaling(m_basePoint, *value), false);
    }
}

void PDFModifyTool::apply(const QTransform& transform, bool isCopy)
{
    if (!isActive() || m_pageIndex == -1)
    {
        return;
    }

    PDFWidgetAnnotationManager* annotationManager = getAnnotationManager();
    if (!annotationManager)
    {
        return;
    }

    const PDFInteger pageIndex = m_pageIndex;
    const bool isModified = annotationManager->transformSelection(pageIndex, transform, isCopy);

    if (!isActive())
    {
        // The document was replaced during the modification
        return;
    }

    if (m_operation == Operation::Copy)
    {
        // The next copy is placed from the same base point
        if (isModified)
        {
            ++m_copyCount;
        }

        m_lengthEntry.clear();
        if (m_pickTool->getPickedPoints().size() > 1)
        {
            m_pickTool->removeLastPickedPoint();
        }

        Q_EMIT messageDisplayRequest(tr("Copy: %n copy(ies) made. Click the place of the next copy, Enter or Esc ends.", nullptr, m_copyCount), 20000);
        Q_EMIT getProxy()->repaintNeeded();
        return;
    }

    if (!isModified)
    {
        Q_EMIT messageDisplayRequest(tr("%1: the selected markups can't be changed.").arg(getOperationName()), 6000);
    }

    finishLater();
}

void PDFModifyTool::finishLater()
{
    QMetaObject::invokeMethod(this, [this]() { setActive(false); }, Qt::QueuedConnection);
}

}   // namespace pdf
