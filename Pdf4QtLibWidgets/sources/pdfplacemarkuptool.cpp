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

#include "pdfplacemarkuptool.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentbuilder.h"
#include "pdfsecurityhandler.h"
#include "pdfcatalog.h"

#include <QAction>
#include <QPainter>
#include <QMouseEvent>
#include <QGuiApplication>

#include <cmath>

namespace pdf
{

PDFPlaceMarkupTool::PDFPlaceMarkupTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToAnnotations(false);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFPlaceMarkupTool::onPointPicked);

    updateActions();
}

void PDFPlaceMarkupTool::setMarkup(const QString& name, Creator creator, QImage preview, QSizeF size, bool upright)
{
    m_upright = upright;
    m_name = name;
    m_creator = std::move(creator);
    m_preview = std::move(preview);
    m_size = size;
    m_previewProvider = nullptr;
    m_repeated = false;
    m_previewPageIndex = -1;
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFPlaceMarkupTool::setRepeatedMarkup(const QString& name, Creator creator, PreviewProvider previewProvider)
{
    m_name = name;
    m_creator = std::move(creator);
    m_previewProvider = std::move(previewProvider);
    m_repeated = true;
    m_upright = true; // numbered tags are stamps drawn upright on rotated pages
    m_previewPageIndex = -1;
    m_preview = QImage();
    m_size = QSizeF();
    updatePreview();
}

void PDFPlaceMarkupTool::updatePreview()
{
    if (m_previewProvider)
    {
        // Before the mouse is over a page, the preview of the first page is used
        // (the name of the next markup is displayed in the status bar)
        const PDFInteger pageIndex = qMax(m_pageIndex, PDFInteger(0));
        Preview preview = m_previewProvider(pageIndex);
        m_previewPageIndex = pageIndex;
        m_preview = std::move(preview.image);
        m_size = preview.size;
        if (!preview.name.isEmpty())
        {
            m_name = std::move(preview.name);
        }
    }

    Q_EMIT getProxy()->repaintNeeded();
}

void PDFPlaceMarkupTool::drawPage(QPainter* painter,
                                  PDFInteger pageIndex,
                                  const PDFPrecompiledPage* compiledPage,
                                  PDFTextLayoutGetter& layoutGetter,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  const PDFColorConvertor& convertor,
                                  QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pageIndex || !m_size.isValid())
    {
        return;
    }

    const QPolygonF outline = getPreviewOutline(pagePointToDevicePointMatrix);

    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    painter->setOpacity(0.7);
    if (!m_preview.isNull() && outline.size() == 4)
    {
        // The preview image (y axis down) is mapped onto the outline: top left corner
        // of the image to the first point, top right to the second, bottom left to the fourth
        const QPointF origin = outline[0];
        const QPointF xAxis = (outline[1] - outline[0]) / qMax(m_preview.width(), 1);
        const QPointF yAxis = (outline[3] - outline[0]) / qMax(m_preview.height(), 1);
        painter->setWorldTransform(QTransform(xAxis.x(), xAxis.y(), yAxis.x(), yAxis.y(), origin.x(), origin.y()), true);
        painter->drawImage(QPointF(0, 0), m_preview);
    }
    painter->restore();

    painter->save();
    QPen pen(QColor(0, 120, 215), 1.0, Qt::DashLine);
    pen.setCosmetic(true);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPolygon(outline);
    painter->restore();
}

QPolygonF PDFPlaceMarkupTool::getPreviewOutline(const QTransform& pagePointToDevicePointMatrix) const
{
    QPolygonF outline;
    if (!m_size.isValid())
    {
        return outline;
    }

    if (m_upright)
    {
        // Upright on the screen, the size is scaled by the zoom only
        const QPointF center = pagePointToDevicePointMatrix.map(m_pagePoint);
        const PDFReal scale = std::sqrt(std::abs(pagePointToDevicePointMatrix.determinant()));
        const QSizeF size = m_size * scale;
        const QRectF rect(center.x() - size.width() * 0.5, center.y() - size.height() * 0.5, size.width(), size.height());
        outline << rect.topLeft() << rect.topRight() << rect.bottomRight() << rect.bottomLeft();
    }
    else
    {
        // Rotated with the page, the top of the preview is the top of the page (greater y)
        const QRectF pageRect(m_pagePoint.x() - m_size.width() * 0.5, m_pagePoint.y() - m_size.height() * 0.5, m_size.width(), m_size.height());
        outline << pagePointToDevicePointMatrix.map(QPointF(pageRect.left(), pageRect.bottom()))
                << pagePointToDevicePointMatrix.map(QPointF(pageRect.right(), pageRect.bottom()))
                << pagePointToDevicePointMatrix.map(QPointF(pageRect.right(), pageRect.top()))
                << pagePointToDevicePointMatrix.map(QPointF(pageRect.left(), pageRect.top()));
    }

    return outline;
}

void PDFPlaceMarkupTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mouseMoveEvent(widget, event);

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    if (pageIndex != m_pageIndex || pagePoint != m_pagePoint)
    {
        m_pageIndex = pageIndex;
        m_pagePoint = pagePoint;

        if (m_previewProvider && pageIndex >= 0 && pageIndex != m_previewPageIndex)
        {
            updatePreview();
        }

        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFPlaceMarkupTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    // The second press of two quick clicks places a markup like any other click
    // (it must not open the comment of the markup below the cursor)
    mousePressEvent(widget, event);
}

void PDFPlaceMarkupTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active && m_repeated)
    {
        Q_EMIT messageDisplayRequest(tr("Click on the page to place '%1'. Each click places the next one, press Esc to stop.").arg(m_name), 10000);
    }
    else if (active)
    {
        Q_EMIT messageDisplayRequest(tr("Click on the page to place '%1'. Hold Shift to place more copies, press Esc to stop.").arg(m_name), 10000);
    }
    else
    {
        m_pageIndex = -1;
    }
}

void PDFPlaceMarkupTool::updateActions()
{
    BaseClass::updateActions();

    if (QAction* action = getAction())
    {
        const bool isEnabled = getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::ModifyInteractiveItems);
        action->setEnabled(isEnabled);
    }
}

std::vector<PDFObjectReference> PDFPlaceMarkupTool::placeMarkup(PDFInteger pageIndex, QPointF pagePoint)
{
    const PDFDocument* document = getDocument();
    if (!document || !m_creator || pageIndex < 0 || size_t(pageIndex) >= document->getCatalog()->getPageCount())
    {
        return { };
    }

    PDFDocumentModifier modifier(document);
    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();
    std::vector<PDFObjectReference> annotations = m_creator(modifier.getBuilder(), page, pageIndex, pagePoint);
    if (annotations.empty())
    {
        return annotations;
    }

    modifier.markAnnotationsChanged();
    if (modifier.finalize())
    {
        Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
    }

    Q_EMIT markupPlaced();

    // Next markup can be different (next number of a tag)
    if (m_previewProvider)
    {
        updatePreview();
    }

    return annotations;
}

void PDFPlaceMarkupTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    // Each click places its own markup: the next one can be placed on another sheet,
    // and the release of the button after a small drag does not place a second one
    m_pickTool->resetTool();

    placeMarkup(pageIndex, pagePoint);

    if (!m_repeated && !QGuiApplication::keyboardModifiers().testFlag(Qt::ShiftModifier))
    {
        setActive(false);
    }
}

}   // namespace pdf
