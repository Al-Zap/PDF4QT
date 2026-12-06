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


#include "pdfedittexttool.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfsecurityhandler.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QToolButton>

namespace pdf
{

PDFEditPageTextTool::PDFEditPageTextTool(PDFDrawWidgetProxy* proxy, PDFToolManager* toolManager, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_toolManager(toolManager)
{
    connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFEditPageTextTool::updateEditorGeometry);
    updateActions();
}

PDFEditPageTextTool::~PDFEditPageTextTool()
{
    if (m_editorFrame)
    {
        delete m_editorFrame.data();
    }
}

const PDFPageTextEditor* PDFEditPageTextTool::getPageTextEditor(PDFInteger pageIndex)
{
    const PDFDocument* document = getDocument();
    if (!document || pageIndex < 0 || pageIndex >= PDFInteger(document->getCatalog()->getPageCount()))
    {
        return nullptr;
    }

    if (!m_editor || m_editorDocument != document || m_editor->getPageIndex() != pageIndex)
    {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        m_editor = std::make_unique<PDFPageTextEditor>(document, pageIndex, getProxy()->getFontCache(), getProxy()->getIccProfileCache(), nullptr, getProxy()->getOptionalContentActivity());
        m_editorDocument = document;
        QApplication::restoreOverrideCursor();
    }

    return m_editor.get();
}

void PDFEditPageTextTool::drawPage(QPainter* painter,
                                   PDFInteger pageIndex,
                                   const PDFPrecompiledPage* compiledPage,
                                   PDFTextLayoutGetter& layoutGetter,
                                   const QTransform& pagePointToDevicePointMatrix,
                                   const PDFColorConvertor& convertor,
                                   QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(convertor);
    Q_UNUSED(errors);

    if (!m_editor || m_editorDocument != getDocument() || m_editor->getPageIndex() != pageIndex)
    {
        return;
    }

    const std::vector<PDFPageTextLine>& lines = m_editor->getLines();
    auto drawLine = [&](PDFInteger lineIndex, bool isEdited)
    {
        if (lineIndex < 0 || lineIndex >= PDFInteger(lines.size()))
        {
            return;
        }

        const PDFPageTextLine& line = lines[lineIndex];
        PDFInteger paragraphIndex = -1;
        QPolygonF polygon = pagePointToDevicePointMatrix.map(getEditedPolygon(lineIndex, &paragraphIndex));

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        if (line.isEditable)
        {
            QColor fillColor(0, 120, 215, isEdited ? 30 : 40);
            painter->setPen(QPen(QColor(0, 120, 215), 1.0));
            painter->setBrush(fillColor);
        }
        else
        {
            QPen pen(QColor(128, 128, 128), 1.0, Qt::DashLine);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
        }
        painter->drawPolygon(polygon);
        painter->restore();
    };

    if (m_editPageIndex == pageIndex)
    {
        drawLine(m_editLineIndex, true);
    }

    const bool isHoverEdited = m_hoverLineIndex == m_editLineIndex ||
                               (m_editParagraphIndex >= 0 && m_hoverLineIndex >= 0 && m_editor->getParagraphOfLine(size_t(m_hoverLineIndex)) == m_editParagraphIndex);
    if (m_hoverPageIndex == pageIndex && !isHoverEdited)
    {
        drawLine(m_hoverLineIndex, false);
    }
}

QPolygonF PDFEditPageTextTool::getEditedPolygon(PDFInteger lineIndex, PDFInteger* paragraphIndex) const
{
    *paragraphIndex = -1;
    const PDFPageTextLine& line = m_editor->getLines()[lineIndex];

    // Paragraph is highlighted as a whole, unless a single line of it is being edited
    if (lineIndex == m_editLineIndex && m_editParagraphIndex < 0)
    {
        return line.boundingPolygon;
    }

    const PDFInteger index = m_editor->getParagraphOfLine(size_t(lineIndex));
    if (index >= 0)
    {
        const PDFPageTextEditor::Paragraph& paragraph = m_editor->getParagraphs()[index];
        if (paragraph.lineIndices.size() > 1 && paragraph.isEditable && !(QApplication::keyboardModifiers() & Qt::AltModifier && lineIndex != m_editLineIndex))
        {
            *paragraphIndex = index;
            return paragraph.boundingPolygon;
        }
    }

    return line.boundingPolygon;
}

void PDFEditPageTextTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event->key() == Qt::Key_Escape && isEditing())
    {
        event->accept();
    }
}

void PDFEditPageTextTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event->key() == Qt::Key_Escape)
    {
        if (isEditing())
        {
            cancelEdit();
        }
        else
        {
            setActive(false);
        }
        event->accept();
        return;
    }

    event->ignore();
}

void PDFEditPageTextTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() != Qt::LeftButton)
    {
        event->ignore();
        return;
    }

    if (isEditing())
    {
        commitEdit();
    }

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    if (pageIndex >= 0)
    {
        if (const PDFPageTextEditor* editor = getPageTextEditor(pageIndex))
        {
            const PDFInteger lineIndex = editor->findLine(pagePoint, 1.0);
            if (lineIndex >= 0)
            {
                // Paragraph is edited as a whole, Alt + click edits a single line
                const PDFInteger paragraphIndex = editor->getParagraphOfLine(size_t(lineIndex));
                const bool isParagraph = paragraphIndex >= 0 &&
                                         editor->getParagraphs()[paragraphIndex].lineIndices.size() > 1 &&
                                         editor->getParagraphs()[paragraphIndex].isEditable &&
                                         !(event->modifiers() & Qt::AltModifier);
                if (isParagraph)
                {
                    beginParagraphEdit(pageIndex, paragraphIndex);
                }
                else
                {
                    beginEdit(pageIndex, lineIndex);
                }
                event->accept();
                return;
            }
        }
    }

    event->ignore();
}

void PDFEditPageTextTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->ignore();
}

void PDFEditPageTextTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    PDFInteger lineIndex = -1;
    if (pageIndex >= 0 && !(event->buttons() & Qt::LeftButton))
    {
        if (const PDFPageTextEditor* editor = getPageTextEditor(pageIndex))
        {
            lineIndex = editor->findLine(pagePoint, 1.0);
        }
    }

    setHover(lineIndex >= 0 ? pageIndex : -1, lineIndex);
    event->ignore();
}

void PDFEditPageTextTool::setHover(PDFInteger pageIndex, PDFInteger lineIndex)
{
    bool isEditable = false;
    if (lineIndex >= 0 && m_editor && m_editor->getPageIndex() == pageIndex)
    {
        const PDFPageTextLine& line = m_editor->getLines()[lineIndex];
        isEditable = line.isEditable;
        if (!isEditable && (m_hoverPageIndex != pageIndex || m_hoverLineIndex != lineIndex))
        {
            Q_EMIT messageDisplayRequest(tr("This text can't be edited: %1").arg(line.notEditableReason), 4000);
        }
    }

    if (isEditable)
    {
        setCursor(QCursor(Qt::IBeamCursor));
    }
    else
    {
        setCursor(QCursor(Qt::ArrowCursor));
    }

    if (m_hoverPageIndex != pageIndex || m_hoverLineIndex != lineIndex)
    {
        m_hoverPageIndex = pageIndex;
        m_hoverLineIndex = lineIndex;
        Q_EMIT getProxy()->repaintNeeded();
    }
}

bool PDFEditPageTextTool::isEditing() const
{
    return m_lineEdit || m_paragraphEdit;
}

