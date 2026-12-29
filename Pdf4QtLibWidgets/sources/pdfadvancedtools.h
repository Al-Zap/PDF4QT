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

#ifndef PDFADVANCEDTOOLS_H
#define PDFADVANCEDTOOLS_H

#include "pdfwidgetsglobal.h"
#include "pdfwidgettool.h"
#include "pdfannotation.h"
#include "pdfannotationstyle.h"
#include "pdflengthentry.h"

#include <QPointer>
#include <QPlainTextEdit>


class QActionGroup;

namespace pdf
{
class PDFDocumentModifier;

/// Tool that creates 'sticky note' annotations. Multiple types of sticky
/// notes are available, user can select a type of sticky note. When
/// user select a point, popup window appears and user can enter a text.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateStickyNoteTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateStickyNoteTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent);

protected:
    virtual void updateActions() override;

private:
    void onActionTriggered(QAction* action);
    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);

    PDFToolManager* m_toolManager;
    QActionGroup* m_actionGroup;
    PDFPickTool* m_pickTool;
    TextAnnotationIcon m_icon;
};

class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateAnnotationTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateAnnotationTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent);

    /// Called by a tool, which has just drawn a markup. The tool is stopped and the
    /// markup is selected, so it can be moved, resized or removed right away. When the
    /// user has chosen to keep drawing (PDFAnnotationStyleSettings::isToolKeptActive),
    /// the tool stays active for the next markup instead. Returns true, if the tool
    /// stays active.
    /// \param tool Tool, which has drawn the markup
    /// \param proxy Proxy
    /// \param annotation The new markup
    static bool finishMarkup(PDFWidgetTool* tool, PDFDrawWidgetProxy* proxy, PDFObjectReference annotation);

protected:
    virtual void updateActions() override;
};

/// Tool that creates url link annotation. Multiple types of link highlights
/// are available, user can select a link highlight. When link annotation
/// is clicked, url address is triggered.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateHyperlinkTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateHyperlinkTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

    LinkHighlightMode getHighlightMode() const;
    void setHighlightMode(const LinkHighlightMode& highlightMode);

private:
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    LinkHighlightMode m_highlightMode = LinkHighlightMode::Outline;
};

/// Tool that creates link annotation pointing to destination in the same PDF document.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateInDocumentHyperlinkTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateInDocumentHyperlinkTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent);

    LinkHighlightMode getHighlightMode() const;
    void setHighlightMode(const LinkHighlightMode& highlightMode);

protected:
    virtual void updateActions() override;
    virtual void setActiveImpl(bool active) override;

private:
    void onActionTriggered(QAction* action);
    void onLinkRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onTargetPagePicked(pdf::PDFInteger pageIndex);
    void onTargetRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void createLinkAnnotation(const PDFDestination& destination);
    PDFDestination createDestination(pdf::PDFInteger pageIndex, QRectF pageRectangle) const;
    bool isRectangleDestination() const;
    void resetPendingLink();

    PDFToolManager* m_toolManager;
    QActionGroup* m_actionGroup;
    PDFPickTool* m_pickTool;
    DestinationType m_destinationType = DestinationType::Fit;
    bool m_inheritZoom = false;
    LinkHighlightMode m_highlightMode = LinkHighlightMode::Outline;
    PDFInteger m_linkPageIndex = -1;
    QRectF m_linkRectangle;
    bool m_isPickingTarget = false;
};

