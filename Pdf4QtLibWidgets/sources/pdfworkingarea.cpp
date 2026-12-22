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

#include "pdfworkingarea.h"
#include "pdfdocument.h"
#include "pdfcolorconvertor.h"

#include <QPainter>
#include <QPainterPath>

namespace pdf
{

PDFWorkingArea::PDFWorkingArea(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_proxy(proxy)
{
    m_proxy->registerDrawInterface(this);
}

PDFWorkingArea::~PDFWorkingArea()
{
    if (m_proxy)
    {
        m_proxy->unregisterDrawInterface(this);
    }
}

std::optional<PDFObjectReference> PDFWorkingArea::getPageReference(PDFInteger pageIndex) const
{
    const PDFDocument* document = m_proxy ? m_proxy->getDocument() : nullptr;
    if (!document || pageIndex < 0 || size_t(pageIndex) >= document->getCatalog()->getPageCount())
    {
        return std::nullopt;
    }

    const PDFPage* page = document->getCatalog()->getPage(size_t(pageIndex));
    if (!page)
    {
        return std::nullopt;
    }

    const PDFObjectReference reference = page->getPageReference();
    if (reference.isValid())
    {
        return reference;
    }

    // Pages without an object (should not happen in documents read from files)
    return PDFObjectReference(-1 - pageIndex, 0);
}

void PDFWorkingArea::setArea(PDFInteger pageIndex, QRectF area)
{
    const std::optional<PDFObjectReference> reference = getPageReference(pageIndex);
    if (!reference)
    {
        return;
    }

    area = area.normalized();
    if (area.isEmpty())
    {
        m_areas.erase(*reference);
    }
    else
    {
        m_areas[*reference] = area;
        m_wholePages.erase(*reference);
    }
    update();
}

void PDFWorkingArea::setAreaOfAllPages(QRectF area, bool replaceOwnAreas)
{
    m_areaOfAllPages = area.normalized();
    m_wholePages.clear();
    if (replaceOwnAreas)
    {
        m_areas.clear();
    }
    update();
}

QRectF PDFWorkingArea::getArea(PDFInteger pageIndex) const
{
    const std::optional<PDFObjectReference> reference = getPageReference(pageIndex);
    if (!reference)
    {
        return QRectF();
    }

    auto it = m_areas.find(*reference);
    if (it != m_areas.cend())
    {
        return it->second;
    }

    if (m_wholePages.count(*reference))
    {
        return QRectF();
    }

    return m_areaOfAllPages;
}

bool PDFWorkingArea::hasOwnArea(PDFInteger pageIndex) const
{
    const std::optional<PDFObjectReference> reference = getPageReference(pageIndex);
    return reference && m_areas.count(*reference);
}

bool PDFWorkingArea::hasAnyArea() const
{
    return !m_areas.empty() || !m_areaOfAllPages.isEmpty();
}

void PDFWorkingArea::clearArea(PDFInteger pageIndex)
{
    const std::optional<PDFObjectReference> reference = getPageReference(pageIndex);
    if (!reference)
    {
        return;
    }

    m_areas.erase(*reference);
    if (!m_areaOfAllPages.isEmpty())
    {
        m_wholePages.insert(*reference);
    }
    update();
}

void PDFWorkingArea::clear()
{
    if (!hasAnyArea() && m_wholePages.empty())
    {
        return;
    }

    m_areas.clear();
    m_wholePages.clear();
    m_areaOfAllPages = QRectF();
    update();
}

void PDFWorkingArea::setMode(Mode mode)
{
    if (m_mode != mode)
    {
        m_mode = mode;
        update();
    }
}

bool PDFWorkingArea::zoomToArea(PDFInteger pageIndex)
{
    const QRectF area = getArea(pageIndex);
    if (area.isEmpty() || !m_proxy)
    {
        return false;
    }

    m_proxy->zoomToPageRectangle(pageIndex, area);
    return true;
}

void PDFWorkingArea::update()
{
    if (m_proxy)
    {
        Q_EMIT m_proxy->repaintNeeded();
    }
    Q_EMIT areasChanged();
}

int PDFWorkingArea::getDrawPriority() const
{
    // Drawn over the page, its annotations and the graphics of the tools
    return 1000;
}

void PDFWorkingArea::drawPage(QPainter* painter,
                              PDFInteger pageIndex,
                              const PDFPrecompiledPage* compiledPage,
                              PDFTextLayoutGetter& layoutGetter,
                              const QTransform& pagePointToDevicePointMatrix,
                              const PDFColorConvertor& convertor,
                              QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    const QRectF area = getArea(pageIndex);
    const PDFDocument* document = m_proxy->getDocument();
    if (area.isEmpty() || !document)
    {
        return;
    }

    const PDFPage* page = document->getCatalog()->getPage(size_t(pageIndex));
    if (!page)
    {
        return;
    }

    // The whole media box, so nothing of the page is seen outside of the area
    const QRectF pageRect = page->getMediaBox().united(page->getCropBox());
    const QRectF visibleArea = area.intersected(pageRect);
    if (visibleArea.isEmpty())
    {
        // Area of all pages lies outside of a smaller sheet, the sheet is not hidden as a whole
        return;
    }

    QPainterPath outside;
    outside.setFillRule(Qt::OddEvenFill);
    outside.addPolygon(pagePointToDevicePointMatrix.map(QPolygonF(pageRect)));
    outside.addPolygon(pagePointToDevicePointMatrix.map(QPolygonF(visibleArea)));

    QColor paperColor = convertor.convert(QColor(Qt::white), true, false);
    QColor borderColor = convertor.convert(QColor(64, 64, 64), false, true);
    if (m_mode == Mode::Dim)
    {
        // Dimmed: the drawing is still seen faintly for the orientation
        paperColor = QColor::fromRgbF(paperColor.redF() * 0.82f, paperColor.greenF() * 0.82f, paperColor.blueF() * 0.82f, 0.82f);
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setPen(Qt::NoPen);
    painter->setBrush(paperColor);
    painter->drawPath(outside);

    QPen pen(borderColor);
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    pen.setStyle(Qt::DashLine);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPolygon(pagePointToDevicePointMatrix.map(QPolygonF(visibleArea)));
    painter->restore();
}

PDFWorkingAreaTool::PDFWorkingAreaTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFWorkingAreaTool::onRectanglePicked);
}

void PDFWorkingAreaTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    QMetaObject::invokeMethod(this, [this, pageIndex, pageRectangle]()
    {
        setActive(false);
        Q_EMIT areaPicked(pageIndex, pageRectangle);
    }, Qt::QueuedConnection);
}

}   // namespace pdf
