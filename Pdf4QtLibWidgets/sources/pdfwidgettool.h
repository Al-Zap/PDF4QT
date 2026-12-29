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

#ifndef PDFWIDGETTOOL_H
#define PDFWIDGETTOOL_H

#include "pdfwidgetsglobal.h"
#include "pdfdrawspacecontroller.h"
#include "pdftextlayout.h"
#include "pdfsnapper.h"
#include "pdfdraftingsettings.h"
#include "pdfofficeexporter.h"

#include <QDialog>
#include <QCursor>

class QCheckBox;
class QLineEdit;
class QLabel;
class QTimer;

namespace pdf
{

class PDFWidgetToolPendingInputFilter;

/// Base class for various widget tools (for example, searching, text selection,
/// screenshots, zoom tool etc.). Each tool can have subtools (for example,
/// screenshot tool is picking screenshot rectangle).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFWidgetTool : public QObject, public IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFWidgetTool(PDFDrawWidgetProxy* proxy, QObject* parent);
    explicit PDFWidgetTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);
    virtual ~PDFWidgetTool();

    /// Sets document, shuts down the tool, if it is active, and document
    /// is changing.
    /// \param document Document
    void setDocument(const PDFModifiedDocument& document);

    /// Sets tool as active or inactive. If tool is active, then it is processed
    /// in draw widget proxy events (such as drawing etc.).
    /// \param active Is tool active?
    void setActive(bool active);

    /// Returns true, if tool is active
    bool isActive() const { return m_active; }

    /// Returns action for activating/deactivating this tool
    QAction* getAction() const { return m_action; }

    /// Handles shortcut override event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event);

    /// Handles key press event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event);

    /// Handles key release event from widget
    /// \param widget Widget
    /// \param event Event
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event);

    /// Cancels the input being entered by the tool (picked points of a shape, a typed
    /// length). Escape cancels the input first and the tool stays active, the next
    /// Escape stops the tool. Returns true, if there was an input to cancel.
    virtual bool cancelPendingInput() { return false; }

    /// Returns true, if the tool is a mode of the page view, which stays active, until
    /// the user leaves it (Pan). Clicking the button of the tool again does not stop it
    /// and it is not stopped by a reset of the document (undo, for example).
    virtual bool isPersistentMode() const { return false; }

    /// Writes the text being typed into an editor of the tool, which is placed over
    /// the page, into the document. It is called before a command changes, saves
    /// or closes the document, so the typed text is a part of it.
    virtual void commitPendingInput() { }

    /// Processes the shortcut override event of an editor of a text of a tool. The keys, which
    /// are typed into the editor, are accepted, so they don't trigger the shortcuts of the window.
    /// Commands with Ctrl, which the editor does not know (Ctrl + S), are left to the window.
    /// \param event Shortcut override event
    /// \returns True, if the event was accepted
    static bool acceptEditorShortcutOverride(QKeyEvent* event);

    /// Closes the editor of the tool without writing the typed text. It is called,
    /// when the document is replaced: the text belongs to the old document.
    virtual void discardPendingInput() { }

    /// Handles mouse press event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event);

    /// Handles mouse double click event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event);

    /// Handles mouse release event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event);

    /// Handles mouse move event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event);

    /// Handles mouse wheel event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void wheelEvent(QWidget* widget, QWheelEvent* event);

    /// Returns actual cursor defined by the tool. Cursor can be undefined,
    /// in this case, optional will be set to nullopt.
    const std::optional<QCursor>& getCursor() const;

signals:
    /// Informs about tool activity changed (if tool is enabled or disabled)
    /// \param active Is tool active?
    void toolActivityChanged(bool active);

    /// This is signal is set, when we want to display information message
    /// to the user, with timeout in miliseconds, after which message
    /// dissappears.
    /// \param text Text, which should be displayed to the user
    /// \param timeout Timeout in miliseconds
    void messageDisplayRequest(const QString& text, int timeout);