/// Tool that creates a free text note without a callout line (a text box). The outline
/// of the box follows the cursor, so it is seen where the box will be. A click places a
/// box, which grows with its text, a drag picks the width of the box (the text is wrapped
/// in it). The text is typed in place into the box, with the font, size, color and alignment
/// chosen in a small bar next to it. Ctrl + Enter or a click elsewhere writes the box,
/// Escape drops it. The style is remembered for the next text box.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateFreeTextTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateFreeTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);
    virtual ~PDFCreateFreeTextTool() override;

    /// Space between the border of a text box created by the tool and its text
    static constexpr PDFReal TEXT_MARGIN = 3.0;

    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    virtual bool cancelPendingInput() override;
    virtual void commitPendingInput() override { commitText(); }
    virtual void discardPendingInput() override { cancelText(); }

    /// Starts typing of the text of a new text box. Returns false, if the page does not exist.
    /// \param pageIndex Page index
    /// \param pageRectangle Rectangle of the box on the page
    /// \param isClicked The box was placed by a click (it has the size of its text),
    ///        otherwise its width is the width of the rectangle
    bool beginText(PDFInteger pageIndex, const QRectF& pageRectangle, bool isClicked);

    /// Writes the text box being typed (if it has a text)
    void commitText();

    /// Drops the text box being typed
    void cancelText();

    /// Returns the editor of the text, or nullptr, if no text is being typed
    QPlainTextEdit* getEditor() const { return m_editor; }

    /// Returns the bar with the font, size, color and alignment of the text
    /// being typed, or nullptr, if no text is being typed
    QWidget* getStyleBar() const { return m_styleBar; }

    /// Returns the rectangle of the text box being typed on its page
    /// (this is the rectangle of the annotation, which will be written)
    QRectF getTextBoxRectangle() const;

    /// Returns the rectangle of the outline shown before the text is typed: the box
    /// following the cursor, or the box being dragged. Invalid rectangle is returned,
    /// if no outline is shown.
    /// \param[out] pageIndex Page of the outline
    QRectF getPreviewRectangle(PDFInteger* pageIndex) const;

    const PDFFreeTextStyle& getStyle() const { return m_style; }
    void setStyle(const PDFFreeTextStyle& style);

protected:
    virtual void setActiveImpl(bool active) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onStyleEdited();
    void updateStyleWidgets();
    void updateEditorGeometry();
    void updateClickRectangleSize();
    void closeEditor();

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFFreeTextStyle m_style;
    QPointer<QPlainTextEdit> m_editor;
    QPointer<QWidget> m_styleBar;
    PDFInteger m_pageIndex = -1;    ///< Page of the text box being typed
    QPointF m_topLeft;              ///< Top left corner of the text box being typed, as it is displayed
    QSizeF m_draggedSize;           ///< Size of a dragged text box, as it is displayed (invalid for a clicked box)
    bool m_isMouseOverWidget = false;
    bool m_isCommitting = false;
    bool m_isUpdatingWidgets = false;
};

/// Typewriter tool - click anywhere on a page and type. It is intended
/// for filling forms, which have no interactive form fields (flat, scanned,
/// or printed-to-PDF spec sheets). Text is typed directly on the page,
/// without dialog. Enter starts a new line, Escape, Ctrl+Enter, or click
/// elsewhere finishes the text (click elsewhere also starts a new text at
/// the clicked position). Text is stored as a free text annotation with
/// intent \p FreeTextTypeWriter (without border and background), so other
/// PDF applications show it as typewriter text.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateTypewriterTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateTypewriterTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);
    virtual ~PDFCreateTypewriterTool() override;

    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    /// Starts typing a new text at the given point of the widget (top left
    /// corner of the text). Returns false, if there is no page under the point.
    /// \param widgetPoint Point in the draw widget
    bool beginText(QPoint widgetPoint);

    /// Finishes the typed text (creates the annotation, if text is not empty)
    void commitText();

    /// Cancels the typed text
    void cancelText();

    virtual void commitPendingInput() override { commitText(); }
    virtual void discardPendingInput() override { cancelText(); }

    /// Returns editor of the typed text, or nullptr, if no text is being typed
    QPlainTextEdit* getEditor() const { return m_editor; }

    const PDFFreeTextStyle& getStyle() const { return m_style; }
    void setStyle(const PDFFreeTextStyle& style) { m_style = style; }

