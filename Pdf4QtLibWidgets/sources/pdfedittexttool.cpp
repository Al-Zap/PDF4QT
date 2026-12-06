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
        QPolygonF polygon = pagePointToDevicePointMatrix.map(line.boundingPolygon);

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

    if (m_hoverPageIndex == pageIndex && m_hoverLineIndex != m_editLineIndex)
    {
        drawLine(m_hoverLineIndex, false);
    }
}

void PDFEditPageTextTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event->key() == Qt::Key_Escape && m_lineEdit)
    {
        event->accept();
    }
}

void PDFEditPageTextTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event->key() == Qt::Key_Escape)
    {
        if (m_lineEdit)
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

    if (m_lineEdit)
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
                beginEdit(pageIndex, lineIndex);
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

bool PDFEditPageTextTool::beginEdit(PDFInteger pageIndex, PDFInteger lineIndex)
{
    if (m_lineEdit)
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

    m_editorFrame = new QFrame(parentWidget);
    m_editorFrame->setObjectName("pdfEditPageTextFrame");
    m_editorFrame->setFrameShape(QFrame::StyledPanel);
    m_editorFrame->setAutoFillBackground(true);

    QHBoxLayout* layout = new QHBoxLayout(m_editorFrame);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(1);

    m_lineEdit = new QLineEdit(m_editorFrame);
    m_lineEdit->setObjectName("pdfEditPageTextLineEdit");
    m_lineEdit->setText(line.text);
    m_lineEdit->setToolTip(tr("Font: %1. Enter writes the text into the page, Escape cancels the change.").arg(line.fontName));
    layout->addWidget(m_lineEdit, 1);

    auto createButton = [this, layout](const QString& iconPath, const QString& text, const QString& toolTip, PDFPageTextEditor::Alignment alignment)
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
        button->setToolTip(toolTip);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        connect(button, &QToolButton::clicked, this, [this, alignment]() { setAlignment(alignment); });
        layout->addWidget(button);
        return button;
    };

    m_alignLeftButton = createButton(":/resources/pce-align-left.svg", tr("L"), tr("Keep the start of the line in place"), PDFPageTextEditor::Alignment::Left);
    m_alignCenterButton = createButton(":/resources/pce-align-h-center.svg", tr("C"), tr("Keep the center of the line in place"), PDFPageTextEditor::Alignment::Center);
    m_alignRightButton = createButton(":/resources/pce-align-right.svg", tr("R"), tr("Keep the end of the line in place"), PDFPageTextEditor::Alignment::Right);
    m_alignLeftButton->setObjectName("pdfEditPageTextAlignLeft");
    m_alignCenterButton->setObjectName("pdfEditPageTextAlignCenter");
    m_alignRightButton->setObjectName("pdfEditPageTextAlignRight");
    updateAlignmentButtons();

    m_lineEdit->installEventFilter(this);
    connect(m_lineEdit, &QLineEdit::returnPressed, this, [this]() { commitEdit(); });

    updateEditorGeometry();
    m_editorFrame->show();
    m_lineEdit->setFocus(Qt::MouseFocusReason);
    m_lineEdit->selectAll();

    Q_EMIT getProxy()->repaintNeeded();
    return true;
}

void PDFEditPageTextTool::updateEditorGeometry()
{
    if (!m_editorFrame || !m_lineEdit || !m_editor || m_editor->getPageIndex() != m_editPageIndex)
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
    const QRectF rect = item->pageToDeviceMatrix.map(line.boundingPolygon).boundingRect();
    const QLineF heightLine = item->pageToDeviceMatrix.map(QLineF(line.baselineStart, line.baselineStart + QPointF(0.0, line.fontHeight)));
    const PDFReal pixelHeight = heightLine.length();

    QFont font = m_lineEdit->font();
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
    m_lineEdit->setFont(font);

    QPalette palette = m_lineEdit->palette();
    palette.setColor(QPalette::Text, line.color.isValid() ? line.color : QColor(Qt::black));
    palette.setColor(QPalette::Base, QColor(Qt::white));
    m_lineEdit->setPalette(palette);

    const int buttonsWidth = m_alignLeftButton ? (m_alignLeftButton->sizeHint().width() + 1) * 3 : 0;
    const QFontMetrics metrics(font);
    const int textWidth = metrics.horizontalAdvance(m_lineEdit->text() + QStringLiteral("MM"));
    const int width = qMax(qMax(int(rect.width()) + 16, textWidth + 12), 120) + buttonsWidth;
    const int height = qMax(int(rect.height()) + 6, m_lineEdit->sizeHint().height());

    QWidget* parentWidget = m_editorFrame->parentWidget();
    QRect geometry(int(rect.left()) - 4, int(rect.center().y() - height * 0.5), width, height);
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
    if (watched == m_lineEdit)
    {
        if (event->type() == QEvent::KeyPress)
        {
            QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_Escape)
            {
                cancelEdit();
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
                QMetaObject::invokeMethod(this, [this]() { if (m_lineEdit && !m_lineEdit->hasFocus()) { commitEdit(); } }, Qt::QueuedConnection);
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
    m_editPageIndex = -1;
    m_editLineIndex = -1;

    if (PDFWidget* widget = getProxy()->getWidget())
    {
        widget->getDrawWidget()->getWidget()->setFocus();
    }

    Q_EMIT getProxy()->repaintNeeded();
}

bool PDFEditPageTextTool::commitEdit()
{
    if (!m_lineEdit || m_isCommitting)
    {
        return false;
    }

    PDFTemporaryValueChange guard(&m_isCommitting, true);

    const QString text = m_lineEdit->text();
    const PDFInteger pageIndex = m_editPageIndex;
    const PDFInteger lineIndex = m_editLineIndex;
    const PDFPageTextEditor::Alignment alignment = m_alignment;
    cancelEdit();

    const PDFPageTextEditor* editor = getPageTextEditor(pageIndex);
    if (!editor || lineIndex < 0 || lineIndex >= PDFInteger(editor->getLines().size()))
    {
        return false;
    }

    if (editor->getLines()[lineIndex].text == text)
    {
        return false;
    }

    PDFPageTextEditor::Result result = editor->replaceLineText(size_t(lineIndex), text, alignment);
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
        Q_EMIT messageDisplayRequest(tr("The embedded font of the text doesn't contain the characters '%1', the line is written by the font %2.").arg(result.missingCharacters, result.fallbackFontName), 8000);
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

void PDFEditPageTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        if (m_lineEdit)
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
        Q_EMIT messageDisplayRequest(tr("Click a line of text to change it. Enter writes the text, Escape cancels."), 6000);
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
