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

#ifndef PDFTRIMTOOL_H
#define PDFTRIMTOOL_H

#include "pdfwidgettool.h"
#include "pdfannotation.h"
#include "pdfmarkuptrim.h"

#include <functional>
#include <memory>
#include <optional>

namespace pdf
{
class PDFPageGeometrySnapIndex;
class PDFPrecompiledPage;
class PDFWidgetAnnotationManager;

/// Trim command of the drafting tools, as a CAD application has it. All the markups
/// of the sheet are cutting edges: a click removes the piece of a line between its
/// nearest crossings, a line, which crosses nothing, is deleted. The piece is shown
/// before the click. A drag draws a fence, which trims all the crossed lines, the
/// fence can be drawn also by two clicks into an empty place. Shift extends the line
/// to the next edge instead. Each trimming is one undo step and the command runs
/// until Enter, Esc or the right button.
///
/// The user can choose the cutting edges by himself (option T): markups and lines
/// of the drawing. Then only the chosen edges trim, and nothing is deleted.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFTrimTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    enum class Stage
    {
        Inactive,
        SelectEdges,    ///< The user chooses the cutting edges
        Trim            ///< The user trims the markups
    };

    enum class Operation
    {
        Trim,           ///< A piece of the markup is removed
        Remove,         ///< The whole markup is removed, no edge crosses it
        Extend          ///< The markup is extended to the next edge
    };

    /// Change of a single markup
    struct Change
    {
        Operation operation = Operation::Trim;
        PDFMarkupTrim::Markup markup;
        PDFMarkupTrim::Pieces pieces;
        PDFMarkupTrim::Extension extension;
    };
    using Changes = std::vector<Change>;

    explicit PDFTrimTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);
    virtual ~PDFTrimTool() override;

    Stage getStage() const { return m_stage; }

    /// Returns the changes, which a click (the drawn fence) does now
    const Changes& getPreview() const { return m_preview; }

    /// Returns count of the cutting edges chosen by the user (zero - all markups are the edges)
    size_t getChosenEdgeCount() const { return m_edges.size(); }

    /// Starts choosing of the cutting edges (option T of the command). The command
    /// is started, if it is not running.
    void selectEdges();

    /// Sets the function, which returns true, if the key T is the option of the
    /// command (the command line is hidden, so the option can't be typed there)
    void setOptionKeyFunction(std::function<bool()> function) { m_isOptionKeyUsed = std::move(function); }

    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;
    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual bool cancelPendingInput() override;

protected:
    virtual void setActiveImpl(bool active) override;
    virtual void updateActions() override;

private:
    /// Distance of the mouse from a line, at which the line is picked (pixels)
    static constexpr int PICK_TOLERANCE = 6;

    /// Distance of a drag, which draws a fence (pixels)
    static constexpr int FENCE_DISTANCE = 8;

    /// Markup of the page
    struct Item
    {
        PDFAnnotationPtr annotation;
        bool isLocked = false;
        PDFMarkupTrim::Markup markup;
    };

    /// Cutting edge chosen by the user - a markup, or a line of the drawing
    struct Edge
    {
        PDFInteger pageIndex = -1;
        PDFObjectReference annotation;
        PDFMarkupTrim::Path path;
    };
    using Edges = std::vector<Edge>;

    /// Edges cutting a path
    struct PathEdges
    {
        std::vector<const PDFMarkupTrim::Path*> paths;
        bool isCutByItself = true;
    };

    PDFWidgetAnnotationManager* getAnnotationManager() const;

    void setStage(Stage stage);
    void showStageHelp();
    void finishLater();

    /// Enter: confirms the chosen edges, or ends the command
    void confirm();

    /// Returns the markups of the page (they are read again, when they were changed)
    const std::vector<Item>& getItems(PDFInteger pageIndex) const;

    /// Returns the edges for the path of the markup
    PathEdges getEdges(PDFInteger pageIndex, const PDFMarkupTrim::Markup& markup, size_t pathIndex) const;

    /// Returns the length of the pixels in the page at the point, or zero
    PDFReal getPageLength(QPoint point, int pixels) const;

    /// Returns the change of the markup at the place
    /// \param[out] reason Reason, why there is no change
    std::optional<Change> createChange(PDFInteger pageIndex, const Item& item, const PDFMarkupTrim::Place& place, bool isExtend, QString* reason) const;

    /// Returns the change of the markup under the point
    /// \param[out] reason Reason, why there is no change (empty, if there is no markup under the point)
    Changes createChangesAtPoint(QPoint point, bool isExtend, QString* reason) const;

    /// Returns the changes of the markups crossed by the fence
    Changes createChangesByFence(PDFInteger pageIndex, const std::vector<QPointF>& fence, bool isExtend) const;

    /// Returns text for the markup, which can't be trimmed
    static QString getRefusalText(PDFMarkupTrim::Refusal refusal);

    void apply(const Changes& changes);
    void applyFence(bool isExtend);
    void clearFence();
    void updatePreview();

    /// Converts the point of the widget to the page, also outside of the page
    std::optional<QPointF> mapToPage(PDFInteger pageIndex, QPoint point) const;

    /// Adds or removes the edge under the point
    void toggleEdge(QPoint point);

    /// Returns the line of the drawing under the point
    PDFMarkupTrim::Path findDrawingLine(PDFInteger pageIndex, const QPointF& pagePoint, PDFReal tolerance);

    void clearCaches();

    Stage m_stage = Stage::Inactive;
    std::function<bool()> m_isOptionKeyUsed;

    /// Edges chosen by the user, and the edges being chosen
    Edges m_edges;
    Edges m_newEdges;

    QPoint m_mousePoint;
    bool m_isMouseOver = false;
    bool m_isShiftPressed = false;
    Changes m_preview;

    /// Fence in the coordinates of its page
    PDFInteger m_fencePageIndex = -1;
    std::vector<QPointF> m_fence;
    QPoint m_pressPoint;
    bool m_isPressed = false;
    bool m_isFenceDragged = false;
    bool m_isFenceStarted = false;  ///< The first point was clicked, the second one is awaited

    mutable PDFInteger m_itemsPageIndex = -1;
    mutable std::vector<Item> m_items;

    std::shared_ptr<const PDFPrecompiledPage> m_indexCompiledPage;
    std::shared_ptr<const PDFPageGeometrySnapIndex> m_index;
};

}   // namespace pdf

#endif // PDFTRIMTOOL_H