protected:
    virtual void setActiveImpl(bool active) override;
    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateEditorGeometry();

    PDFToolManager* m_toolManager;
    PDFFreeTextStyle m_style;
    QPointer<QPlainTextEdit> m_editor;
    PDFInteger m_pageIndex = -1;
    QPointF m_pagePoint;
    PDFReal m_pixelsPerPoint = 1.0;
};

/// Tool that creates line/polyline/polygon annotations. Shift keeps the line
/// being drawn at a multiple of 45 degrees (a rectangle becomes a square), shapes
/// of more points are finished by a double click, Enter or the right button,
/// Backspace removes the last point and Escape drops the shape being drawn.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateLineTypeTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    enum class Type
    {
        Line,
        PolyLine,
        Polygon,
        Rectangle,
        Arrow,          ///< Line with closed arrow at the end
        CloudRectangle, ///< Revision cloud drawn as a rectangle (polygon annotation with cloudy border)
        CloudPolygon    ///< Revision cloud drawn as a polygon (polygon annotation with cloudy border)
    };

    /// Intensity of the cloudy border of the revision clouds created by the tool
    static constexpr PDFReal CLOUD_INTENSITY = 1.0;

    explicit PDFCreateLineTypeTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, Type type, QAction* action, QObject* parent);

    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual bool cancelPendingInput() override;
    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;
    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;
    virtual void setActiveImpl(bool active) override;

    PDFReal getPenWidth() const;
    void setPenWidth(PDFReal penWidth);

    QColor getStrokeColor() const;
    void setStrokeColor(const QColor& strokeColor);

    QColor getFillColor() const;
    void setFillColor(const QColor& fillColor);

    /// Sets the function returning the scale of the sheet at a place, so the length
    /// of the next segment can be typed in the units of the drawing (without it,
    /// the typed lengths are inches on the paper)
    void setLengthScaleProvider(PDFLengthEntry::ScaleProvider scaleProvider);

    /// Returns the typed length and angle of the next point
    const PDFLengthEntry& getLengthEntry() const { return m_lengthEntry; }

    /// Returns the text shown next to the cursor while a shape is being drawn:
    /// length and angle of the segment to the cursor, and the typed length
    QString getCursorText() const;

    /// Returns the points picked so far
    const std::vector<QPointF>& getPickedPoints() const;

private:
    /// Returns true for the shapes, whose next point can be given by a typed length
    /// and angle (lines, arrows, polylines and polygons)
    bool isLengthEntryType() const;

    /// Returns true, if the key belongs to the typed length of the next point
    bool isLengthEntryKey(const QKeyEvent* event) const;

    /// Places the next point by the typed length (and angle)
    bool placeTypedPoint();

    /// Returns the rotation of the page of the shape on the screen
    PageRotation getScreenRotation() const;

    /// Returns the point under the cursor in the page coordinates, moved as the picked point will be moved
    bool getCursorPoint(QPointF& point) const;

    /// Returns help of the status bar: what to click and how to finish
    QString getHelpText() const;

    bool isCloudType() const;

    /// Returns true for the shapes of any number of points (polyline, polygon, cloud)
    bool isMultiPointType() const;

    /// Returns true for the shapes picked as a rectangle
    bool isRectangleType() const;

    /// Returns the points picked so far without the points picked twice at one place
    std::vector<QPointF> getShapePoints() const;

    /// Returns the next point of the shape for a point under the cursor: with the angle
    /// lock (Shift) the line from the reference point is a multiple of 45 degrees on
    /// the screen (a rectangle becomes a square), a typed length gives its distance
    /// (and a typed angle its direction). Ortho and polar tracking of the drafting
    /// settings are applied before by the picking tool.
    QPointF getConstrainedPoint(const QPointF& referencePoint, const QPointF& point, bool isAngleLocked) const;

    /// Returns true, if two points of the page are (nearly) at the same place of the screen
    bool isSamePlace(const QPointF& point1, const QPointF& point2) const;

    void updateAngleLock(Qt::KeyboardModifiers modifiers);

    /// Finishes a shape of more points. Returns false (and says why in the
    /// status bar), if the shape has too few points.
    bool finishMultiPointShape();

    /// Writes the document with the new markup and stops the tool (or keeps it for the next markup)
    void finishModification(PDFDocumentModifier& modifier, PDFObjectReference annotation);

    /// Returns the style used, when the user has not chosen any style for the tool yet
    static PDFAnnotationStyle getDefaultStyle(Type type);

    /// Creates polygon annotation (optionally revision cloud) from the polygon
    void createPolygonAnnotation(QPolygonF polygon, PDFInteger pageIndex, PDFReal penWidth, QColor strokeColor, QColor fillColor);

    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);
    void finishDefinition();

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFAnnotationStyleManager* m_styleManager;
    Type m_type;
    PDFInteger m_rectPageIndex = 0;
    QRectF m_rectOnPage;
    bool m_isAngleLocked = false;
    bool m_isTypedPointPlaced = false;
    PDFLengthEntry m_lengthEntry;
};

