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

#ifndef PDFVIEWHISTORY_H
#define PDFVIEWHISTORY_H

#include "pdfwidgetsglobal.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdocumentdrawinterface.h"

#include <QObject>
#include <QPointer>

#include <vector>

namespace pdf
{

/// History of the places shown by the view (Previous View / Next View of the other
/// PDF programs). It works as the history of a web browser: when the view goes to another
/// place by a link, a bookmark, a search result, a page picked in a list or a zoom box,
/// the place, which was shown before, is remembered and the new place becomes the current
/// one. Scrolling and zooming by hand only move the current place. Going back remembers
/// the place being left, so going forward returns exactly to it.
///
/// Back and forward buttons of the mouse over the page view go back and forward.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFViewHistory : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFViewHistory(PDFDrawWidgetProxy* proxy, QObject* parent);

    using ViewState = PDFDrawWidgetProxy::ViewState;

    /// Maximal count of the remembered places
    static constexpr size_t MAX_ENTRIES = 100;

    bool canGoBack() const;
    bool canGoForward() const;

    /// Goes to the place shown before the last jump of the view
    void goBack();

    /// Goes to the place, from which goBack returned
    void goForward();

    /// Forgets all places
    void clear();

    /// Sets the document. The places are forgotten, when another document is opened,
    /// and places of pages, which do not exist anymore, are dropped.
    void setDocument(const PDFModifiedDocument& document);

    /// Returns the count of the remembered places (the current one included)
    size_t getCount() const { return m_entries.size(); }

    /// Returns true, if both states show the same place for the user (same page, zoom
    /// and nearly the same point in the center of the view)
    static bool isSameView(const ViewState& left, const ViewState& right);

    virtual bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void historyChanged();

private:
    void onViewJumpStarted();
    void onViewJumpFinished();
    void restore(const ViewState& state);

    QPointer<PDFDrawWidgetProxy> m_proxy;
    std::vector<ViewState> m_entries;
    int m_current = -1;
    ViewState m_stateBeforeJump;
    bool m_isRestoring = false;
    bool m_isEventFilterInstalled = false;
};

/// Dims the drawing of the pages, so the markups, counts and measurements drawn over
/// it stand out (Bluebeam "Dimmer"). Only the view is changed, not the document and
/// not the print. It is drawn over the page content and under the annotations.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFDrawingDimmer : public QObject, public IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFDrawingDimmer(PDFDrawWidgetProxy* proxy, QObject* parent);
    virtual ~PDFDrawingDimmer() override;

    /// Strength of the dimming used by default (0 = the drawing as it is, 1 = blank paper)
    static constexpr PDFReal DEFAULT_STRENGTH = 0.55;

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool enabled);

    PDFReal getStrength() const { return m_strength; }
    void setStrength(PDFReal strength);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual int getDrawPriority() const override;

signals:
    void changed();

private:
    void update();

    QPointer<PDFDrawWidgetProxy> m_proxy;
    bool m_enabled = false;
    PDFReal m_strength = DEFAULT_STRENGTH;
};

}   // namespace pdf

#endif // PDFVIEWHISTORY_H
