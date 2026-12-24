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

#include "pdfviewhistory.h"
#include "pdfdocument.h"
#include "pdfcolorconvertor.h"
#include "pdfdrawwidget.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWidget>

#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

PDFViewHistory::PDFViewHistory(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_proxy(proxy)
{
    Q_ASSERT(proxy);

    connect(proxy, &PDFDrawWidgetProxy::viewJumpStarted, this, &PDFViewHistory::onViewJumpStarted);
    connect(proxy, &PDFDrawWidgetProxy::viewJumpFinished, this, &PDFViewHistory::onViewJumpFinished);
}

bool PDFViewHistory::canGoBack() const
{
    return m_current > 0;
}

bool PDFViewHistory::canGoForward() const
{
    return m_current >= 0 && size_t(m_current) + 1 < m_entries.size();
}

void PDFViewHistory::goBack()
{
    if (!canGoBack() || !m_proxy)
    {
        return;
    }

    // The place being left is remembered, so Next View returns to it
    const ViewState currentState = m_proxy->getViewState();
    if (currentState.isValid())
    {
        m_entries[size_t(m_current)] = currentState;
    }

    --m_current;
    restore(m_entries[size_t(m_current)]);
    Q_EMIT historyChanged();
}

void PDFViewHistory::goForward()
{
    if (!canGoForward() || !m_proxy)
    {
        return;
    }

    const ViewState currentState = m_proxy->getViewState();
    if (currentState.isValid())
    {
        m_entries[size_t(m_current)] = currentState;
    }

    ++m_current;
    restore(m_entries[size_t(m_current)]);
    Q_EMIT historyChanged();
}

void PDFViewHistory::clear()
{
    const bool wasEmpty = m_entries.empty();
    m_entries.clear();
    m_current = -1;
    m_stateBeforeJump = ViewState();

    if (!wasEmpty)
    {
        Q_EMIT historyChanged();
    }
}

void PDFViewHistory::setDocument(const PDFModifiedDocument& document)
{
    const PDFDocument* pdfDocument = document.getDocument();
    if (!pdfDocument || (document.hasReset() && !document.hasPreserveView()))
    {
        // Another document
        clear();
        return;
    }

    if (!document.hasReset())
    {
        // The pages are the same
        return;
    }

    // Pages can be removed: places of the missing pages are dropped
    const PDFInteger pageCount = PDFInteger(pdfDocument->getCatalog()->getPageCount());
    bool isChanged = false;
    for (int i = int(m_entries.size()) - 1; i >= 0; --i)
    {
        if (m_entries[size_t(i)].pageIndex >= pageCount)
        {
            m_entries.erase(std::next(m_entries.begin(), i));
            if (i <= m_current)
            {
                --m_current;
            }
            isChanged = true;
        }
    }

    if (isChanged)
    {
        if (m_entries.empty())
        {
            m_current = -1;
        }
        else
        {
            m_current = qBound(0, m_current, int(m_entries.size()) - 1);
        }
        Q_EMIT historyChanged();
    }
}

bool PDFViewHistory::isSameView(const ViewState& left, const ViewState& right)
{
    if (left.isValid() != right.isValid())
    {
        return false;
    }

    if (!left.isValid())
    {
        return true;
    }

    if (left.pageIndex != right.pageIndex)
    {
        return false;
    }

    const PDFReal zoom = qMax(qMax(left.zoom, right.zoom), 0.01);
    if (std::abs(left.zoom - right.zoom) > 0.01 * zoom)
    {
        return false;
    }

    // Distance of the centers as it is seen on the screen (about 4/3 of a pixel is
    // a point at the zoom of 100 %). A step of the mouse wheel is not another place.
    const QPointF delta = left.pagePoint - right.pagePoint;
    const PDFReal distance = std::hypot(delta.x(), delta.y()) * zoom;
    return distance < 24.0;
}

bool PDFViewHistory::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonPress)
    {
        QMouseEvent* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::BackButton)
        {
            goBack();
            return true;
        }
        if (mouseEvent->button() == Qt::ForwardButton)
        {
            goForward();
            return true;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFViewHistory::onViewJumpStarted()
{
    if (m_isRestoring || !m_proxy)
    {
        return;
    }

    if (!m_isEventFilterInstalled && m_proxy->getWidget() && m_proxy->getWidget()->getDrawWidget())
    {
        // Back and forward buttons of the mouse
        m_proxy->getWidget()->getDrawWidget()->getWidget()->installEventFilter(this);
        m_isEventFilterInstalled = true;
    }

    m_stateBeforeJump = m_proxy->getViewState();
}

void PDFViewHistory::onViewJumpFinished()
{
    if (m_isRestoring || !m_proxy)
    {
        return;
    }

    const ViewState stateBeforeJump = m_stateBeforeJump;
    m_stateBeforeJump = ViewState();

    const ViewState state = m_proxy->getViewState();
    if (!stateBeforeJump.isValid() || !state.isValid() || isSameView(stateBeforeJump, state))
    {
        return;
    }

    // The place, which was shown before the jump, is the place to return to
    if (m_current >= 0)
    {
        m_entries[size_t(m_current)] = stateBeforeJump;
        m_entries.resize(size_t(m_current) + 1);
    }
    else
    {
        m_entries.clear();
        m_entries.push_back(stateBeforeJump);
        m_current = 0;
    }

    m_entries.push_back(state);
    ++m_current;

    if (m_entries.size() > MAX_ENTRIES)
    {
        const size_t removedCount = m_entries.size() - MAX_ENTRIES;
        m_entries.erase(m_entries.begin(), std::next(m_entries.begin(), removedCount));
        m_current -= int(removedCount);
    }

    Q_EMIT historyChanged();
}

void PDFViewHistory::restore(const ViewState& state)
{
    m_isRestoring = true;
    m_proxy->setViewState(state);
    m_isRestoring = false;
}

PDFDrawingDimmer::PDFDrawingDimmer(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_proxy(proxy)
{
    Q_ASSERT(proxy);
    m_proxy->registerDrawInterface(this);
}

PDFDrawingDimmer::~PDFDrawingDimmer()
{
    if (m_proxy)
    {
        m_proxy->unregisterDrawInterface(this);
    }
}

void PDFDrawingDimmer::setEnabled(bool enabled)
{
    if (m_enabled != enabled)
    {
        m_enabled = enabled;
        update();
    }
}

void PDFDrawingDimmer::setStrength(PDFReal strength)
{
    strength = qBound(0.0, strength, 0.95);
    if (!qFuzzyCompare(m_strength + 1.0, strength + 1.0))
    {
        m_strength = strength;
        update();
    }
}

void PDFDrawingDimmer::update()
{
    if (m_proxy)
    {
        Q_EMIT m_proxy->repaintNeeded();
    }
    Q_EMIT changed();
}

int PDFDrawingDimmer::getDrawPriority() const
{
    // Over the page content and the overlay of another revision (-100), under the
    // annotations and the graphics of the tools
    return -90;
}

void PDFDrawingDimmer::drawPage(QPainter* painter,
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

    const PDFDocument* document = m_proxy ? m_proxy->getDocument() : nullptr;
    if (!m_enabled || m_strength <= 0.0 || !document || pageIndex < 0 || size_t(pageIndex) >= document->getCatalog()->getPageCount())
    {
        return;
    }

    const PDFPage* page = document->getCatalog()->getPage(size_t(pageIndex));
    if (!page)
    {
        return;
    }

    // The drawing fades into the paper (also the dark paper of the inverted colors)
    QColor paperColor = convertor.convert(QColor(Qt::white), true, false);
    paperColor.setAlphaF(float(m_strength));

    const QRectF pageRect = page->getMediaBox().united(page->getCropBox());

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setPen(Qt::NoPen);
    painter->setBrush(paperColor);
    painter->drawPolygon(pagePointToDevicePointMatrix.map(QPolygonF(pageRect)));
    painter->restore();
}

}   // namespace pdf