/// Tool that creates ellipse annotation. Shift draws a circle.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateEllipseTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateEllipseTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual bool cancelPendingInput() override;
    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void setActiveImpl(bool active) override;

    PDFReal getPenWidth() const;
    void setPenWidth(PDFReal penWidth);

    QColor getStrokeColor() const;
    void setStrokeColor(const QColor& strokeColor);

    QColor getFillColor() const;
    void setFillColor(const QColor& fillColor);

private:
    void onPointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint);
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);
    void updateCircleLock(Qt::KeyboardModifiers modifiers);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFAnnotationStyleManager* m_styleManager;
    bool m_isCircleLocked = false;
};

/// Tool that creates a circle by its center and its radius, as the Circle command
/// of a CAD program: the center is clicked (it snaps to the drawing), then a point
/// of the circle, or the radius is typed at the scale of the sheet and Enter draws
/// the circle. The circle can be also dragged from its center.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateCircleTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateCircleTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual bool cancelPendingInput() override;
    virtual void drawPage(QPainter* painter,
                          PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;
    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;
    virtual void setActiveImpl(bool active) override;

    /// Sets the function returning the scale of the sheet at a place, so the radius
    /// can be typed in the units of the drawing (without it, in inches on the paper)
    void setLengthScaleProvider(PDFLengthEntry::ScaleProvider scaleProvider);

    /// Returns the typed radius
    const PDFLengthEntry& getLengthEntry() const { return m_lengthEntry; }

    /// Returns true, if the center of the circle is picked
    bool hasCenter() const;

    /// Returns the text shown next to the cursor: the radius, and the typed radius
    QString getCursorText() const;

private:
    /// Returns true, if the key belongs to the typed radius
    bool isLengthEntryKey(const QKeyEvent* event) const;

    /// Returns the radius of the circle being drawn in the page units (the typed
    /// radius, otherwise the distance of the cursor from the center)
    bool getRadius(PDFReal& radius) const;

    /// Writes the circle and finishes the markup
    void createCircle(PDFInteger pageIndex, const QPointF& center, PDFReal radius);

    void onPointPicked(pdf::PDFInteger pageIndex, QPointF pagePoint);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFAnnotationStyleManager* m_styleManager;
    PDFLengthEntry m_lengthEntry;
};