protected:
    virtual void setActiveImpl(bool active);
    virtual void updateActions();

    /// Returns currently active tool from toolstack,
    /// or nullptr, if no active tool from toolstack exists.
    PDFWidgetTool* getTopToolstackTool() const;

    const PDFDocument* getDocument() const { return m_document; }
    PDFDrawWidgetProxy* getProxy() const { return m_proxy; }

    inline void setCursor(QCursor cursor) { m_cursor = qMove(cursor); }
    inline void unsetCursor() { m_cursor = std::nullopt; }

    /// Draws a cross, which marks the given point of the widget. The cross is drawn in
    /// the difference composition mode, so it is visible on both light and dark page
    /// content, and on both light and dark theme of the user interface.
    /// \param painter Painter
    /// \param rect Rectangle of the widget
    /// \param point Point marked by the cross
    /// \param markSize Size of the arms of the cross; the cross is drawn over the whole
    ///        widget, when no size is given
    static void drawCross(QPainter* painter, QRect rect, QPoint point, std::optional<int> markSize);

    void addTool(PDFWidgetTool* tool);
    void removeTool();

    /// Sets the editor, into which the user types (nullptr, when it is closed). While
    /// the editor is open, the typed text is written by commitPendingInput, before
    /// a click outside of the editor or a keyboard shortcut starts another command.
    /// \param editor Editor (its child widgets and popups belong to the editor)
    /// \param companion Another widget of the editor, which is not its child (a bar
    ///        with the style of the text next to it), or nullptr
    void setPendingInputEditor(QWidget* editor, QWidget* companion = nullptr);

private:
    friend class PDFWidgetToolPendingInputFilter;

    bool m_active;
    const PDFDocument* m_document;
    QAction* m_action;
    PDFDrawWidgetProxy* m_proxy;
    std::vector<PDFWidgetTool*> m_toolStack;
    std::optional<QCursor> m_cursor;
    PDFWidgetToolPendingInputFilter* m_pendingInputFilter = nullptr;
};

class PDFFindTextToolDialog : public QDialog
{
    Q_OBJECT
public:
    PDFFindTextToolDialog(PDFDrawWidgetProxy* proxy, QWidget* parent, Qt::WindowFlags f);

    virtual ~PDFFindTextToolDialog() override = default;
    virtual bool event(QEvent* event) override;

signals:
    /// Enter (next result) or Shift + Enter (previous result) was pressed
    void enterPressed(bool backwards);

protected:
    virtual void paintEvent(QPaintEvent* event) override;

private:
    PDFDrawWidgetProxy* m_proxy;
};

/// Simple tool for find text in PDF document. It is much simpler than advanced
/// search and can't search using regular expressions. The text is searched while
/// it is typed, the view goes to the first result at or after the current page,
/// Enter goes to the next result and Shift + Enter to the previous one.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFFindTextTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Construct new text search tool
    /// \param proxy Draw widget proxy
    /// \param prevAction Action for navigating to previous result
    /// \param nextAction Action for navigating to next result
    /// \param parent Parent object
    /// \param parentDialog Paret dialog for tool dialog
    explicit PDFFindTextTool(PDFDrawWidgetProxy* proxy, QAction* prevAction, QAction* nextAction, QObject* parent, QWidget* parentDialog);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    /// Returns the current search phrase (empty, if the tool is not active)
    QString getPhrase() const { return m_parameters.phrase; }

    /// Returns number of results of the current search
    size_t getResultCount() const { return m_findResults.size(); }

    /// Returns index of the selected result
    size_t getSelectedResultIndex() const { return m_selectedResultIndex; }

signals:
    /// User wants to see all results in a list (advanced find)
    void showAllResultsRequested(QString phrase, bool caseSensitive, bool wholeWords);

protected:
    virtual void setActiveImpl(bool active) override;
    virtual void updateActions() override;

