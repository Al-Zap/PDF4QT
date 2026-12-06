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

#ifndef FORMDESIGNERTOOL_H
#define FORMDESIGNERTOOL_H

#include "pdfwidgettool.h"
#include "pdfformdesigner.h"

#include <QPointer>

#include <optional>

namespace pdf
{
class PDFToolManager;
}

namespace pdfplugin
{

/// Widgets of the form fields, the selection of the form designer and the
/// changes of the document (each change is one step of undo). Shared by all
/// tools of the form designer.
class FormDesignerController : public QObject
{
    Q_OBJECT

public:
    explicit FormDesignerController(pdf::PDFToolManager* toolManager, QObject* parent);

    struct WidgetInfo
    {
        pdf::PDFObjectReference widget;
        pdf::PDFInteger pageIndex = -1;
        QRectF rect;
        QString name;
        pdf::PDFFormFieldDesign::Type type = pdf::PDFFormFieldDesign::Type::Text;
    };

    enum class Alignment
    {
        Left,
        Right,
        Top,
        Bottom,
        CenterHorizontally,
        CenterVertically
    };

    enum class SizeMatch
    {
        Width,
        Height,
        Both
    };

    void setDocument(const pdf::PDFDocument* document);
    const pdf::PDFDocument* getDocument() const { return m_document; }

    /// Returns widgets of the page (cached for the current document)
    const std::vector<WidgetInfo>& getWidgets(pdf::PDFInteger pageIndex) const;

    /// Returns information about the widget
    std::optional<WidgetInfo> getWidget(pdf::PDFObjectReference widget) const;

    const std::vector<pdf::PDFObjectReference>& getSelection() const { return m_selection; }
    bool isSelected(pdf::PDFObjectReference widget) const;
    void setSelection(std::vector<pdf::PDFObjectReference> selection);
    void toggleSelection(pdf::PDFObjectReference widget);
    void clearSelection() { setSelection({}); }
    void selectAll(pdf::PDFInteger pageIndex);

    /// Creates a field. Returns the widget, the new field is selected.
    pdf::PDFObjectReference createField(const pdf::PDFFormFieldDesign& design);

    /// Creates fields at once (one step of undo). Returns the widgets.
    std::vector<pdf::PDFObjectReference> createFields(const std::vector<pdf::PDFFormFieldDesign>& designs);

    /// Moves selected widgets by the offset (in page coordinates)
    bool moveSelection(const QPointF& offset);

    /// Sets the rectangle of the widget
    bool setWidgetRectangle(pdf::PDFObjectReference widget, const QRectF& rect);

    /// Changes properties of the field of the widget
    bool updateField(pdf::PDFObjectReference widget, const pdf::PDFFormFieldDesign& design);

    /// Removes selected widgets
    bool deleteSelection();

    /// Creates copies of the selected widgets, copies are selected
    bool duplicateSelection(const QPointF& offset);

    /// Aligns the selected widgets to the first selected widget
    bool alignSelection(Alignment alignment);

    /// Sets the size of the selected widgets to the size of the first selected widget
    bool matchSelectionSize(SizeMatch match);

    bool isModificationAllowed() const { return isModificationAllowed(m_document); }

    /// Returns true, if the form fields of the document can be changed
    static bool isModificationAllowed(const pdf::PDFDocument* document);

    bool isOpenPropertiesAfterCreation() const { return m_openPropertiesAfterCreation; }
    void setOpenPropertiesAfterCreation(bool open) { m_openPropertiesAfterCreation = open; }

    /// Default design of the new fields of the type (properties of the last field
    /// created or changed in the dialog are remembered by the plugin)
    pdf::PDFFormFieldDesign getDefaultDesign(pdf::PDFFormFieldDesign::Type type) const;
    void setDefaultDesign(const pdf::PDFFormFieldDesign& design);

    /// Default size of a field created by a click
    static QSizeF getDefaultSize(pdf::PDFFormFieldDesign::Type type);

signals:
    void selectionChanged();

    /// Properties of the widget should be edited (double click, Enter, after creation)
    void propertiesRequested(pdf::PDFObjectReference widget);

    /// Context menu of the selection should be shown
    void contextMenuRequested(QPoint globalPosition);

private:
    bool modify(const std::function<bool(pdf::PDFDocumentBuilder*)>& function);
    void updateWidgetCache() const;

    pdf::PDFToolManager* m_toolManager;
    const pdf::PDFDocument* m_document = nullptr;
    std::vector<pdf::PDFObjectReference> m_selection;
    bool m_openPropertiesAfterCreation = true;
    std::map<pdf::PDFFormFieldDesign::Type, pdf::PDFFormFieldDesign> m_defaultDesigns;

    mutable bool m_widgetCacheValid = false;
    mutable std::map<pdf::PDFInteger, std::vector<WidgetInfo>> m_widgetCache;
};

/// Tool of the form designer. Without a field type it selects, moves and resizes
/// the fields; with a field type a new field is drawn by dragging a rectangle on
/// an empty place (or by a click, then the field has the default size). Existing
/// fields can be selected, moved and resized by all tools.
class FormDesignerTool : public pdf::PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = pdf::PDFWidgetTool;

public:
    explicit FormDesignerTool(pdf::PDFDrawWidgetProxy* proxy,
                              pdf::PDFToolManager* toolManager,
                              QAction* action,
                              std::optional<pdf::PDFFormFieldDesign::Type> createType,
                              FormDesignerController* controller,
                              QObject* parent);

    std::optional<pdf::PDFFormFieldDesign::Type> getCreateType() const { return m_createType; }

    /// Tool, which is activated after a field was created (the selection tool)
    void setSelectTool(FormDesignerTool* tool) { m_selectTool = tool; }

    virtual void drawPage(QPainter* painter, pdf::PDFInteger pageIndex,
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

protected:
    virtual void setActiveImpl(bool active) override;
    virtual void updateActions() override;

private:
    enum class Mode
    {
        None,
        Create,
        Move,
        Resize,
        RubberBand
    };

    /// Handles of the frame of the selected widget (0 = top left, clockwise in the device space)
    static constexpr int HANDLE_COUNT = 8;

    std::optional<FormDesignerController::WidgetInfo> hitTestWidget(pdf::PDFInteger pageIndex, const QPointF& pagePoint) const;
    int hitTestHandle(const QPoint& devicePoint, pdf::PDFObjectReference* widget) const;
    std::array<QPointF, HANDLE_COUNT> getHandles(const QRectF& deviceRect) const;
    QPointF mapToPage(pdf::PDFInteger pageIndex, const QPoint& devicePoint) const;
    QRectF getResizedRect() const;
    void finishCreation(QMouseEvent* event);

    pdf::PDFToolManager* m_toolManager;
    std::optional<pdf::PDFFormFieldDesign::Type> m_createType;
    FormDesignerController* m_controller;
    QPointer<FormDesignerTool> m_selectTool;

    Mode m_mode = Mode::None;
    pdf::PDFInteger m_pageIndex = -1;
    QPointF m_startPoint;
    QPointF m_currentPoint;
    QPoint m_startDevicePoint;
    bool m_dragged = false;
    pdf::PDFObjectReference m_resizedWidget;
    QRectF m_resizedRect;
    int m_handle = -1;
};

}   // namespace pdfplugin

#endif // FORMDESIGNERTOOL_H