void PDFEditPageTextTool::createEditorFrame(QWidget* editWidget, const QString& toolTip)
{
    QHBoxLayout* layout = new QHBoxLayout(m_editorFrame);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(1);

    editWidget->setToolTip(toolTip);
    layout->addWidget(editWidget, 1);

    QVBoxLayout* buttonsLayout = new QVBoxLayout();
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    buttonsLayout->setSpacing(1);
    QHBoxLayout* rowLayout = new QHBoxLayout();
    rowLayout->setContentsMargins(0, 0, 0, 0);
    rowLayout->setSpacing(1);
    buttonsLayout->addLayout(rowLayout);
    buttonsLayout->addStretch(1);
    layout->addLayout(buttonsLayout);

    auto createButton = [this, rowLayout](const QString& iconPath, const QString& text, const QString& buttonToolTip, PDFPageTextEditor::Alignment alignment)
    {
        QToolButton* button = new QToolButton(m_editorFrame);
        if (QFile::exists(iconPath))
        {
            button->setIcon(QIcon(iconPath));
        }
        else
        {
            button->setText(text);
        }
        button->setToolTip(buttonToolTip);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        connect(button, &QToolButton::clicked, this, [this, alignment]() { setAlignment(alignment); });
        rowLayout->addWidget(button);
        return button;
    };

    const bool isParagraph = m_paragraphEdit != nullptr;
    m_alignLeftButton = createButton(":/resources/pce-align-left.svg", tr("L"), isParagraph ? tr("Align the lines to the left") : tr("Keep the start of the line in place"), PDFPageTextEditor::Alignment::Left);
    m_alignCenterButton = createButton(":/resources/pce-align-h-center.svg", tr("C"), isParagraph ? tr("Center the lines") : tr("Keep the center of the line in place"), PDFPageTextEditor::Alignment::Center);
    m_alignRightButton = createButton(":/resources/pce-align-right.svg", tr("R"), isParagraph ? tr("Align the lines to the right") : tr("Keep the end of the line in place"), PDFPageTextEditor::Alignment::Right);
    m_alignLeftButton->setObjectName("pdfEditPageTextAlignLeft");
    m_alignCenterButton->setObjectName("pdfEditPageTextAlignCenter");
    m_alignRightButton->setObjectName("pdfEditPageTextAlignRight");
    updateAlignmentButtons();

    editWidget->installEventFilter(this);
}