private:
    void onSearchText();
    void onEnterPressed(bool backwards);
    void onActionFirst();
    void onActionLast();
    void onActionPrevious();
    void onActionNext();
    void onDialogRejected();
    void onProgressStep(int percentage);
    void updateStatus();
    bool isSearchChanged() const;

    void setCurrentResultIndex(size_t index);
    void performSearch();
    void updateResultsUI();
    void updateTitle();
    void clearResults();
    void goToCurrentResult();

    QAction* m_prevAction;
    QAction* m_nextAction;
    QWidget* m_parentDialog;

    PDFFindTextToolDialog* m_dialog;
    QCheckBox* m_caseSensitiveCheckBox;
    QCheckBox* m_wholeWordsCheckBox;
    QLineEdit* m_findTextEdit;
    QPushButton* m_previousButton;
    QPushButton* m_nextButton;
    QPushButton* m_showAllButton = nullptr;
    QLabel* m_statusLabel = nullptr;
    QTimer* m_searchTimer = nullptr;
    int m_indexingPercentage = 0;

    QString m_savedText;
    bool m_savedIsCaseSensitive = false;
    bool m_savedIsWholeWords = false;

    pdf::PDFTextSelection getTextSelection() const { return m_textSelection.get(this, &PDFFindTextTool::getTextSelectionImpl); }
    pdf::PDFTextSelection getTextSelectionImpl() const;
    pdf::PDFTextSelection getTextSelectionSelectedResultOnly() const;

    struct SearchParameters
    {
        QString phrase;
        bool isCaseSensitive = false;
        bool isWholeWordsOnly = false;
        bool isSearchFinished = false;
    };

    SearchParameters m_parameters;
    pdf::PDFFindResults m_findResults;
    size_t m_selectedResultIndex;
    mutable pdf::PDFCachedItem<pdf::PDFTextSelection> m_textSelection;
};

/// Tool for selection of text in document
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFSelectTextTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Construct new text selection tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param copyTextAction Copy text action
    /// \param selectAllAction Select all text action
    /// \param deselectAction Deselect text action
    /// \param parent Parent object
    explicit PDFSelectTextTool(PDFDrawWidgetProxy* proxy, QAction* action, QAction* copyTextAction, QAction* selectAllAction, QAction* deselectAction, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    /// Returns text of the current text selection. If nothing is selected,
    /// or the document doesn't allow the content to be copied, then empty
    /// string is returned.
    /// \param pageIndices Pages, from which the selected text is taken. If the
    ///        list is empty, then text from all pages of the selection
    ///        is returned.
    QString getSelectedText(const std::vector<PDFInteger>& pageIndices = std::vector<PDFInteger>()) const;

protected:
    virtual void setActiveImpl(bool active) override;
    virtual void updateActions() override;

private:
    void updateCursor();
    void onActionCopyText();
    void onActionSelectAll();
    void onActionDeselect();
    void onTextLayoutChanged();
    void setSelection(pdf::PDFTextSelection&& textSelection);

    struct SelectionInfo
    {
        PDFInteger pageIndex = -1;
        QPointF selectionStartPoint;
    };

    QAction* m_copyTextAction;
    QAction* m_selectAllAction;
    QAction* m_deselectAction;
    pdf::PDFTextSelection m_textSelection;
    SelectionInfo m_selectionInfo;
    bool m_isCursorOverText;

    /// All text is selected, when the text of the pages is ready
    bool m_isSelectAllRequested = false;
};

/// Tool to magnify specific area in the drawing widget
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFMagnifierTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Constructs new magnifier tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param parent Parent object
    explicit PDFMagnifierTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;

    int getMagnifierSize() const;
    void setMagnifierSize(int magnifierSize);

    PDFReal getMagnifierZoom() const;
    void setMagnifierZoom(const PDFReal& magnifierZoom);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    /// Position of the mouse cursor. Empty value means, that the cursor is not
    /// over the draw widget, so the magnifier is not drawn at all. Do not use
    /// a null QPoint as the "no position" marker - QPoint(0, 0) is null, but it
    /// is a perfectly valid cursor position (the top left corner of the widget).
    std::optional<QPoint> m_mousePos;

    /// Magnifier draws the pages again, into the magnified area. That means, that
    /// the drawing of the pages is re-entered while it is running. This flag
    /// guards against the (unexpected) recursion - drawing the pages inside
    /// the magnifier must never trigger the magnifier again.
    mutable bool m_isDrawing;

    int m_magnifierSize;
    PDFReal m_magnifierZoom;
};

