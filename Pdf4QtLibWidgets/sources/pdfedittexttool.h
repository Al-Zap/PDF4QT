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


#ifndef PDFEDITTEXTTOOL_H
#define PDFEDITTEXTTOOL_H

#include "pdfwidgettool.h"
#include "pdfpagetextedit.h"

#include <QPointer>

#include <memory>

class QFrame;
class QLineEdit;
class QPlainTextEdit;
class QFontComboBox;
class QDoubleSpinBox;
class QToolButton;

namespace pdf
{

/// Tool for editing of the existing text of the page in place. Lines of text
/// under the mouse cursor are highlighted, a click on a line opens an editor
/// placed over the line, Enter (or a click outside of the editor) writes the new
/// text into the page, Escape cancels the change. The text keeps its font, size
/// and position (see PDFPageTextEditor).
///
/// A click on a line of a paragraph (lines wrapped onto the next line) opens
/// a multi-line editor of the whole paragraph, whose text is reflowed in the width
/// of the paragraph when it is written (Enter starts a new line, Ctrl + Enter or
/// a click outside writes the text). Alt + click edits the single line only.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFEditPageTextTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFEditPageTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);
    virtual ~PDFEditPageTextTool() override;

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
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    /// Starts editing of the line of the page (used by the tests too)
    /// \returns true, if the editor was opened
    bool beginEdit(PDFInteger pageIndex, PDFInteger lineIndex);

    /// Starts editing of the paragraph of the page (used by the tests too)
    /// \returns true, if the editor was opened
    bool beginParagraphEdit(PDFInteger pageIndex, PDFInteger paragraphIndex);

    /// Writes the text of the editor into the page
    /// \returns true, if the document was changed
    bool commitEdit();

    /// Closes the editor without a change
    void cancelEdit();

    virtual void commitPendingInput() override { commitEdit(); }
    virtual void discardPendingInput() override;

    /// Returns the editor of the line (or nullptr, if no line is being edited)
    QLineEdit* getLineEdit() const;

    /// Returns the editor of the paragraph (or nullptr, if no paragraph is being edited)
    QPlainTextEdit* getParagraphEdit() const;

    /// Returns the text editor of the page (analyzed on demand, nullptr for an invalid page)
    const PDFPageTextEditor* getPageTextEditor(PDFInteger pageIndex);

    /// Sets the alignment used for the next change
    void setAlignment(PDFPageTextEditor::Alignment alignment);
    PDFPageTextEditor::Alignment getAlignment() const { return m_alignment; }

protected:
    virtual void setActiveImpl(bool active) override;
    virtual void updateActions() override;

private:
    void updateEditorGeometry();
    void updateAlignmentButtons();
    void setHover(PDFInteger pageIndex, PDFInteger lineIndex);
    void createEditorFrame(QWidget* editWidget, const QString& toolTip);
    bool isEditing() const;
    QPolygonF getEditedPolygon(PDFInteger lineIndex, PDFInteger* paragraphIndex) const;
    bool eventFilter(QObject* watched, QEvent* event) override;

    PDFToolManager* m_toolManager;
    std::unique_ptr<PDFPageTextEditor> m_editor;
    const PDFDocument* m_editorDocument = nullptr;
    PDFInteger m_hoverPageIndex = -1;
    PDFInteger m_hoverLineIndex = -1;
    PDFInteger m_editPageIndex = -1;
    PDFInteger m_editLineIndex = -1;
    PDFInteger m_editParagraphIndex = -1;
    bool m_isCommitting = false;
    QString m_originalText;
    PDFPageTextEditor::Alignment m_alignment = PDFPageTextEditor::Alignment::Left;

    QPointer<QFrame> m_editorFrame;
    QPointer<QLineEdit> m_lineEdit;
    QPointer<QPlainTextEdit> m_paragraphEdit;
    QPointer<QToolButton> m_alignLeftButton;
    QPointer<QToolButton> m_alignCenterButton;
    QPointer<QToolButton> m_alignRightButton;
};

/// Tool for adding a new text into the page content. A click places the top left
/// corner of the text (the lines are not wrapped), a drag gives the width, in which
/// the lines are wrapped. The text is typed into an editor placed over the page,
/// with the font, size, style, color and alignment; Ctrl + Enter (or a click outside
/// of the editor) writes the text into the page, Escape cancels it. The font is
/// embedded as a subset (see PDFPageTextEditor::addTextBox), so the text can be
/// edited later by the Edit Text tool.
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFAddPageTextTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    explicit PDFAddPageTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent);
    virtual ~PDFAddPageTextTool() override;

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
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;

    /// Opens the editor of a new text (used by the tests too)
    /// \param pageIndex Page
    /// \param position Top left corner of the text in the page space
    /// \param width Width of the text in the points of the displayed page (0 - no wrapping)
    bool beginText(PDFInteger pageIndex, QPointF position, PDFReal width);

    /// Writes the text of the editor into the page
    /// \returns true, if the document was changed
    bool commitText();

    /// Closes the editor without a change
    void cancelText();

    virtual void commitPendingInput() override { commitText(); }
    virtual void discardPendingInput() override;

    /// Returns the editor of the text (or nullptr, if no text is being added)
    QPlainTextEdit* getTextEdit() const;

    /// Style of the new text (remembered for the next text)
    PDFPageTextEditor::TextBox getStyle() const { return m_style; }
    void setStyle(const PDFPageTextEditor::TextBox& style);

protected:
    virtual void setActiveImpl(bool active) override;
    virtual void updateActions() override;

private:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void updateEditorGeometry();
    void readStyleFromWidgets();
    QTransform getPageToDisplayMatrix(PDFInteger pageIndex) const;

    PDFToolManager* m_toolManager;
    PDFPageTextEditor::TextBox m_style;
    bool m_isCommitting = false;

    PDFInteger m_pageIndex = -1;
    QPointF m_position;
    PDFReal m_width = 0.0;

    // Drag of the width
    PDFInteger m_dragPageIndex = -1;
    QPointF m_dragStart;
    QPointF m_dragEnd;
    bool m_isDragging = false;

    QPointer<QFrame> m_editorFrame;
    QPointer<QPlainTextEdit> m_textEdit;
    QPointer<QFontComboBox> m_fontComboBox;
    QPointer<QDoubleSpinBox> m_sizeSpinBox;
    QPointer<QToolButton> m_boldButton;
    QPointer<QToolButton> m_italicButton;
    QPointer<QToolButton> m_colorButton;
    QPointer<QToolButton> m_alignLeftButton;
    QPointer<QToolButton> m_alignCenterButton;
    QPointer<QToolButton> m_alignRightButton;
};

}   // namespace pdf

#endif // PDFEDITTEXTTOOL_H