/// Tool that draws by hand. The tool stays active, so more strokes can be drawn
/// in a row: a stroke started shortly after the previous one on the same page
/// (a letter, a check mark, a sketch of more lines) is added to the same ink
/// annotation, a stroke drawn later is a new annotation. Escape stops the tool.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateFreehandCurveTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateFreehandCurveTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

    /// Time in milliseconds, in which the next stroke must be started
    /// to be added to the ink annotation of the previous stroke
    static constexpr qint64 STROKE_JOIN_TIME = 3000;

    virtual bool cancelPendingInput() override;
    virtual void drawPage(QPainter* painter, PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    virtual void setActiveImpl(bool active) override;

    PDFReal getPenWidth() const;
    void setPenWidth(const PDFReal& penWidth);

    QColor getStrokeColor() const;
    void setStrokeColor(const QColor& strokeColor);

private:
    void resetTool();

    /// Writes the drawn stroke into the document. Returns false, if nothing was written.
    bool createStroke(const QPolygonF& stroke, PDFInteger pageIndex);

    /// Returns true, if a stroke started now on the page is added to the ink annotation of the previous stroke
    bool canJoinLastStroke(PDFInteger pageIndex) const;

    PDFToolManager* m_toolManager;
    PDFAnnotationStyleManager* m_styleManager;
    PDFInteger m_pageIndex;
    std::vector<QPointF> m_pickedPoints;
    QPoint m_pressPosition;
    bool m_isStrokeMoved = false;           ///< The mouse was moved since the button was pressed
    qint64 m_strokeStartTime = 0;           ///< Time of the start of the stroke being drawn
    PDFObjectReference m_lastAnnotation;    ///< Ink annotation of the last stroke
    PDFInteger m_lastPageIndex = -1;
    PDFAnnotationStyle m_lastStyle;
    qint64 m_lastStrokeTime = 0;            ///< Time of the end of the last stroke (QDateTime::currentMSecsSinceEpoch)
};

/// Tool that creates 'stamp' annotations. Multiple types of stamps
/// are available, user can select a type of stamp (text).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateStampTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateStampTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent);

    virtual void drawPage(QPainter* painter, PDFInteger pageIndex,
                          const PDFPrecompiledPage* compiledPage,
                          PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const PDFColorConvertor& convertor,
                          QList<PDFRenderError>& errors) const override;

    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

protected:
    virtual void updateActions() override;

private:
    void onActionTriggered(QAction* action);
    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);

    pdf::PDFInteger m_pageIndex;
    PDFToolManager* m_toolManager;
    QActionGroup* m_actionGroup;
    PDFPickTool* m_pickTool;
    PDFStampAnnotation m_stampAnnotation;
};

/// Tool for highlighting of text in document
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateHighlightTextTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:

    /// Creates new highlight text tool
    /// \param proxy Proxy
    /// \param type Annotation type, must be one of: Highlight, Underline, Squiggly, StrikeOut
    /// \param actionGroup Action group with actions. Each action must define annotation type.
    /// \param parent Parent
    explicit PDFCreateHighlightTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QActionGroup* actionGroup, QObject* parent);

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

protected:
    virtual void updateActions() override;
    virtual void setActiveImpl(bool active) override;

private:
    void onActionTriggered(QAction* action);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);
    void updateCursor();
    void setSelection(pdf::PDFTextSelection&& textSelection);

    /// Returns the identifier of the persisted style for the current annotation
    /// type, so each kind of the text markup remembers its own color.
    QString getStyleId() const;

    /// Returns the default color of the current annotation type
    QColor getDefaultColor() const;

    struct SelectionInfo
    {
        PDFInteger pageIndex = -1;
        QPointF selectionStartPoint;
    };

    PDFToolManager* m_toolManager;
    QActionGroup* m_actionGroup;
    PDFAnnotationStyleManager* m_styleManager;
    AnnotationType m_type;
    pdf::PDFTextSelection m_textSelection;
    SelectionInfo m_selectionInfo;
    QColor m_color;
    bool m_isCursorOverText;
};

/// Tool that creates redaction annotation from rectangle. Rectangle is not
/// selected from the text, it is just any rectangle.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateRedactRectangleTool : public PDFCreateAnnotationTool
{
    Q_OBJECT

private:
    using BaseClass = PDFCreateAnnotationTool;

public:
    explicit PDFCreateRedactRectangleTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

    /// Returns the color to be used for newly created redaction annotations.
    /// The color is persisted in the application settings, so it is shared
    /// (and remembered across restarts) by all redaction tools.
    static QColor getRedactColor();
    static void setRedactColor(const QColor& color);

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
    PDFAnnotationStyleManager* m_styleManager;
    QColor m_color;
};