/// Tools for picking various items on page - points, rectangles, images etc.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFPickTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:

    enum class Mode
    {
        Pages,      ///< Pick whole single page
        Points,     ///< Pick points
        Rectangles, ///< Pick rectangles
        Images      ///< Pick images
    };

    /// Constructs new picking tool
    /// \param proxy Draw widget proxy
    /// \param mode Picking mode
    /// \param parent Parent object
    explicit PDFPickTool(PDFDrawWidgetProxy* proxy, Mode mode, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;
    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;

    QPointF getSnappedPoint() const;
    PDFInteger getPageIndex() const { return m_pageIndex; }
    const std::vector<QPointF>& getPickedPoints() const { return m_pickedPoints; }

    /// Returns keyboard modifiers of the mouse event, which picked the last point.
    Qt::KeyboardModifiers getLastPickModifiers() const { return m_lastPickModifiers; }

    static QPointF getStaticOrthogonalPoint(const QPointF& referencePoint, const QPointF& originalPoint);
    QPointF getOrthogonalPoint(const QPointF& originalPoint) const;

    /// Sets custom snap points for given page. If points on page aren't currently picked,
    /// function does nothing. Snap data are not updated.
    /// \param pageIndex pageIndex
    /// \param snapPoints Custom snap points
    void setCustomSnapPoints(PDFInteger pageIndex, const std::vector<QPointF>& snapPoints);

    /// Enables snapping to annotation geometry.
    /// \param snapToAnnotations Snap to annotation geometry
    void setSnapToAnnotations(bool snapToAnnotations);

    /// Sets the size of the rectangle picked by a single click (without a drag) in the
    /// rectangles mode, the clicked point is its top left corner as displayed. Invalid
    /// size (default) means, that the second corner is picked by the second click.
    /// \param size Size in page points, width in the direction of the displayed sheet
    void setClickRectangleSize(QSizeF size) { m_clickRectangleSize = size; }

    /// Returns true, if the rectangle picked as the last one was picked by a single
    /// click (it has the size set by setClickRectangleSize), not by its two corners.
    bool isClickRectangle() const { return m_isClickRectangle; }

    /// Enables snapping to the vector geometry of the page (end points,
    /// intersections, midpoints and points of the lines of the drawing)
    /// \param snapToPageGeometry Snap to the page geometry
    void setSnapToPageGeometry(bool snapToPageGeometry);

    /// Temporarily suppresses snapping to the vector geometry of the page,
    /// the snapped point is updated immediately
    /// \param suppressed Suppress snapping to the page geometry
    void setSnapToPageGeometrySuppressed(bool suppressed);

    /// Enables the drafting aids of \p PDFDraftingSettings for the picked points:
    /// in the ortho mode the next point is horizontal or vertical from the last
    /// picked one, with the polar tracking it is caught by the directions at the
    /// multiples of the polar angle. A point snapped to an object is not moved.
    /// It is meant for the tools, which pick a chain of points (lines, polylines,
    /// polygons, base point and second point of Move), not for independent points.
    /// \param enabled Use the ortho mode and the polar tracking
    void setDraftingAidsEnabled(bool enabled);
    bool isDraftingAidsEnabled() const { return m_isDraftingAidsEnabled; }

    /// Returns the constraint of the point under the cursor by the ortho mode or
    /// the polar tracking (invalid, if the point is not constrained)
    const PDFDraftingSettings::Constraint& getDraftingConstraint() const { return m_draftingConstraint; }

    /// Returns the point under the cursor in the page coordinates, as it would be
    /// picked by a click - snapped exactly, or constrained by the drafting aids.
    /// Returns false, if the cursor is not over a page.
    /// \param[out] pageIndex Page index
    /// \param[out] pagePoint Point in the page coordinates
    bool getSnappedPagePoint(PDFInteger& pageIndex, QPointF& pagePoint) const;

    /// Returns the point of the cursor in the coordinates of the given page, also when the
    /// cursor is next to the page or over another one (it gives a direction from a picked point).
    /// Returns false, if the page is not displayed.
    bool getCursorPagePoint(PDFInteger pageIndex, QPointF& pagePoint) const;

    /// Returns type of the currently snapped point
    SnapType getSnappedPointType() const { return m_snapper.getSnappedPointType(); }

    void resetTool();

    /// Turns on/off drawing of selection rectangle, if rectangle picking
    /// mode is active.
    /// \param drawSelectionRectangle Draw selection rectangle?
    void setDrawSelectionRectangle(bool drawSelectionRectangle);

    QColor getSelectionRectangleColor() const;

    /// Sets color of the selection rectangle.
    /// \param selectionRectangleColor Color of the selection rectangle
    /// \param isAnnotationColor If true, then the color is a color of an annotation, which
    ///        will be created from the selection - it is then color adjusted only when the
    ///        color adjustment of annotations is turned on, so the preview and the created
    ///        annotation have the same color. If false, the color is a color of the page
    ///        content or just a selection marker, and it is adjusted always.
    void setSelectionRectangleColor(QColor selectionRectangleColor, bool isAnnotationColor = false);

    void makeLastPointOrthogonal();

    /// Removes the last picked point, so the user can correct a misplaced
    /// point without starting over. If no point remains, the tool is reset.
    void removeLastPickedPoint();

    /// Picks the point, as if the user clicked it (a point placed by a typed
    /// length, for example). The point must lie on the page of the picked points.
    /// \param pageIndex Page index
    /// \param pagePoint Point in the page coordinates
    void pickPoint(PDFInteger pageIndex, const QPointF& pagePoint);

    /// Replaces the last picked point (by a point constrained by the tool, for example
    /// locked to an angle). Does nothing, if no point is picked.
    /// \param pagePoint Point in the page coordinates
    void replaceLastPickedPoint(const QPointF& pagePoint);

signals:
    void pointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint);
    void rectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void imagePicked(const QImage& image);
    void pagePicked(pdf::PDFInteger pageIndex);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void buildSnapData();

    /// Picks the point under the mouse cursor (in points or rectangles mode)
    void pickSnappedPoint();

    /// Adds the picked point and emits the signals
    void addPickedPoint(PDFInteger pageIndex, const QPointF& pagePoint);

    /// Returns color adjusted color of the selection rectangle. See setSelectionRectangleColor.
    /// \param convertor Color convertor of the page content
    QColor getAdjustedSelectionRectangleColor(const PDFColorConvertor& convertor) const;

    /// Applies the object snap settings of PDFDraftingSettings to the snapper
    void updateGeometrySnapping();

    /// Updates the constraint of the point under the cursor (ortho mode, polar tracking)
    void updateDraftingConstraint();

    /// Updates the snapped point for the position of the mouse
    void updateMousePosition(const QPoint& mousePosition);

    /// Draws the tracking line of the ortho mode or of the polar tracking
    void drawDraftingConstraint(QPainter* painter, QRect rect) const;

    void onDraftingSettingsChanged();

    Mode m_mode;
    PDFSnapper m_snapper;
    QPoint m_mousePosition;
    QPoint m_dragPickStartPosition;
    bool m_isDragPickPossible = false;
    bool m_isClickRectangle = false;
    QSizeF m_clickRectangleSize;
    PDFInteger m_pageIndex;
    std::vector<QPointF> m_pickedPoints;
    Qt::KeyboardModifiers m_lastPickModifiers;
    bool m_drawSelectionRectangle;
    QColor m_selectionRectangleColor;
    bool m_isSelectionRectangleAnnotationColor;
    bool m_hideLargeCross;
    bool m_snapToAnnotations;
    bool m_snapToPageGeometry = false;
    bool m_isDraftingAidsEnabled = false;
    PDFDraftingSettings::Constraint m_draftingConstraint;
    QPointF m_draftingDevicePoint;
    QPointF m_draftingReferenceDevicePoint;
};

