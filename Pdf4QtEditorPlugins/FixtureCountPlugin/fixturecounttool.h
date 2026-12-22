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

#ifndef FIXTURECOUNTTOOL_H
#define FIXTURECOUNTTOOL_H

#include "fixturecount.h"

#include "pdfwidgettool.h"

#include <functional>

namespace pdfplugin
{

/// Tool for counting the fixtures. A click places a marker of the current
/// fixture type, Shift + click (or a right click) removes the marker under
/// the cursor, dragging pans the view, keys 1 - 9 select the fixture type.
/// Ctrl + drag selects a rectangle around a sample symbol, the symbols
/// similar to the sample are then searched on the sheet. After
/// \ref startSampleSelection the next drag selects the sample without Ctrl.
/// Shift + drag adds a sample and waits for more (several fixture types, or
/// more symbols of one type), the next drag without Shift starts the search.
/// The tool itself does not modify the document, it only reports the requests.
class FixtureCountTool : public pdf::PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = pdf::PDFWidgetTool;

public:
    explicit FixtureCountTool(pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    /// Sets the type of the placed markers (it is used for the preview under the cursor)
    void setCurrentType(const FixtureType& type);

    /// Sets the size of the placed markers in the page coordinate system
    void setMarkerSize(pdf::PDFReal markerSize);

    /// The next drag selects the sample symbol (Ctrl is not needed), Esc cancels it
    void startSampleSelection();

    /// Returns true, if the next drag selects the sample symbol
    bool isSampleSelectionStarted() const { return m_sampleSelectionStarted; }

    /// Sets the function, which returns true, if a marker is at the point of the page.
    /// A right click removes a marker only there, elsewhere the right click is not
    /// handled by the tool (so the context menu of the view is displayed).
    void setMarkerHitTest(std::function<bool(pdf::PDFInteger, const QPointF&)> hitTest);

signals:
    /// Requests a new marker of the current type
    void markerRequested(pdf::PDFInteger pageIndex, QPointF pagePoint);

    /// Requests the removal of the marker under the point
    void markerRemoveRequested(pdf::PDFInteger pageIndex, QPointF pagePoint);

    /// Requests the type with the given index (0 for the key 1)
    void typeRequested(int index);

    /// Requests the search of the symbols similar to the sample symbols
    /// \param pageIndex Page index
    /// \param sampleRects Rectangles around the sample symbols in the page coordinate system
    void sampleSelected(pdf::PDFInteger pageIndex, QList<QRectF> sampleRects);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void updateHover(const QPoint& widgetPoint);

    /// Returns the distance in pixels, after which the click becomes the panning
    /// of the view. A hand moves the mouse a little while clicking, such a click
    /// must count the fixture (it is placed at the point of the press).
    static int getClickDragThreshold();

    /// Distance in pixels, after which the drag selects a sample rectangle
    static constexpr int SAMPLE_DRAG_THRESHOLD = 4;

    /// Minimal distance in pixels, after which the click becomes the panning of the view
    static constexpr int CLICK_DRAG_THRESHOLD = 8;

    FixtureType m_currentType;
    pdf::PDFReal m_markerSize;

    pdf::PDFInteger m_hoverPageIndex;
    QPointF m_hoverPagePoint;

    bool m_leftButtonPressed;
    bool m_dragging;
    bool m_selectingSample;
    bool m_sampleSelectionStarted;
    QList<QRectF> m_pendingSamples;
    bool m_rightButtonHandled;
    std::function<bool(pdf::PDFInteger, const QPointF&)> m_markerHitTest;
    pdf::PDFInteger m_samplePageIndex;
    QPointF m_sampleStartPoint;
    QPointF m_sampleEndPoint;
    QPoint m_pressPosition;
    QPoint m_lastMousePosition;
};

}   // namespace pdfplugin

#endif // FIXTURECOUNTTOOL_H
