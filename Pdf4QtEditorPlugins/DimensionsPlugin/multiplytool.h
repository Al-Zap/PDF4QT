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

#ifndef MULTIPLYTOOL_H
#define MULTIPLYTOOL_H

#include "pdfwidgettool.h"

#include <QPolygonF>

#include <functional>

namespace pdfplugin
{

/// Tool of Multiply, by which the user draws the line, along which the copies
/// of the markups are placed. The copies are previewed as outlines of the
/// markups while the line is drawn. A double click or Enter finishes the line
/// (\p pathFinished is emitted), Backspace removes the last point, Escape cancels.
class MultiplyTool : public pdf::PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = pdf::PDFWidgetTool;

public:
    explicit MultiplyTool(pdf::PDFDrawWidgetProxy* proxy, QObject* parent);

    /// Returns the positions of the copies along the path (page coordinates)
    /// and a short description of them, shown next to the cursor
    using PositionsFunction = std::function<std::vector<QPointF>(pdf::PDFInteger pageIndex, const QPolygonF& path, QString* text)>;

    /// Prepares the tool for drawing of a new line. It must be activated then.
    /// \param pageIndex Page of the markups, the line must be drawn on it
    /// \param markupRectangle Bounding rectangle of the markups, its center is the anchor of the copies
    /// \param positionsFunction Positions of the copies along a path
    void prepare(pdf::PDFInteger pageIndex, const QRectF& markupRectangle, PositionsFunction positionsFunction);

    /// Enables snapping to the geometry of the drawing (Ctrl suppresses it)
    void setSnapToDrawing(bool snapToDrawing);

    /// Returns the page of the markups
    pdf::PDFInteger getPageIndex() const { return m_pageIndex; }

    /// Returns the points picked so far
    const std::vector<QPointF>& getPickedPoints() const;

    /// Finishes the line, if it has at least two different points
    /// \returns true, if \p pathFinished was emitted
    bool finishPath();

    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    /// Draws the outlines of the copies of the markups centered at the positions
    /// \param painter Painter
    /// \param markupRectangle Bounding rectangle of the markups
    /// \param positions Positions of the centers of the copies (page coordinates)
    /// \param pagePointToDevicePointMatrix Page to device matrix
    /// \param convertor Color convertor
    static void drawCopies(QPainter* painter,
                           const QRectF& markupRectangle,
                           const std::vector<QPointF>& positions,
                           const QTransform& pagePointToDevicePointMatrix,
                           const pdf::PDFColorConvertor& convertor);

signals:
    /// The user finished the line
    /// \param pageIndex Page of the markups
    /// \param path Points of the line in the page coordinates
    void pathFinished(pdf::PDFInteger pageIndex, QPolygonF path);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void onPointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint);
    void updateSnapSuppression(Qt::KeyboardModifiers modifiers);

    pdf::PDFPickTool* m_pickTool;
    pdf::PDFInteger m_pageIndex = -1;
    QRectF m_markupRectangle;
    PositionsFunction m_positionsFunction;
    bool m_isSnapSuppressed = false;
};

}   // namespace pdfplugin

#endif // MULTIPLYTOOL_H
