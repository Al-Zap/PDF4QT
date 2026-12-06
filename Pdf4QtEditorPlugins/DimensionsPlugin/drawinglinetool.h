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

#ifndef DRAWINGLINETOOL_H
#define DRAWINGLINETOOL_H

#include "pdfwidgettool.h"

#include <functional>
#include <memory>

namespace pdf
{
class PDFPageGeometrySnapIndex;
class PDFPrecompiledPage;
}

namespace pdfplugin
{

/// Tool Measure Drawing Line: the line of the drawing under the cursor (a curb,
/// an edge of pavement or a property line drawn by CAD, also as separate
/// segments) is highlighted with its measured value, a click measures it.
/// A closed line is measured as an area, Shift + click measures its length.
class DrawingLineTool : public pdf::PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = pdf::PDFWidgetTool;

public:
    explicit DrawingLineTool(pdf::PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);
    virtual ~DrawingLineTool() override;

    /// Returns the text of the measured value of a line (shown in the status bar while hovering)
    using TextFunction = std::function<QString(pdf::PDFInteger pageIndex, const std::vector<QPointF>& points, bool isArea)>;

    void setTextFunction(TextFunction textFunction) { m_textFunction = std::move(textFunction); }

    /// Distance of the cursor from a line, at which the line is picked (pixels)
    static constexpr int PICK_TOLERANCE = 6;

    /// Returns the line of the drawing at the point of the widget
    /// \param widgetPoint Point of the widget
    /// \param[out] pageIndex Page of the line
    /// \param[out] isClosed The line is closed
    std::vector<QPointF> findLine(const QPoint& widgetPoint, pdf::PDFInteger* pageIndex, bool* isClosed);

    /// Points of the highlighted line (page coordinates)
    const std::vector<QPointF>& getHighlightedLine() const { return m_line; }

    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

signals:
    /// The user picked a line of the drawing
    /// \param pageIndex Page of the line
    /// \param points Points of the line (page coordinates), a closed line does not repeat its first point
    /// \param isArea The line is closed and its area is measured
    void linePicked(pdf::PDFInteger pageIndex, std::vector<QPointF> points, bool isArea);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void updateHighlight(const QPoint& widgetPoint, Qt::KeyboardModifiers modifiers);
    void clearHighlight();

    /// Returns the geometry index of the page (built once for a compiled page)
    const pdf::PDFPageGeometrySnapIndex* getGeometryIndex(pdf::PDFInteger pageIndex);

    TextFunction m_textFunction;

    pdf::PDFInteger m_indexPageIndex = -1;
    std::shared_ptr<const pdf::PDFPrecompiledPage> m_indexCompiledPage;
    std::shared_ptr<const pdf::PDFPageGeometrySnapIndex> m_index;

    pdf::PDFInteger m_pageIndex = -1;
    std::vector<QPointF> m_line;
    bool m_isClosed = false;
    bool m_isArea = false;
};

}   // namespace pdfplugin

#endif // DRAWINGLINETOOL_H