/// Tool that stamps a formatted page number into a user-picked rectangle on every
/// page of a selected page range. Unlike the other tools in this file, the text is
/// written directly into the page's content stream (not as an annotation).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateInsertPageNumbersTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateInsertPageNumbersTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

private:
    void onRectanglePicked(pdf::PDFInteger pageIndex, QRectF pageRectangle);

    PDFToolManager* m_toolManager;
    PDFPickTool* m_pickTool;
};

/// Tool for a fast deletion of annotations. Without this tool, annotations can be
/// deleted only one by one, using the context menu of the annotation. Annotation
/// under the mouse cursor is highlighted and it is deleted by a mouse click. It is
/// also possible to delete several annotations at once - by dragging a rectangle
/// over them.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFDeleteAnnotationTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFDeleteAnnotationTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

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

protected:
    virtual void updateActions() override;
    virtual void setActiveImpl(bool active) override;

private:
    /// Annotation, which can be deleted by this tool
    struct AnnotationInfo
    {
        PDFInteger pageIndex = -1;
        PDFObjectReference pageReference;
        PDFObjectReference annotationReference;

        /// Rectangle of the annotation in the page coordinate system
        QRectF rectangle;
    };

    /// Returns annotations of the page, which can be deleted by this tool.
    /// Popup annotations and replies are not returned - they are deleted
    /// together with their parent annotation.
    /// \param pageIndex Page index
    std::vector<AnnotationInfo> getDeletableAnnotations(PDFInteger pageIndex) const;

    /// Returns annotations, which are currently marked for deletion (annotation
    /// under the mouse cursor, or all annotations inside the dragged rectangle).
    std::vector<AnnotationInfo> getMarkedAnnotations() const;

    /// Deletes the given annotations from the document
    void deleteAnnotations(const std::vector<AnnotationInfo>& annotations);

    /// Returns rectangle selected by the user in the page coordinate system.
    /// If the user is not dragging a rectangle, then invalid rectangle is returned.
    QRectF getSelectionRectangle() const;

    void resetTool();
    void updateCursor();

    PDFToolManager* m_toolManager;

    /// Page, on which the user started to drag the selection rectangle, -1 if
    /// the user is not dragging any rectangle.
    PDFInteger m_selectionPageIndex;

    /// Start point of the dragged selection rectangle, in page coordinates
    QPointF m_selectionStartPoint;

    /// Current mouse position in page coordinates
    QPointF m_currentPagePoint;

    /// Positions of the mouse in the widget (start of the rectangle and the current one)
    QPoint m_selectionStartPosition;
    QPoint m_currentPosition;

    /// Page under the mouse cursor, -1 if the cursor is not over any page
    PDFInteger m_currentPageIndex;

    bool m_isCursorOverAnnotation;
};

/// Tool for redaction of text in document. Creates redaction annotation from  text selection.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFCreateRedactTextTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFCreateRedactTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);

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

protected:
    virtual void updateActions() override;
    virtual void setActiveImpl(bool active) override;

private:
    void onStyleChanged(const pdf::PDFAnnotationStyle& style);
    void updateCursor();
    void setSelection(pdf::PDFTextSelection&& textSelection);

    struct SelectionInfo
    {
        PDFInteger pageIndex = -1;
        QPointF selectionStartPoint;
    };

    PDFToolManager* m_toolManager;
    pdf::PDFTextSelection m_textSelection;
    SelectionInfo m_selectionInfo;
    PDFAnnotationStyleManager* m_styleManager;
    QColor m_color;
    bool m_isCursorOverText;
};

} // namespace pdf

#endif // PDFADVANCEDTOOLS_H