/// Tool for selection of table in document. Rows and columns
/// are automatically detected and are modifiable by the user.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFSelectTableTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Construct new table selection tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param parent Parent object
    explicit PDFSelectTableTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void setPickedRectangle(const QRectF& newPickedRectangle);
    void setPageIndex(PDFInteger newPageIndex);
    void setTextLayout(PDFTextLayout&& newTextLayout);
    void autodetectTableGeometry();

    bool isTablePicked() const;

    /// Returns the texts of the cells of the picked table (rows from the top)
    PDFTextTable createTable();

    void onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle);

    PDFPickTool* m_pickTool;
    PDFInteger m_pageIndex;
    QRectF m_pickedRectangle;
    PDFTextLayout m_textLayout;
    bool m_isTransposed;
    std::vector<PDFReal> m_horizontalBreaks;
    std::vector<PDFReal> m_verticalBreaks;
    PageRotation m_rotation;
};

/// Tool that makes screenshot of page area and copies it to the clipboard,
/// using current client area to determine image size.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFScreenshotTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Constructs new screenshot tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param parent Parent object
    explicit PDFScreenshotTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

private:
    void onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle);

    PDFPickTool* m_pickTool;
};

/// Zoom box: the user drags a rectangle (or clicks its two corners) and the
/// view is zoomed, so the rectangle fills it. The tool is deactivated after
/// the zoom (hold Shift to keep it active for another zoom).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFZoomBoxTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Constructs new zoom box tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param parent Parent object
    explicit PDFZoomBoxTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