bool PDFEditPageTextTool::beginEdit(PDFInteger pageIndex, PDFInteger lineIndex)
{
    if (isEditing())
    {
        commitEdit();
    }

    const PDFPageTextEditor* editor = getPageTextEditor(pageIndex);
    if (!editor || lineIndex < 0 || lineIndex >= PDFInteger(editor->getLines().size()))
    {
        return false;
    }

    const PDFPageTextLine& line = editor->getLines()[lineIndex];
    if (!line.isEditable)
    {
        Q_EMIT messageDisplayRequest(tr("This text can't be edited: %1").arg(line.notEditableReason), 5000);
        return false;
    }

    QWidget* parentWidget = getProxy()->getWidget()->getDrawWidget()->getWidget();

    m_editPageIndex = pageIndex;
    m_editLineIndex = lineIndex;
    m_editParagraphIndex = -1;

    m_editorFrame = new QFrame(parentWidget);
    m_editorFrame->setObjectName("pdfEditPageTextFrame");
    m_editorFrame->setFrameShape(QFrame::StyledPanel);
    m_editorFrame->setAutoFillBackground(true);

    m_lineEdit = new QLineEdit(m_editorFrame);
    m_lineEdit->setObjectName("pdfEditPageTextLineEdit");
    m_lineEdit->setText(line.text);
    createEditorFrame(m_lineEdit, tr("Font: %1. Enter writes the text into the page, Escape cancels the change.").arg(line.fontName));
    connect(m_lineEdit, &QLineEdit::returnPressed, this, [this]() { commitEdit(); });

    updateEditorGeometry();
    m_editorFrame->show();
    m_lineEdit->setFocus(Qt::MouseFocusReason);
    m_lineEdit->selectAll();

    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

bool PDFEditPageTextTool::beginParagraphEdit(PDFInteger pageIndex, PDFInteger paragraphIndex)
{
    if (isEditing())
    {
        commitEdit();
    }

    const PDFPageTextEditor* editor = getPageTextEditor(pageIndex);
    if (!editor || paragraphIndex < 0 || paragraphIndex >= PDFInteger(editor->getParagraphs().size()))
    {
        return false;
    }

    const PDFPageTextEditor::Paragraph& paragraph = editor->getParagraphs()[paragraphIndex];
    if (!paragraph.isEditable)
    {
        Q_EMIT messageDisplayRequest(tr("This text can't be edited: %1").arg(paragraph.notEditableReason), 5000);
        return false;
    }

    const PDFPageTextLine& firstLine = editor->getLines()[paragraph.lineIndices.front()];
    QWidget* parentWidget = getProxy()->getWidget()->getDrawWidget()->getWidget();

    m_editPageIndex = pageIndex;
    m_editLineIndex = PDFInteger(paragraph.lineIndices.front());
    m_editParagraphIndex = paragraphIndex;
    m_alignment = paragraph.alignment;

    m_editorFrame = new QFrame(parentWidget);
    m_editorFrame->setObjectName("pdfEditPageTextFrame");
    m_editorFrame->setFrameShape(QFrame::StyledPanel);
    m_editorFrame->setAutoFillBackground(true);

    m_paragraphEdit = new QPlainTextEdit(m_editorFrame);
    m_paragraphEdit->setObjectName("pdfEditPageTextParagraphEdit");
    m_paragraphEdit->setPlainText(paragraph.text);
    m_paragraphEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_paragraphEdit->setTabChangesFocus(true);
    createEditorFrame(m_paragraphEdit, tr("Font: %1. The text is wrapped in the width of the paragraph. Enter starts a new line, Ctrl + Enter or a click outside writes the text into the page, Escape cancels the change.").arg(firstLine.fontName));

    updateEditorGeometry();
    m_editorFrame->show();
    m_paragraphEdit->setFocus(Qt::MouseFocusReason);
    m_paragraphEdit->selectAll();

    Q_EMIT messageDisplayRequest(tr("Editing a paragraph of %1 lines. Ctrl + Enter writes the text, Escape cancels. Alt + click edits a single line.").arg(paragraph.lineIndices.size()), 6000);
    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void PDFEditPageTextTool::updateEditorGeometry()
{
    QWidget* editWidget = m_lineEdit ? static_cast<QWidget*>(m_lineEdit.data()) : static_cast<QWidget*>(m_paragraphEdit.data());
    if (!m_editorFrame || !editWidget || !m_editor || m_editor->getPageIndex() != m_editPageIndex)
    {
        return;
    }

    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* item = snapshot.getPageSnapshot(m_editPageIndex);
    if (!item || m_editLineIndex < 0 || m_editLineIndex >= PDFInteger(m_editor->getLines().size()))
    {
        m_editorFrame->hide();
        return;
    }

    const PDFPageTextLine& line = m_editor->getLines()[m_editLineIndex];
    QPolygonF polygon = line.boundingPolygon;
    if (m_paragraphEdit && m_editParagraphIndex >= 0 && m_editParagraphIndex < PDFInteger(m_editor->getParagraphs().size()))
    {
        polygon = m_editor->getParagraphs()[m_editParagraphIndex].boundingPolygon;
    }

    const QRectF rect = item->pageToDeviceMatrix.map(polygon).boundingRect();
    const QLineF heightLine = item->pageToDeviceMatrix.map(QLineF(line.baselineStart, line.baselineStart + QPointF(0.0, line.fontHeight)));
    const PDFReal pixelHeight = heightLine.length();

    QFont font = editWidget->font();
    if (line.isFixedPitch)
    {
        font.setFamilies({ "Courier New", "Courier", "DejaVu Sans Mono" });
        font.setStyleHint(QFont::Monospace);
    }
    else if (line.isSerif)
    {
        font.setFamilies({ "Times New Roman", "Times", "DejaVu Serif" });
        font.setStyleHint(QFont::Serif);
    }
    else
    {
        font.setFamilies({ "Arial", "Helvetica", "DejaVu Sans" });
        font.setStyleHint(QFont::SansSerif);
    }
    font.setBold(line.isBold);
    font.setItalic(line.isItalic);
    font.setPixelSize(qBound(8, qRound(pixelHeight * 0.85), 200));
    editWidget->setFont(font);

    QPalette palette = editWidget->palette();
    palette.setColor(QPalette::Text, line.color.isValid() ? line.color : QColor(Qt::black));
    palette.setColor(QPalette::Base, QColor(Qt::white));
    editWidget->setPalette(palette);

    const int buttonsWidth = m_alignLeftButton ? (m_alignLeftButton->sizeHint().width() + 1) * 3 : 0;
    const QFontMetrics metrics(font);
    QWidget* parentWidget = m_editorFrame->parentWidget();
    QRect geometry;

    if (m_lineEdit)
    {
        const int textWidth = metrics.horizontalAdvance(m_lineEdit->text() + QStringLiteral("MM"));
        const int width = qMax(qMax(int(rect.width()) + 16, textWidth + 12), 120) + buttonsWidth;
        const int height = qMax(int(rect.height()) + 6, m_lineEdit->sizeHint().height());
        geometry = QRect(int(rect.left()) - 4, int(rect.center().y() - height * 0.5), width, height);
    }
    else
    {
        // Editor of the paragraph covers the paragraph, it is at least
        // as high as the lines of the text (the text can be longer)
        const int width = qMax(int(rect.width()) + 16, 160) + buttonsWidth;
        const int lineCount = qMax(1, m_paragraphEdit->document()->blockCount()) + 1;
        const int textHeight = metrics.lineSpacing() * lineCount + 12;
        int height = qMax(int(rect.height()) + 12, qMin(textHeight, 600));
        if (parentWidget)
        {
            height = qMin(height, parentWidget->height());
        }
        geometry = QRect(int(rect.left()) - 6, int(rect.top()) - 6, width, height);
    }

    if (parentWidget)
    {
        // Keep the editor in the widget
        const QRect parentRect = parentWidget->rect();
        if (geometry.right() > parentRect.right())
        {
            geometry.moveRight(parentRect.right());
        }
        if (geometry.left() < parentRect.left())
        {
            geometry.moveLeft(parentRect.left());
        }
        if (geometry.bottom() > parentRect.bottom())
        {
            geometry.moveBottom(parentRect.bottom());
        }
        if (geometry.top() < parentRect.top())
        {
            geometry.moveTop(parentRect.top());
        }
    }
    m_editorFrame->setGeometry(geometry);
    m_editorFrame->show();
}

void PDFEditPageTextTool::setAlignment(PDFPageTextEditor::Alignment alignment)
{
    m_alignment = alignment;
    updateAlignmentButtons();

    if (m_lineEdit)
    {
        m_lineEdit->setFocus();
    }
    if (m_paragraphEdit)
    {
        m_paragraphEdit->setFocus();
    }
}

void PDFEditPageTextTool::updateAlignmentButtons()
{
    if (m_alignLeftButton)
    {
        m_alignLeftButton->setChecked(m_alignment == PDFPageTextEditor::Alignment::Left);
    }
    if (m_alignCenterButton)
    {
        m_alignCenterButton->setChecked(m_alignment == PDFPageTextEditor::Alignment::Center);
    }
    if (m_alignRightButton)
    {
        m_alignRightButton->setChecked(m_alignment == PDFPageTextEditor::Alignment::Right);
    }
}

bool PDFEditPageTextTool::eventFilter(QObject* watched, QEvent* event)
{
    if (watched && (watched == m_lineEdit || watched == m_paragraphEdit))
    {
        if (event->type() == QEvent::KeyPress)
        {
            QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_Escape)
            {
                cancelEdit();
                return true;
            }

            const bool isEnter = keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter;
            if (watched == m_paragraphEdit && isEnter && (keyEvent->modifiers() & Qt::ControlModifier))
            {
                commitEdit();
                return true;
            }
        }
        else if (event->type() == QEvent::ShortcutOverride)
        {
            // Keys typed into the editor (Delete, Ctrl+A, Ctrl+Z ...)
            // must not trigger the shortcuts of the main window
            event->accept();
            return false;
        }
        else if (event->type() == QEvent::FocusOut)
        {
            QFocusEvent* focusEvent = static_cast<QFocusEvent*>(event);
            const bool isPopup = focusEvent->reason() == Qt::PopupFocusReason || focusEvent->reason() == Qt::ActiveWindowFocusReason;
            QWidget* focusWidget = QApplication::focusWidget();
            const bool isInsideEditor = focusWidget && m_editorFrame && m_editorFrame->isAncestorOf(focusWidget);
            if (!isPopup && !isInsideEditor && !m_isCommitting)
            {
                // Clicked elsewhere - write the text (asynchronously, the focus change is in progress)
                QMetaObject::invokeMethod(this, [this]()
                {
                    QWidget* focusWidget = QApplication::focusWidget();
                    const bool hasFocus = focusWidget && m_editorFrame && (focusWidget == m_editorFrame || m_editorFrame->isAncestorOf(focusWidget));
                    if (isEditing() && !hasFocus)
                    {
                        commitEdit();
                    }
                }, Qt::QueuedConnection);
            }
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFEditPageTextTool::cancelEdit()
{
    if (m_editorFrame)
    {
        m_editorFrame->hide();
        m_editorFrame->deleteLater();
    }

    m_editorFrame = nullptr;
    m_lineEdit = nullptr;
    m_paragraphEdit = nullptr;
    m_editPageIndex = -1;
    m_editLineIndex = -1;
    m_editParagraphIndex = -1;

    if (PDFWidget* widget = getProxy()->getWidget())
    {
        widget->getDrawWidget()->getWidget()->setFocus();
    }

    Q_EMIT getProxy()->repaintNeeded();
}

bool PDFEditPageTextTool::commitEdit()
{
    if (!isEditing() || m_isCommitting)
    {
        return false;
    }

    PDFTemporaryValueChange guard(&m_isCommitting, true);

    const bool isParagraph = m_paragraphEdit != nullptr;
    const QString text = isParagraph ? m_paragraphEdit->toPlainText() : m_lineEdit->text();
    const PDFInteger pageIndex = m_editPageIndex;
    const PDFInteger lineIndex = m_editLineIndex;
    const PDFInteger paragraphIndex = m_editParagraphIndex;
    const PDFPageTextEditor::Alignment alignment = m_alignment;
    cancelEdit();

    const PDFPageTextEditor* editor = getPageTextEditor(pageIndex);
    if (!editor || lineIndex < 0 || lineIndex >= PDFInteger(editor->getLines().size()))
    {
        return false;
    }

    PDFPageTextEditor::Result result;
    if (isParagraph)
    {
        if (paragraphIndex < 0 || paragraphIndex >= PDFInteger(editor->getParagraphs().size()))
        {
            return false;
        }

        const PDFPageTextEditor::Paragraph& paragraph = editor->getParagraphs()[paragraphIndex];
        if (paragraph.text == text && paragraph.alignment == alignment)
        {
            return false;
        }

        // Alignment changed without a change of the text - the lines are reflowed
        result = editor->replaceParagraphText(size_t(paragraphIndex), text, alignment, paragraph.text == text ? paragraph.width : 0.0);
    }
    else
    {
        if (editor->getLines()[lineIndex].text == text)
        {
            return false;
        }

        result = editor->replaceLineText(size_t(lineIndex), text, alignment);
    }
    if (!result.success)
    {
        QMessageBox::warning(getProxy()->getWidget(), tr("Edit Text"), result.errorMessage);
        return false;
    }

    if (!result.document)
    {
        return false;
    }

    if (!result.fallbackLines.empty())
    {
        Q_EMIT messageDisplayRequest(isParagraph ? tr("The embedded font of the text doesn't contain the characters '%1', the paragraph is written by the font %2.").arg(result.missingCharacters, result.fallbackFontName)
                                                 : tr("The embedded font of the text doesn't contain the characters '%1', the line is written by the font %2.").arg(result.missingCharacters, result.fallbackFontName), 8000);
    }

    m_hoverPageIndex = -1;
    m_hoverLineIndex = -1;
    Q_EMIT m_toolManager->documentModified(PDFModifiedDocument(result.document, nullptr, result.flags));
    return true;
}

QLineEdit* PDFEditPageTextTool::getLineEdit() const
{
    return m_lineEdit;
}

QPlainTextEdit* PDFEditPageTextTool::getParagraphEdit() const
{
    return m_paragraphEdit;
}

void PDFEditPageTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        if (isEditing())
        {
            commitEdit();
        }

        m_hoverPageIndex = -1;
        m_hoverLineIndex = -1;
        m_editor.reset();
        m_editorDocument = nullptr;
        unsetCursor();
    }
    else
    {
        Q_EMIT messageDisplayRequest(tr("Click a line or a paragraph of text to change it. Enter (Ctrl + Enter in a paragraph) writes the text, Escape cancels, Alt + click edits a single line of a paragraph."), 6000);
    }
}

void PDFEditPageTextTool::updateActions()
{
    if (QAction* action = getAction())
    {
        const PDFDocument* document = getDocument();
        const bool isEnabled = document && document->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::Modify);
        action->setChecked(isActive());
        action->setEnabled(isEnabled);
    }
}

}   // namespace pdf