private:
    void onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle);

    PDFPickTool* m_pickTool;
};

/// Pan: the sheet is only looked at. The mouse moves the sheet and nothing else -
/// markups, form fields, links and page content get no mouse events (see
/// PDFDrawWidget), so nothing is selected or moved by a slip of the mouse. The mode
/// stays active, until another tool is started or it is ended by Esc.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFPanTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Constructs new pan tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param parent Parent object
    explicit PDFPanTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    virtual bool isPersistentMode() const override { return true; }

protected:
    virtual void setActiveImpl(bool active) override;
};

/// Tool of Level (Page tools of the takeoff): the user clicks two points of a line
/// of the drawing, which should be horizontal or vertical. The tool only picks the
/// line, the program levels the page (see PDFPageTransform::level).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFLevelPageTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFLevelPageTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

signals:
    /// The line was picked (page space)
    void lineLevelRequested(pdf::PDFInteger pageIndex, QPointF first, QPointF second);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);

    PDFPickTool* m_pickTool;
};

/// Tool of Crop as New Page (Page tools of the takeoff): the user drags a rectangle
/// over an area of a sheet. The tool only picks the area, the program adds the page
/// (see PDFPageTransform::cropAsNewPage).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCropAsNewPageTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCropAsNewPageTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

signals:
    /// The area was picked (page space)
    void cropRequested(pdf::PDFInteger pageIndex, QRectF pageRectangle);

private:
    void onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle);

    PDFPickTool* m_pickTool;
};

/// Tool that extracts image from page and copies it to the clipboard,
/// using image original size (not zoomed size from widget area)
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFExtractImageTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    /// Constructs new extract image tool
    /// \param proxy Draw widget proxy
    /// \param action Tool activation action
    /// \param parent Parent object
    explicit PDFExtractImageTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

protected:
    virtual void updateActions() override;

private:
    void onImagePicked(const QImage& image);

    PDFPickTool* m_pickTool;
};

/// Manager used for managing tools, their activity, availability
/// and other settings. It also defines a predefined set of tools,
/// available for various purposes (text searching, magnifier tool etc.)
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFToolManager : public QObject, public IDrawWidgetInputInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    struct Actions
    {
        QAction* findPrevAction = nullptr;  ///< Action for navigating to previous result
        QAction* findNextAction = nullptr;  ///< Action for navigating to next result
        QAction* selectTextToolAction = nullptr;
        QAction* selectTableToolAction = nullptr;
        QAction* selectAllAction = nullptr;
        QAction* deselectAction = nullptr;
        QAction* copyTextAction = nullptr;
        QAction* magnifierAction = nullptr;
        QAction* screenshotToolAction = nullptr;
        QAction* extractImageAction = nullptr;
        QAction* zoomBoxAction = nullptr;
        QAction* panAction = nullptr;
    };

    /// Construct new text search tool
    /// \param proxy Draw widget proxy
    /// \param actions Actions
    /// \param parent Parent object
    /// \param parentDialog Paret dialog for tool dialog
    explicit PDFToolManager(PDFDrawWidgetProxy* proxy, Actions actions, QObject* parent, QWidget* parentDialog);

    /// Sets document
    /// \param document Document
    void setDocument(const PDFModifiedDocument& document);

    /// Writes the text being typed into the editors of the tools into the document
    /// (see PDFWidgetTool::commitPendingInput)
    void commitPendingInput();

    enum PredefinedTools
    {
        PickPageTool,
        PickRectangleTool,
        FindTextTool,
        SelectTextTool,
        SelectTableTool,
        MagnifierTool,
        ScreenshotTool,
        ExtractImageTool,
        ZoomBoxTool,
        PanTool,
        ToolEnd
    };

    /// Sets active tool
    void setActiveTool(PDFWidgetTool* tool);

    /// Adds a new tool to tool manager
    void addTool(PDFWidgetTool* tool);

    /// Picks rectangle, if rectangle is successfully picked,
    /// then callback is called.
    /// \param callback Callback function
    void pickRectangle(std::function<void(PDFInteger, QRectF)> callback);

    /// Picks page, if page is successfully picked,
    /// then callback is called.
    /// \param callback Callback function
    void pickPage(std::function<void(PDFInteger)> callback);

    /// Returns first active tool from tool set. If no tool is active,
    /// then nullptr is returned.
    PDFWidgetTool* getActiveTool() const;

    /// Returns true, if the application offers the Pan mode (the tool has an action)
    bool hasPanTool() const;

    /// Returns true, if the Pan mode is active: the mouse only moves the sheet
    bool isPanActive() const;

    /// Returns true, if a tool is active, which does something with the page. The
    /// Pan mode is not such a tool, commands of the selection can be used in it.
    bool isWorkingToolActive() const;

    /// Returns find text tool
    PDFFindTextTool* getFindTextTool() const;

    /// Returns magnifier tool
    PDFMagnifierTool* getMagnifierTool() const;

    /// Returns text selection tool
    PDFSelectTextTool* getSelectTextTool() const;

    /// Handles shortcut override event
    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;

    /// Handles key press event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;

    /// Handles key release event from widget
    /// \param widget Widget
    /// \param event Event
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;

    /// Handles mouse press event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;

    /// Handles mouse double click event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;

    /// Handles mouse release event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;

    /// Handles mouse move event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    /// Handles mouse wheel event from widget, over which tool operates
    /// \param widget Widget, over which tool operates
    /// \param event Event
    virtual void wheelEvent(QWidget* widget, QWheelEvent* event) override;

    /// Returns actual cursor defined by the tool. Cursor can be undefined,
    /// in this case, optional will be set to nullopt.
    virtual const std::optional<QCursor>& getCursor() const override;

    virtual QString getTooltip() const override { return QString(); }
    virtual int getInputPriority() const override { return ToolPriority; }

signals:
    /// This is signal is set, when we want to display information message
    /// to the user, with timeout in miliseconds, after which message
    /// dissappears.
    /// \param text Text, which should be displayed to the user
    /// \param timeout Timeout in miliseconds
    void messageDisplayRequest(const QString& text, int timeout);

    /// This signal is emitted, when tool changes the document by some way
    /// \param documet Modified document
    void documentModified(pdf::PDFModifiedDocument document);

    /// This signal is emitted, when a tool is activated or deactivated,
    /// so the user interface can show the current tool (for example the
    /// hand tool is checked, when no tool is active).
    void activeToolChanged();

private:
    /// Returns true, if the Pan mode should continue, when the started tool ends. Zoom Box,
    /// Find and Magnifier only change the view. When they are started in the Pan mode, the
    /// user is still only looking at the sheet.
    /// \param tool Started tool
    /// \param activeTool Tool, which was active before
    bool isPanContinuedAfter(const PDFWidgetTool* tool, const PDFWidgetTool* activeTool) const;

    void onToolActivityChanged(bool active);
    void onToolActionTriggered(bool checked);
    void onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle);
    void onPagePicked(PDFInteger pageIndex);

    std::set<PDFWidgetTool*> m_tools;
    std::array<PDFWidgetTool*, ToolEnd> m_predefinedTools;
    std::map<QAction*, PDFWidgetTool*> m_actionsToTools;
    std::function<void(PDFInteger, QRectF)> m_pickRectangleCallback;
    std::function<void(PDFInteger)> m_pickPageCallback;
    bool m_isPanRestored = false;   ///< The active tool was started in the Pan mode, which continues after it
};

}   // namespace pdf

#endif // PDFWIDGETTOOL_H
