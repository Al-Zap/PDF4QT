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

#include "pdfwidgettool.h"
#include "pdfdrawwidget.h"
#include "pdfcompiler.h"
#include "pdfwidgetutils.h"
#include "pdfpainterutils.h"
#include "pdfcms.h"
#include "pdfwidgetannotation.h"
#include "pdfprogress.h"
#include "pdfofficeexporter.h"
#include "pdfvectorsnapshot.h"

#include <QLabel>
#include <QAction>
#include <QCheckBox>
#include <QLineEdit>
#include <QGridLayout>
#include <QPushButton>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QAbstractSlider>
#include <QClipboard>
#include <QMimeData>
#include <QApplication>
#include <QStylePainter>
#include <QStyleOptionTitleBar>
#include <QVector2D>
#include <QTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPointer>
#include <QRegularExpression>
#include <QtMath>

#include <algorithm>
#include <cmath>

#include "pdfdbgheap.h"

namespace pdf
{

/// Filter of the events of the application, which is active, when a text is typed
/// into an editor of a tool. The buttons of the ribbon don't take the focus, so
/// a loss of the focus is not enough to know that another command is started.
class PDFWidgetToolPendingInputFilter : public QObject
{
public:
    explicit PDFWidgetToolPendingInputFilter(PDFWidgetTool* tool) :
        QObject(tool),
        m_tool(tool)
    {

    }

    void setEditor(QWidget* editor, QWidget* companion)
    {
        qApp->removeEventFilter(this);
        m_editor = editor;
        m_companion = editor ? companion : nullptr;

        if (editor)
        {
            qApp->installEventFilter(this);
        }
    }

    bool hasEditor() const { return m_editor; }

    virtual bool eventFilter(QObject* watched, QEvent* event) override
    {
        const bool isMousePress = event->type() == QEvent::MouseButtonPress && watched->isWidgetType();
        const bool isShortcut = event->type() == QEvent::Shortcut;

        if (m_editor && (isMousePress || isShortcut) && !isInputOfEditor(watched))
        {
            m_tool->commitPendingInput();
        }

        return false;
    }

private:
    bool isInputOfEditor(QObject* object) const
    {
        if (QApplication::activePopupWidget() || QApplication::activeModalWidget())
        {
            // Context menu of the editor, list of the fonts, color dialog ...
            return true;
        }

        if (qobject_cast<QAbstractSlider*>(object))
        {
            // Scrolling of the page doesn't start a command
            return true;
        }

        for (; object; object = object->parent())
        {
            if (object == m_editor || (m_companion && object == m_companion))
            {
                return true;
            }
        }

        return false;
    }

    PDFWidgetTool* m_tool;
    QPointer<QWidget> m_editor;
    QPointer<QWidget> m_companion;
};

PDFWidgetTool::PDFWidgetTool(PDFDrawWidgetProxy* proxy, QObject* parent) :
    BaseClass(parent),
    m_active(false),
    m_document(nullptr),
    m_action(nullptr),
    m_proxy(proxy)
{

}

PDFWidgetTool::PDFWidgetTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(parent),
    m_active(false),
    m_document(nullptr),
    m_action(action),
    m_proxy(proxy)
{
    updateActions();
}

PDFWidgetTool::~PDFWidgetTool()
{

}

bool PDFWidgetTool::acceptEditorShortcutOverride(QKeyEvent* event)
{
    // Ctrl + Alt is AltGr, which types characters on some keyboards
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    const bool isCommand = modifiers.testFlag(Qt::ControlModifier) && !modifiers.testFlag(Qt::AltModifier);
    const bool isCharacter = event->key() < Qt::Key_Escape;

    if (isCommand && isCharacter)
    {
        switch (event->key())
        {
            case Qt::Key_A:
            case Qt::Key_C:
            case Qt::Key_V:
            case Qt::Key_X:
            case Qt::Key_Y:
            case Qt::Key_Z:
                break;

            default:
                return false;
        }
    }

    event->accept();
    return true;
}

void PDFWidgetTool::setDocument(const PDFModifiedDocument& document)
{
    if (m_document != document)
    {
        // We must turn off the tool, if we are changing the document. We turn off tool,
        // only if whole document is being reset.
        if (document.hasReset())
        {
            // The text being typed belongs to the old document. It can't be written now,
            // because the new document would be replaced by the old one with the text.
            if (m_pendingInputFilter && m_pendingInputFilter->hasEditor() && document)
            {
                Q_EMIT messageDisplayRequest(tr("The document was changed by another command, the text being typed was not written."), 8000);
            }

            discardPendingInput();

            // A mode of the view (Pan) does not hold anything of the old document. If undo
            // or a page command stopped it, the next drag would move a markup.
            if (!isPersistentMode() || !document)
            {
                setActive(false);
            }
        }

        m_document = document;

        for (PDFWidgetTool* tool : m_toolStack)
        {
            tool->setDocument(document);
        }

        updateActions();
    }
}

void PDFWidgetTool::setActive(bool active)
{
    if (m_active != active)
    {
        m_active = active;

        if (active)
        {
            m_proxy->registerDrawInterface(this);
        }
        else
        {
            m_proxy->unregisterDrawInterface(this);
        }

        setActiveImpl(active);
        updateActions();

        Q_EMIT m_proxy->repaintNeeded();
        Q_EMIT toolActivityChanged(active);
    }
}

void PDFWidgetTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->shortcutOverrideEvent(widget, event);
    }
}

void PDFWidgetTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->keyPressEvent(widget, event);
    }
}

void PDFWidgetTool::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->keyReleaseEvent(widget, event);
    }
}

void PDFWidgetTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mousePressEvent(widget, event);
    }
}

void PDFWidgetTool::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mouseDoubleClickEvent(widget, event);
    }
}

void PDFWidgetTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mouseReleaseEvent(widget, event);
    }
}

void PDFWidgetTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->mouseMoveEvent(widget, event);
    }
}

void PDFWidgetTool::wheelEvent(QWidget* widget, QWheelEvent* event)
{
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        tool->wheelEvent(widget, event);
    }
}

const std::optional<QCursor>& PDFWidgetTool::getCursor() const
{
    // If we have active subtool, return its mouse cursor
    if (PDFWidgetTool* tool = getTopToolstackTool())
    {
        return tool->getCursor();
    }

    return m_cursor;
}

void PDFWidgetTool::setActiveImpl(bool active)
{
    for (PDFWidgetTool* tool : m_toolStack)
    {
        tool->setActive(active);
    }
}

void PDFWidgetTool::updateActions()
{
    if (m_action)
    {
        m_action->setChecked(isActive());
        m_action->setEnabled(m_document);
    }
}

PDFWidgetTool* PDFWidgetTool::getTopToolstackTool() const
{
    if (!m_toolStack.empty())
    {
        return m_toolStack.back();
    }

    return nullptr;
}

void PDFWidgetTool::drawCross(QPainter* painter, QRect rect, QPoint point, std::optional<int> markSize)
{
    QPoint hleft = point;
    QPoint hright = point;
    QPoint vtop = point;
    QPoint vbottom = point;

    if (markSize)
    {
        hleft.setX(hleft.x() - markSize.value());
        hright.setX(hright.x() + markSize.value());
        vtop.setY(vtop.y() - markSize.value());
        vbottom.setY(vbottom.y() + markSize.value());
    }
    else
    {
        hleft.setX(0);
        hright.setX(rect.width());
        vtop.setY(0);
        vbottom.setY(rect.height());
    }

    // Jakub Melka: The cross must stay visible regardless of the page background
    // color (white page, dark page via inverted colors, dark UI theme, etc.).
    // CompositionMode_Difference draws the inverse of whatever is underneath,
    // so a white pen is guaranteed to contrast with both light and dark content.
    painter->save();
    painter->setCompositionMode(QPainter::CompositionMode_Difference);
    painter->setPen(Qt::white);
    painter->drawLine(hleft, hright);
    painter->drawLine(vtop, vbottom);
    painter->restore();
}

void PDFWidgetTool::addTool(PDFWidgetTool* tool)
{
    tool->setActive(isActive());
    connect(tool, &PDFWidgetTool::messageDisplayRequest, this, &PDFWidgetTool::messageDisplayRequest);
    m_toolStack.push_back(tool);
}

void PDFWidgetTool::setPendingInputEditor(QWidget* editor, QWidget* companion)
{
    if (!m_pendingInputFilter)
    {
        if (!editor)
        {
            return;
        }

        m_pendingInputFilter = new PDFWidgetToolPendingInputFilter(this);
    }

    m_pendingInputFilter->setEditor(editor, companion);
}

void PDFWidgetTool::removeTool()
{
    disconnect(m_toolStack.back(), &PDFWidgetTool::messageDisplayRequest, this, &PDFWidgetTool::messageDisplayRequest);
    m_toolStack.back()->setActive(false);
    m_toolStack.pop_back();
}

void PDFFindTextToolDialog::paintEvent(QPaintEvent* event)
{
    QDialog::paintEvent(event);

    QStylePainter painter(this);

    // Dialog rectangle
    QRect rect = this->rect();
    const int titleBarHeight = style()->pixelMetric(QStyle::PM_TitleBarHeight);
    QRect titleBarRect = rect;
    titleBarRect.setHeight(titleBarHeight);

    QStyleOptionTitleBar titleOption;
    titleOption.initFrom(this);
    titleOption.text = windowTitle();
    titleOption.rect = titleBarRect;
    titleOption.titleBarState = windowState() | Qt::WindowActive;
    titleOption.titleBarFlags = Qt::Popup | Qt::CustomizeWindowHint | Qt::WindowTitleHint;
    painter.drawComplexControl(QStyle::CC_TitleBar, titleOption);

    QStyleOptionFrame frameOption;
    frameOption.initFrom(this);
    frameOption.rect = QRect(rect.x(), rect.y() + titleBarHeight, rect.width(), rect.height() - titleBarHeight);
    painter.drawPrimitive(QStyle::PE_Frame, frameOption);
}

PDFFindTextToolDialog::PDFFindTextToolDialog(PDFDrawWidgetProxy* proxy, QWidget* parent, Qt::WindowFlags f) :
    QDialog(parent, f),
    m_proxy(proxy)
{

}

bool PDFFindTextToolDialog::event(QEvent* event)
{
    switch (event->type())
    {
        case QEvent::Wheel:
        {
            PDFWidget* widget = m_proxy->getWidget();

            QWheelEvent* oldEvent = dynamic_cast<QWheelEvent*>(event);

            if (!rect().contains(oldEvent->position().toPoint(), false))
            {
                IDrawWidget* pdfDrawWidget = widget->getDrawWidget();
                QPointF position = pdfDrawWidget->getWidget()->mapFromGlobal(oldEvent->globalPosition());

                QWheelEvent wheelEvent(position, oldEvent->globalPosition(),
                                       oldEvent->pixelDelta(), oldEvent->angleDelta(), oldEvent->buttons(),
                                       oldEvent->modifiers(), oldEvent->phase(), oldEvent->isInverted(),
                                       oldEvent->source(), oldEvent->pointingDevice());
                return pdfDrawWidget->doEvent(&wheelEvent);
            }

            break;
        }

        case QEvent::KeyPress:
        {
            QKeyEvent* keyEvent = dynamic_cast<QKeyEvent*>(event);

            // Enter goes to the next result, Shift + Enter to the previous one (as in the browsers
            // and other PDF programs), the line edit leaves the Enter key to the dialog
            const Qt::KeyboardModifiers modifiers = keyEvent->modifiers() & ~Qt::KeypadModifier;
            if ((keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) && (modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier))
            {
                keyEvent->accept();
                Q_EMIT enterPressed(modifiers == Qt::ShiftModifier);
                return true;
            }
            break;
        }

        default:
            break;
    }

    return QDialog::event(event);
}

PDFFindTextTool::PDFFindTextTool(PDFDrawWidgetProxy* proxy, QAction* prevAction, QAction* nextAction, QObject* parent, QWidget* parentDialog) :
    BaseClass(proxy, parent),
    m_prevAction(prevAction),
    m_nextAction(nextAction),
    m_parentDialog(parentDialog),
    m_dialog(nullptr),
    m_caseSensitiveCheckBox(nullptr),
    m_wholeWordsCheckBox(nullptr),
    m_findTextEdit(nullptr),
    m_previousButton(nullptr),
    m_nextButton(nullptr),
    m_selectedResultIndex(0)
{
    PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
    connect(compiler, &PDFAsynchronousTextLayoutCompiler::textLayoutChanged, this, &PDFFindTextTool::performSearch);
    connect(m_prevAction, &QAction::triggered, this, &PDFFindTextTool::onActionPrevious);
    connect(m_nextAction, &QAction::triggered, this, &PDFFindTextTool::onActionNext);

    // Text is searched while it is typed (after a short pause)
    m_searchTimer = new QTimer(this);
    m_searchTimer->setSingleShot(true);
    m_searchTimer->setInterval(350);
    connect(m_searchTimer, &QTimer::timeout, this, &PDFFindTextTool::onSearchText);

    updateActions();
}

void PDFFindTextTool::drawPage(QPainter* painter,
                               PDFInteger pageIndex,
                               const PDFPrecompiledPage* compiledPage,
                               PDFTextLayoutGetter& layoutGetter,
                               const QTransform& pagePointToDevicePointMatrix,
                               const PDFColorConvertor& convertor,
                               QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(errors);

    const pdf::PDFTextSelection& textSelection = getTextSelection();
    pdf::PDFTextSelectionPainter textSelectionPainter(&textSelection);
    textSelectionPainter.draw(painter, pageIndex, layoutGetter, pagePointToDevicePointMatrix, convertor);
}

void PDFFindTextTool::clearResults()
{
    m_findResults.clear();
    m_selectedResultIndex = 0;
    m_textSelection.dirty();
    getProxy()->repaintNeeded();
}

void PDFFindTextTool::goToCurrentResult()
{
    PDFTextSelection textSelection = getTextSelectionSelectedResultOnly();
    if (!textSelection.isEmpty())
    {
        const PDFTextSelectionColoredItem& firstItem = *textSelection.begin();
        PDFTextLayoutGetter textLayoutGetter = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(firstItem.start.pageIndex);

        pdf::PDFTextSelectionPainter textSelectionPainter(&textSelection);
        QPainterPath painterPath = textSelectionPainter.prepareGeometry(firstItem.start.pageIndex, textLayoutGetter, QTransform(), nullptr);

        if (!painterPath.isEmpty())
        {
            getProxy()->goToPageAndEnsureVisible(firstItem.start.pageIndex, painterPath.boundingRect());

        }
    }
}

void PDFFindTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        Q_ASSERT(!m_dialog);

        // For find, we will need text layout
        getProxy()->getTextLayoutCompiler()->makeTextLayout();
        if (PDFProgress* progress = getProxy()->getProgress())
        {
            connect(progress, &PDFProgress::progressStep, this, &PDFFindTextTool::onProgressStep, Qt::UniqueConnection);
        }

        // Create dialog
        m_dialog = new PDFFindTextToolDialog(getProxy(), m_parentDialog, Qt::Popup);
        m_dialog->setWindowTitle(tr("Find"));

        QGridLayout* layout = new QGridLayout(m_dialog);
        m_dialog->setLayout(layout);

        // Jakub Melka: we will create following widgets:
        //  - text with label
        //  - line edit, where user can enter search text
        //  - 2 checkbox for settings
        //  - 2 push buttons (previous/next)

        m_findTextEdit = new QLineEdit(m_dialog);
        m_findTextEdit->setObjectName("findTextEdit");
        m_findTextEdit->setClearButtonEnabled(true);
        m_findTextEdit->setPlaceholderText(tr("Type to search, Enter for the next result"));
        m_caseSensitiveCheckBox = new QCheckBox(tr("Case sensitive"), m_dialog);
        m_wholeWordsCheckBox = new QCheckBox(tr("Whole words only"), m_dialog);
        m_previousButton = new QPushButton(tr("Previous"), m_dialog);
        m_nextButton = new QPushButton(tr("Next"), m_dialog);
        m_showAllButton = new QPushButton(tr("List All Results"), m_dialog);
        m_showAllButton->setObjectName("findShowAllButton");
        m_showAllButton->setToolTip(tr("Shows all results with their pages and context in the Advanced Find panel"));
        m_statusLabel = new QLabel(m_dialog);
        m_statusLabel->setObjectName("findStatusLabel");
        m_statusLabel->setMinimumWidth(m_statusLabel->fontMetrics().horizontalAdvance(QString(36, QChar('M'))) / 2);

        m_findTextEdit->setText(m_savedText);
        m_caseSensitiveCheckBox->setChecked(m_savedIsCaseSensitive);
        m_wholeWordsCheckBox->setChecked(m_savedIsWholeWords);

        m_previousButton->setDefault(false);
        m_previousButton->setAutoDefault(false);
        m_nextButton->setDefault(false);
        m_nextButton->setAutoDefault(false);
        m_showAllButton->setAutoDefault(false);

        m_previousButton->setShortcut(m_prevAction->shortcut());
        m_nextButton->setShortcut(m_nextAction->shortcut());

        connect(m_previousButton, &QPushButton::clicked, m_prevAction, &QAction::trigger);
        connect(m_nextButton, &QPushButton::clicked, m_nextAction, &QAction::trigger);
        connect(m_findTextEdit, &QLineEdit::textEdited, m_searchTimer, qOverload<>(&QTimer::start));
        connect(m_caseSensitiveCheckBox, &QCheckBox::clicked, this, &PDFFindTextTool::onSearchText);
        connect(m_wholeWordsCheckBox, &QCheckBox::clicked, this, &PDFFindTextTool::onSearchText);
        connect(m_dialog, &PDFFindTextToolDialog::enterPressed, this, &PDFFindTextTool::onEnterPressed);
        connect(m_showAllButton, &QPushButton::clicked, this, [this]()
        {
            Q_EMIT showAllResultsRequested(m_findTextEdit->text(), m_caseSensitiveCheckBox->isChecked(), m_wholeWordsCheckBox->isChecked());
        });

        QMargins margins = layout->contentsMargins();
        margins.setTop(margins.top() + m_dialog->style()->pixelMetric(QStyle::PM_TitleBarHeight));
        layout->setContentsMargins(margins);

        layout->addWidget(new QLabel(tr("Search text"), m_dialog), 0, 0, 1, -1, Qt::AlignLeft);
        layout->addWidget(m_findTextEdit, 1, 0, 1, -1);
        layout->addWidget(m_caseSensitiveCheckBox, 2, 0, 1, -1, Qt::AlignLeft);
        layout->addWidget(m_wholeWordsCheckBox, 3, 0, 1, -1, Qt::AlignLeft);
        layout->addWidget(m_previousButton, 4, 0);
        layout->addWidget(m_nextButton, 4, 1);
        layout->addWidget(m_showAllButton, 5, 0, 1, -1);
        layout->addWidget(m_statusLabel, 6, 0, 1, -1, Qt::AlignLeft);
        m_dialog->setFixedSize(m_dialog->sizeHint());

        PDFWidget* widget = getProxy()->getWidget();
        QPoint topRight = widget->mapToGlobal(widget->rect().topRight());
        QPoint topRightParent = m_parentDialog->mapFromGlobal(topRight);

        m_dialog->show();
        m_dialog->move(topRightParent - QPoint(m_dialog->width() * 1.1, 0));
        m_dialog->setFocus();
        m_findTextEdit->setFocus();
        m_findTextEdit->selectAll();
        connect(m_dialog, &QDialog::rejected, this, &PDFFindTextTool::onDialogRejected);

        onSearchText();
    }
    else
    {
        Q_ASSERT(m_dialog);

        m_savedText = m_findTextEdit->text();
        m_savedIsCaseSensitive = m_caseSensitiveCheckBox->isChecked();
        m_savedIsWholeWords = m_wholeWordsCheckBox->isChecked();

        m_searchTimer->stop();
        m_dialog->deleteLater();
        m_dialog = nullptr;
        m_caseSensitiveCheckBox = nullptr;
        m_wholeWordsCheckBox = nullptr;
        m_findTextEdit = nullptr;
        m_previousButton = nullptr;
        m_nextButton = nullptr;
        m_showAllButton = nullptr;
        m_statusLabel = nullptr;

        m_parameters = SearchParameters();
        clearResults();
    }
}

bool PDFFindTextTool::isSearchChanged() const
{
    return m_parameters.phrase != m_findTextEdit->text() ||
           m_parameters.isCaseSensitive != m_caseSensitiveCheckBox->isChecked() ||
           m_parameters.isWholeWordsOnly != m_wholeWordsCheckBox->isChecked();
}

void PDFFindTextTool::onEnterPressed(bool backwards)
{
    if (!isActive())
    {
        return;
    }

    // Typed text, which was not searched yet, is searched now (the view goes
    // to the first result at or after the current page, when the search ends)
    if (m_searchTimer->isActive() || isSearchChanged())
    {
        m_searchTimer->stop();
        onSearchText();
        return;
    }

    if (backwards)
    {
        onActionPrevious();
    }
    else
    {
        onActionNext();
    }
}

void PDFFindTextTool::onProgressStep(int percentage)
{
    PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
    if (m_statusLabel && compiler->isTextLayoutRunning())
    {
        m_indexingPercentage = percentage;
        updateStatus();
    }
}

void PDFFindTextTool::updateStatus()
{
    if (!m_statusLabel)
    {
        return;
    }

    QString text;
    PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
    if (!m_parameters.phrase.isEmpty())
    {
        if (!m_parameters.isSearchFinished)
        {
            text = compiler->isTextLayoutRunning() ? tr("Reading the text of the pages... %1 %").arg(m_indexingPercentage) : tr("Searching...");
        }
        else if (m_findResults.empty())
        {
            text = tr("No results");
        }
        else
        {
            const pdf::PDFFindResult& result = m_findResults[m_selectedResultIndex];
            const PDFInteger pageIndex = !result.textSelectionItems.empty() ? result.textSelectionItems.front().first.pageIndex : -1;
            text = tr("Result %1 of %2, page %3").arg(m_selectedResultIndex + 1).arg(m_findResults.size()).arg(pageIndex + 1);
        }
    }

    m_statusLabel->setText(text);
    m_showAllButton->setEnabled(!m_findTextEdit->text().isEmpty());
}

void PDFFindTextTool::onSearchText()
{
    if (!isActive())
    {
        return;
    }

    m_searchTimer->stop();
    if (!isSearchChanged() && m_parameters.isSearchFinished && !m_parameters.phrase.isEmpty())
    {
        // Nothing has changed, the results are kept (and the current result too)
        return;
    }

    m_indexingPercentage = 0;
    m_parameters.phrase = m_findTextEdit->text();
    m_parameters.isCaseSensitive = m_caseSensitiveCheckBox->isChecked();
    m_parameters.isWholeWordsOnly = m_wholeWordsCheckBox->isChecked();
    m_parameters.isSearchFinished = m_parameters.phrase.isEmpty();

    clearResults();
    updateResultsUI();

    if (m_parameters.isSearchFinished)
    {
        // We have nothing to search for
        return;
    }

    pdf::PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
    if (compiler->isTextLayoutReady())
    {
        performSearch();
    }
    else
    {
        compiler->makeTextLayout();
    }
}

void PDFFindTextTool::onActionFirst()
{
    if (!m_findResults.empty())
    {
        setCurrentResultIndex(0);
    }
}

void PDFFindTextTool::onActionLast()
{
    if (!m_findResults.empty())
    {
        setCurrentResultIndex(m_findResults.size() - 1);
    }
}

void PDFFindTextTool::onActionPrevious()
{
    if (!m_findResults.empty())
    {
        setCurrentResultIndex(m_selectedResultIndex == 0 ? m_findResults.size() - 1 : m_selectedResultIndex - 1);
    }
}

void PDFFindTextTool::onActionNext()
{
    if (!m_findResults.empty())
    {
        setCurrentResultIndex((m_selectedResultIndex + 1) % m_findResults.size());
    }
}

void PDFFindTextTool::setCurrentResultIndex(size_t index)
{
    if (!m_findResults.empty())
    {
        m_selectedResultIndex = index;
        m_textSelection.dirty();
        getProxy()->repaintNeeded();
        goToCurrentResult();
        updateTitle();
        updateStatus();
    }
}

void PDFFindTextTool::onDialogRejected()
{
    setActive(false);
}

void PDFFindTextTool::performSearch()
{
    if (m_parameters.isSearchFinished)
    {
        return;
    }

    clearResults();

    if (m_parameters.phrase.isEmpty())
    {
        m_parameters.isSearchFinished = true;
        return;
    }

    PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
    if (!compiler->isTextLayoutReady())
    {
        // Text layout is not ready yet, the search is performed, when it is
        return;
    }

    m_parameters.isSearchFinished = true;

    // Prepare string to search
    QString expression = m_parameters.phrase;

    bool useRegularExpression = false;
    if (m_parameters.isWholeWordsOnly)
    {
        expression = pdf::PDFTextFlow::createWholeWordsExpression(QRegularExpression::escape(expression));
        useRegularExpression = true;
    }

    // Words divided by a soft hyphen at the end of the line are found as one word
    const pdf::PDFTextFlow::FlowFlags flowFlags(pdf::PDFTextFlow::SeparateBlocks | pdf::PDFTextFlow::RemoveSoftHyphen | pdf::PDFTextFlow::ExpandLigatures);

    const pdf::PDFTextLayoutStorage* textLayoutStorage = compiler->getTextLayoutStorage();
    if (!useRegularExpression)
    {
        // Use simple text search
        Qt::CaseSensitivity caseSensitivity = m_parameters.isCaseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
        m_findResults = textLayoutStorage->find(expression, caseSensitivity, flowFlags);
    }
    else
    {
        // Use regular expression search
        QRegularExpression::PatternOptions patternOptions = QRegularExpression::UseUnicodePropertiesOption;
        if (!m_parameters.isCaseSensitive)
        {
            patternOptions |= QRegularExpression::CaseInsensitiveOption;
        }

        QRegularExpression regularExpression(expression, patternOptions);
        m_findResults = textLayoutStorage->find(regularExpression, flowFlags);
    }

    std::sort(m_findResults.begin(), m_findResults.end());
    m_selectedResultIndex = 0;
    m_textSelection.dirty();
    getProxy()->repaintNeeded();

    updateResultsUI();

    // The view goes to the first result at or after the current page (it stays,
    // when the result is visible), so the user sees the found text immediately
    if (!m_findResults.empty())
    {
        PDFInteger currentPageIndex = 0;
        std::vector<PDFInteger> currentPages = getProxy()->getWidget()->getDrawWidget()->getCurrentPages();
        if (!currentPages.empty())
        {
            currentPageIndex = *std::min_element(currentPages.cbegin(), currentPages.cend());
        }

        size_t index = 0;
        for (size_t i = 0; i < m_findResults.size(); ++i)
        {
            const pdf::PDFFindResult& result = m_findResults[i];
            if (!result.textSelectionItems.empty() && result.textSelectionItems.front().first.pageIndex >= currentPageIndex)
            {
                index = i;
                break;
            }
        }

        setCurrentResultIndex(index);
    }
}

void PDFFindTextTool::updateActions()
{
    BaseClass::updateActions();

    const bool isActive = this->isActive();
    const bool hasResults = !m_findResults.empty();
    const bool enablePrevious = isActive && hasResults;
    const bool enableNext = isActive && hasResults;

    m_prevAction->setEnabled(enablePrevious);
    m_nextAction->setEnabled(enableNext);
}

void PDFFindTextTool::updateResultsUI()
{
    m_selectedResultIndex = qBound(size_t(0), m_selectedResultIndex, m_findResults.empty() ? size_t(0) : m_findResults.size() - 1);

    updateActions();
    updateTitle();
    updateStatus();
}

void PDFFindTextTool::updateTitle()
{
    if (!m_dialog)
    {
        return;
    }

    if (m_findResults.empty())
    {
        m_dialog->setWindowTitle(tr("Find"));
    }
    else
    {
        m_dialog->setWindowTitle(tr("Find (%1/%2)").arg(m_selectedResultIndex + 1).arg(m_findResults.size()));
    }

    m_dialog->update();
}

PDFTextSelection PDFFindTextTool::getTextSelectionImpl() const
{
    pdf::PDFTextSelection result;

    for (size_t i = 0; i < m_findResults.size(); ++i)
    {
        const pdf::PDFFindResult& findResult = m_findResults[i];

        QColor color(Qt::blue);
        if (i == m_selectedResultIndex)
        {
            color = QColor(Qt::yellow);
        }

        result.addItems(findResult.textSelectionItems, color);
    }
    result.build();

    return result;
}

PDFTextSelection PDFFindTextTool::getTextSelectionSelectedResultOnly() const
{
    pdf::PDFTextSelection result;

    if (m_selectedResultIndex < m_findResults.size())
    {
        const pdf::PDFFindResult& findResult = m_findResults[m_selectedResultIndex];
        result.addItems(findResult.textSelectionItems, Qt::transparent);
    }
    result.build();

    return result;
}

PDFSelectTextTool::PDFSelectTextTool(PDFDrawWidgetProxy* proxy, QAction* action, QAction* copyTextAction, QAction* selectAllAction, QAction* deselectAction, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_copyTextAction(copyTextAction),
    m_selectAllAction(selectAllAction),
    m_deselectAction(deselectAction),
    m_isCursorOverText(false)
{
    connect(copyTextAction, &QAction::triggered, this, &PDFSelectTextTool::onActionCopyText);
    connect(selectAllAction, &QAction::triggered, this, &PDFSelectTextTool::onActionSelectAll);
    connect(deselectAction, &QAction::triggered, this, &PDFSelectTextTool::onActionDeselect);
    connect(getProxy()->getTextLayoutCompiler(), &PDFAsynchronousTextLayoutCompiler::textLayoutChanged, this, &PDFSelectTextTool::onTextLayoutChanged);

    updateActions();
}

void PDFSelectTextTool::drawPage(QPainter* painter,
                                 PDFInteger pageIndex,
                                 const PDFPrecompiledPage* compiledPage,
                                 PDFTextLayoutGetter& layoutGetter,
                                 const QTransform& pagePointToDevicePointMatrix,
                                 const PDFColorConvertor& convertor,
                                 QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(errors);

    pdf::PDFTextSelectionPainter textSelectionPainter(&m_textSelection);
    textSelectionPainter.draw(painter, pageIndex, layoutGetter, pagePointToDevicePointMatrix, convertor);
}

void PDFSelectTextTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex != -1)
        {
            m_selectionInfo.pageIndex = pageIndex;
            m_selectionInfo.selectionStartPoint = pagePoint;
            event->accept();
        }
        else
        {
            m_selectionInfo = SelectionInfo();
        }

        m_isSelectAllRequested = false;
        setSelection(pdf::PDFTextSelection());
        updateCursor();
    }
}

void PDFSelectTextTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::LeftButton)
    {
        if (m_selectionInfo.pageIndex != -1)
        {
            QPointF pagePoint;
            const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);

            if (m_selectionInfo.pageIndex == pageIndex)
            {
                // Jakub Melka: handle the selection
                PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
                setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint));
            }
            else
            {
                setSelection(pdf::PDFTextSelection());
            }

            m_selectionInfo = SelectionInfo();
            event->accept();
            updateCursor();
        }
    }
}

void PDFSelectTextTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    // We must make text layout. This is fast, because text layout is being
    // created only, if it doesn't exist. This function is also called only,
    // if tool is active.
    getProxy()->getTextLayoutCompiler()->makeTextLayout();

    QPointF pagePoint;
    const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
    PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
    m_isCursorOverText = textLayout.isHoveringOverTextBlock(pagePoint);

    if (m_selectionInfo.pageIndex != -1)
    {
        if (m_selectionInfo.pageIndex == pageIndex)
        {
            // Jakub Melka: handle the selection
            setSelection(textLayout.createTextSelection(pageIndex, m_selectionInfo.selectionStartPoint, pagePoint));
        }
        else
        {
            setSelection(pdf::PDFTextSelection());
        }

        event->accept();
    }

    updateCursor();
}

void PDFSelectTextTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        pdf::PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
        if (!compiler->isTextLayoutReady())
        {
            compiler->makeTextLayout();
        }
    }
    else
    {
        // Just clear the text selection
        m_isSelectAllRequested = false;
        setSelection(PDFTextSelection());
    }
}

void PDFSelectTextTool::updateActions()
{
    BaseClass::updateActions();

    const bool isActive = this->isActive();
    const bool hasSelection = !m_textSelection.isEmpty();
    m_selectAllAction->setEnabled(isActive);
    m_deselectAction->setEnabled(isActive && hasSelection);
    m_copyTextAction->setEnabled(isActive && hasSelection);
}

void PDFSelectTextTool::updateCursor()
{
    if (isActive())
    {
        if (m_isCursorOverText)
        {
            setCursor(QCursor(Qt::IBeamCursor));
        }
        else
        {
            setCursor(QCursor(Qt::ArrowCursor));
        }
    }
}

QString PDFSelectTextTool::getSelectedText(const std::vector<PDFInteger>& pageIndices) const
{
    if (m_textSelection.isEmpty() || !getDocument())
    {
        return QString();
    }

    // Jakub Melka: we must obey document permissions
    if (!getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent))
    {
        return QString();
    }

    QStringList result;

    auto it = m_textSelection.begin();
    auto itEnd = m_textSelection.nextPageRange(it);
    while (it != m_textSelection.end())
    {
        const PDFInteger pageIndex = it->start.pageIndex;

        // Jakub Melka: text can be selected on a page, which the caller is not
        // interested in - for example the user has scrolled away from the page
        // with the selected text
        if (pageIndices.empty() || std::find(pageIndices.cbegin(), pageIndices.cend(), pageIndex) != pageIndices.cend())
        {
            PDFTextLayout textLayout = getProxy()->getTextLayoutCompiler()->getTextLayoutLazy(pageIndex);
            result << textLayout.getTextFromSelection(it, itEnd, pageIndex);
        }

        it = itEnd;
        itEnd = m_textSelection.nextPageRange(it);
    }

    return result.join("\n\n");
}

void PDFSelectTextTool::onActionCopyText()
{
    if (isActive())
    {
        QString text = getSelectedText();
        if (!text.isEmpty())
        {
            QApplication::clipboard()->setText(text, QClipboard::Clipboard);
        }
    }
}

void PDFSelectTextTool::onActionSelectAll()
{
    if (isActive())
    {
        // The text of a large document is being read for a while after it is opened,
        // everything is selected, when the text is ready
        PDFAsynchronousTextLayoutCompiler* compiler = getProxy()->getTextLayoutCompiler();
        m_isSelectAllRequested = !compiler->isTextLayoutReady();

        if (m_isSelectAllRequested)
        {
            compiler->makeTextLayout();
        }
        else
        {
            setSelection(compiler->getTextSelectionAll(Qt::yellow));
        }
    }
}

void PDFSelectTextTool::onTextLayoutChanged()
{
    if (m_isSelectAllRequested)
    {
        onActionSelectAll();
    }
}

void PDFSelectTextTool::onActionDeselect()
{
    if (isActive())
    {
        m_isSelectAllRequested = false;
        setSelection(pdf::PDFTextSelection());
    }
}

void PDFSelectTextTool::setSelection(PDFTextSelection&& textSelection)
{
    if (m_textSelection != textSelection)
    {
        m_textSelection = qMove(textSelection);
        getProxy()->repaintNeeded();
        updateActions();
    }
}

PDFToolManager::PDFToolManager(PDFDrawWidgetProxy* proxy, Actions actions, QObject* parent, QWidget* parentDialog) :
    BaseClass(parent),
    m_predefinedTools()
{
    auto pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    auto pickPageTool = new PDFPickTool(proxy, PDFPickTool::Mode::Pages, this);
    m_predefinedTools[PickRectangleTool] = pickTool;
    m_predefinedTools[PickPageTool] = pickPageTool;
    m_predefinedTools[FindTextTool] = new PDFFindTextTool(proxy, actions.findPrevAction, actions.findNextAction, this, parentDialog);
    m_predefinedTools[SelectTextTool] = new PDFSelectTextTool(proxy, actions.selectTextToolAction, actions.copyTextAction, actions.selectAllAction, actions.deselectAction, this);
    m_predefinedTools[SelectTableTool] = new PDFSelectTableTool(proxy, actions.selectTableToolAction, this);
    m_predefinedTools[MagnifierTool] = new PDFMagnifierTool(proxy, actions.magnifierAction, this);
    m_predefinedTools[ScreenshotTool] = new PDFScreenshotTool(proxy, actions.screenshotToolAction, this);
    m_predefinedTools[ExtractImageTool] = new PDFExtractImageTool(proxy, actions.extractImageAction, this);
    m_predefinedTools[ZoomBoxTool] = new PDFZoomBoxTool(proxy, actions.zoomBoxAction, this);
    m_predefinedTools[PanTool] = new PDFPanTool(proxy, actions.panAction, this);

    for (PDFWidgetTool* tool : m_predefinedTools)
    {
        addTool(tool);
    }

    connect(pickTool, &PDFPickTool::rectanglePicked, this, &PDFToolManager::onRectanglePicked);
    connect(pickPageTool, &PDFPickTool::pagePicked, this, &PDFToolManager::onPagePicked);
}

void PDFToolManager::addTool(PDFWidgetTool* tool)
{
    m_tools.insert(tool);
    connect(tool, &PDFWidgetTool::messageDisplayRequest, this, &PDFToolManager::messageDisplayRequest);

    if (QAction* action = tool->getAction())
    {
        m_actionsToTools[action] = tool;
        connect(action, &QAction::triggered, this, &PDFToolManager::onToolActionTriggered);
    }

    connect(tool, &PDFWidgetTool::toolActivityChanged, this, &PDFToolManager::onToolActivityChanged);
}

void PDFToolManager::pickRectangle(std::function<void (PDFInteger, QRectF)> callback)
{
    setActiveTool(nullptr);
    m_pickRectangleCallback = callback;
    setActiveTool(m_predefinedTools[PickRectangleTool]);
}

void PDFToolManager::pickPage(std::function<void (PDFInteger)> callback)
{
    setActiveTool(nullptr);
    m_pickPageCallback = callback;
    setActiveTool(m_predefinedTools[PickPageTool]);
}

void PDFToolManager::setDocument(const PDFModifiedDocument& document)
{
    if (!document)
    {
        // The document is closed, there is nothing to pan after the active tool
        m_isPanRestored = false;
    }

    for (PDFWidgetTool* tool : m_tools)
    {
        tool->setDocument(document);
    }
}

void PDFToolManager::commitPendingInput()
{
    for (PDFWidgetTool* tool : m_tools)
    {
        tool->commitPendingInput();
    }
}

void PDFToolManager::setActiveTool(PDFWidgetTool* tool)
{
    PDFWidgetTool* activeTool = getActiveTool();

    // The flag is cleared first, Pan does not start between the two tools
    const bool isPanRestored = isPanContinuedAfter(tool, activeTool);
    m_isPanRestored = false;

    if (activeTool && activeTool != tool)
    {
        activeTool->setActive(false);
    }

    Q_ASSERT(!getActiveTool() || getActiveTool() == tool);

    if (tool)
    {
        tool->setActive(true);
    }

    m_isPanRestored = isPanRestored;
}

bool PDFToolManager::isPanContinuedAfter(const PDFWidgetTool* tool, const PDFWidgetTool* activeTool) const
{
    if (!tool || !activeTool)
    {
        return false;
    }

    auto isViewTool = [this](const PDFWidgetTool* testedTool)
    {
        return testedTool == m_predefinedTools[ZoomBoxTool] ||
               testedTool == m_predefinedTools[FindTextTool] ||
               testedTool == m_predefinedTools[MagnifierTool];
    };

    return isViewTool(tool) && (activeTool == m_predefinedTools[PanTool] || (isViewTool(activeTool) && m_isPanRestored));
}

bool PDFToolManager::hasPanTool() const
{
    return m_predefinedTools[PanTool]->getAction();
}

bool PDFToolManager::isPanActive() const
{
    return m_predefinedTools[PanTool]->isActive();
}

bool PDFToolManager::isWorkingToolActive() const
{
    const PDFWidgetTool* activeTool = getActiveTool();
    return activeTool && !activeTool->isPersistentMode();
}

PDFWidgetTool* PDFToolManager::getActiveTool() const
{
    for (PDFWidgetTool* tool : m_tools)
    {
        if (tool->isActive())
        {
            return tool;
        }
    }

    return nullptr;
}

PDFFindTextTool* PDFToolManager::getFindTextTool() const
{
    return qobject_cast<PDFFindTextTool*>(m_predefinedTools[FindTextTool]);
}

PDFMagnifierTool* PDFToolManager::getMagnifierTool() const
{
    return qobject_cast<PDFMagnifierTool*>(m_predefinedTools[MagnifierTool]);
}

PDFSelectTextTool* PDFToolManager::getSelectTextTool() const
{
    return qobject_cast<PDFSelectTextTool*>(m_predefinedTools[SelectTextTool]);
}

void PDFToolManager::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->shortcutOverrideEvent(widget, event);
    }
}

void PDFToolManager::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    event->ignore();

    // Escape key cancels the shape being drawn, then the current tool
    PDFWidgetTool* activeTool = getActiveTool();
    if (event->key() == Qt::Key_Escape && activeTool)
    {
        if (activeTool->cancelPendingInput())
        {
            event->accept();
            return;
        }

        activeTool->setActive(false);
        event->accept();
        return;
    }

    if (activeTool)
    {
        activeTool->keyPressEvent(widget, event);
    }
}

void PDFToolManager::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->keyReleaseEvent(widget, event);
    }
}

void PDFToolManager::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mousePressEvent(widget, event);
    }
}

void PDFToolManager::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mouseDoubleClickEvent(widget, event);
    }
}

void PDFToolManager::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mouseReleaseEvent(widget, event);
    }
}

void PDFToolManager::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->mouseMoveEvent(widget, event);
    }
}

void PDFToolManager::wheelEvent(QWidget* widget, QWheelEvent* event)
{
    event->ignore();

    if (PDFWidgetTool* activeTool = getActiveTool())
    {
        activeTool->wheelEvent(widget, event);
    }
}

const std::optional<QCursor>& PDFToolManager::getCursor() const
{
    if (PDFWidgetTool* tool = getActiveTool())
    {
        return tool->getCursor();
    }

    static const std::optional<QCursor> dummy;
    return dummy;
}

void PDFToolManager::onToolActivityChanged(bool active)
{
    PDFWidgetTool* tool = qobject_cast<PDFWidgetTool*>(sender());

    if (active)
    {
        // When tool is activated outside, we must deactivate old active tool
        for (PDFWidgetTool* currentTool : m_tools)
        {
            if (currentTool->isActive() && currentTool != tool)
            {
                const bool isPanRestored = isPanContinuedAfter(tool, currentTool);
                m_isPanRestored = false;
                currentTool->setActive(false);
                m_isPanRestored = isPanRestored;
            }
        }
    }
    else
    {
        // Clear callback, if we are deactivating a tool
        if (tool == m_predefinedTools[PickRectangleTool])
        {
            m_pickRectangleCallback = nullptr;
        }
        if (tool == m_predefinedTools[PickPageTool])
        {
            m_pickPageCallback = nullptr;
        }

        if (m_isPanRestored)
        {
            m_isPanRestored = false;
            if (!getActiveTool())
            {
                m_predefinedTools[PanTool]->setActive(true);
            }
        }
    }

    Q_EMIT activeToolChanged();
}

void PDFToolManager::onToolActionTriggered(bool checked)
{
    PDFWidgetTool* tool = m_actionsToTools.at(qobject_cast<QAction*>(sender()));
    if (checked)
    {
        setActiveTool(tool);
    }
    else if (tool->isPersistentMode() && tool->isActive())
    {
        // The mode is left by Esc or by another tool, not by a second click on its button
        tool->getAction()->setChecked(true);
    }
    else
    {
        tool->setActive(false);
    }
}

void PDFToolManager::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    if (m_pickRectangleCallback)
    {
        m_pickRectangleCallback(pageIndex, pageRectangle);
    }

    setActiveTool(nullptr);
}

void PDFToolManager::onPagePicked(PDFInteger pageIndex)
{
    if (m_pickPageCallback)
    {
        m_pickPageCallback(pageIndex);
    }

    setActiveTool(nullptr);
}

PDFMagnifierTool::PDFMagnifierTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_isDrawing(false),
    m_magnifierSize(200),
    m_magnifierZoom(2.0)
{
    setCursor(Qt::BlankCursor);
}

void PDFMagnifierTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
}

void PDFMagnifierTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
}

void PDFMagnifierTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
    QPoint mousePos = event->pos();
    if (m_mousePos != mousePos)
    {
        m_mousePos = mousePos;
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFMagnifierTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    // Jakub Melka: we are drawing the pages again (into the magnified area), so
    // this function can be re-entered. Drawing the pages inside the magnifier must
    // never draw the magnifier again - that would be an infinite recursion.
    if (!m_mousePos.has_value() || m_isDrawing)
    {
        return;
    }

    const QPoint mousePos = *m_mousePos;
    PDFBoolGuard guard(m_isDrawing);

    QPainterPath path;
    path.addEllipse(mousePos, m_magnifierSize, m_magnifierSize);

    painter->save();

    // Clip the painter path for magnifier
    painter->setClipPath(path, Qt::IntersectClip);
    painter->fillRect(rect, getProxy()->getPaperColor());

    painter->scale(m_magnifierZoom, m_magnifierZoom);

    // Jakub Melka: this must be explained. We want to display the origin (mouse position)
    // at the same position to remain under scaling. If scale == 1, then we translate
    // by -mousePos + mousePos = (0, 0). Otherwise we are mousePos / scale away
    // from the original position. Example:
    //      mousePos = (100, 100), scale = 2
    //      we are translating by -(100, 100) + (50, 50) = -(50, 50),
    // because origin at (100, 100) is now at position (50, 50) after scale. So, if it has to remain
    // the same, we must translate by -(50, 50).
    painter->translate(mousePos * (1.0 / m_magnifierZoom - 1.0));
    getProxy()->drawPages(painter, rect, getProxy()->getFeatures());
    painter->restore();

    painter->setCompositionMode(QPainter::CompositionMode_Difference);
    painter->setPen(Qt::white);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(path);
}

void PDFMagnifierTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (!active)
    {
        m_mousePos = std::nullopt;
        m_isDrawing = false;
    }
}

PDFReal PDFMagnifierTool::getMagnifierZoom() const
{
    return m_magnifierZoom;
}

void PDFMagnifierTool::setMagnifierZoom(const PDFReal& magnifierZoom)
{
    m_magnifierZoom = magnifierZoom;
}

int PDFMagnifierTool::getMagnifierSize() const
{
    return m_magnifierSize;
}

void PDFMagnifierTool::setMagnifierSize(int magnifierSize)
{
    m_magnifierSize = magnifierSize;
}

PDFPickTool::PDFPickTool(PDFDrawWidgetProxy* proxy, PDFPickTool::Mode mode, QObject* parent) :
    BaseClass(proxy, parent),
    m_mode(mode),
    m_pageIndex(-1),
    m_lastPickModifiers(Qt::NoModifier),
    m_drawSelectionRectangle(true),
    m_selectionRectangleColor(Qt::blue),
    m_isSelectionRectangleAnnotationColor(false),
    m_hideLargeCross(false),
    m_snapToAnnotations(false)
{
    switch (m_mode)
    {
    case pdf::PDFPickTool::Mode::Pages:
        setCursor(Qt::ArrowCursor);
        break;

    case pdf::PDFPickTool::Mode::Points:
    case pdf::PDFPickTool::Mode::Rectangles:
        setCursor(Qt::BlankCursor);
        break;

    case pdf::PDFPickTool::Mode::Images:
        setCursor(Qt::CrossCursor);
        break;

    default:
        Q_ASSERT(false);
        break;
    }

    m_snapper.setSnapPointPixelSize(PDFWidgetUtils::scaleDPI_x(proxy->getWidget(), 10));
    m_snapper.setSnapPointTolerance(m_snapper.getSnapPointPixelSize());

    m_selectionRectangleColor.setAlphaF(0.25);

    connect(proxy, &PDFDrawWidgetProxy::drawSpaceChanged, this, &PDFPickTool::buildSnapData);
    connect(proxy, &PDFDrawWidgetProxy::pageImageChanged, this, &PDFPickTool::buildSnapData);
    connect(PDFDraftingSettings::getInstance(), &PDFDraftingSettings::changed, this, &PDFPickTool::onDraftingSettingsChanged);
}

void PDFPickTool::drawPage(QPainter* painter,
                           PDFInteger pageIndex,
                           const PDFPrecompiledPage* compiledPage,
                           PDFTextLayoutGetter& layoutGetter,
                           const QTransform& pagePointToDevicePointMatrix,
                           const PDFColorConvertor& convertor,
                           QList<PDFRenderError>& errors) const
{
    Q_UNUSED(compiledPage);
    Q_UNUSED(layoutGetter);
    Q_UNUSED(errors);

    if (!isActive())
    {
        return;
    }

    // If we are picking rectangles, then draw current selection rectangle
    if (m_mode == Mode::Rectangles && m_drawSelectionRectangle && m_pageIndex == pageIndex && !m_pickedPoints.empty())
    {
        QPoint p1 = pagePointToDevicePointMatrix.map(m_pickedPoints.back()).toPoint();
        QPoint p2 = m_snapper.getSnappedPoint().toPoint();

        int xMin = qMin(p1.x(), p2.x());
        int xMax = qMax(p1.x(), p2.x());
        int yMin = qMin(p1.y(), p2.y());
        int yMax = qMax(p1.y(), p2.y());

        QRect selectionRectangle(xMin, yMin, xMax - xMin, yMax - yMin);
        if (selectionRectangle.isValid())
        {
            painter->fillRect(selectionRectangle, getAdjustedSelectionRectangleColor(convertor));
        }
    }

    if (m_mode == Mode::Images && m_snapper.getSnappedImage())
    {
        const PDFSnapper::ViewportSnapImage* snappedImage = m_snapper.getSnappedImage();
        painter->fillPath(snappedImage->viewportPath, getAdjustedSelectionRectangleColor(convertor));
    }
}

void PDFPickTool::drawPostRendering(QPainter* painter, QRect rect) const
{
    if (!isActive())
    {
        return;
    }

    if (m_mode != Mode::Images)
    {
        m_snapper.drawSnapPoints(painter);
        drawDraftingConstraint(painter, rect);

        std::optional<int> markSize;
        if (m_hideLargeCross)
        {
            markSize = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 4);
        }

        drawCross(painter, rect, getSnappedPoint().toPoint(), markSize);
    }

    if (m_mode == Mode::Pages && m_pageIndex != -1)
    {
        PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
        if (snapshot.hasPage(m_pageIndex))
        {
            const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(m_pageIndex);
            painter->fillRect(snapshotItem->rect, m_selectionRectangleColor);
        }
    }
}

void PDFPickTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::MiddleButton)
    {
        // The middle button is left to the view, so the page can be dragged
        // while a shape is being drawn (the picked points stay)
        event->ignore();
        return;
    }

    event->accept();

    if (event->button() == Qt::LeftButton)
    {
        // The tool can be started by the keyboard with the mouse already in its place,
        // so the point of the click is taken, not the point of the last mouse move
        updateMousePosition(event->pos());

        m_lastPickModifiers = event->modifiers();
        m_isClickRectangle = false;

        switch (m_mode)
        {
            case Mode::Pages:
            {
                QPointF pagePoint;
                PDFInteger pageIndex = getProxy()->getPageUnderPoint(m_snapper.getSnappedPoint().toPoint(), &pagePoint);
                if (pageIndex != -1)
                {
                    m_pageIndex = pageIndex;
                    Q_EMIT pagePicked(pageIndex);
                }
                break;
            }

            case Mode::Points:
            case Mode::Rectangles:
            {
                pickSnappedPoint();

                // If the first point is picked, then the user can drag the mouse
                // to the second point and release the button, instead of the second click.
                m_isDragPickPossible = m_pickedPoints.size() == 1;
                m_dragPickStartPosition = event->pos();
                break;
            }

            case pdf::PDFPickTool::Mode::Images:
            {
                // Try to perform pick image
                if (const PDFSnapper::ViewportSnapImage* snappedImage = m_snapper.getSnappedImage())
                {
                    Q_EMIT imagePicked(snappedImage->getImage());
                }
                break;
            }

            default:
            {
                Q_ASSERT(false);
                break;
            }
        }
    }
    else if (event->button() == Qt::RightButton && m_mode != Mode::Images)
    {
        // Reset tool to enable new picking (right button means reset the tool)
        resetTool();
    }
}

void PDFPickTool::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);

    if (event->button() == Qt::MiddleButton)
    {
        event->ignore();
        return;
    }

    event->accept();

    if (event->button() == Qt::LeftButton && m_isDragPickPossible)
    {
        m_isDragPickPossible = false;

        // Press, drag and release picks the second point (rectangle, line, arrow)
        const bool isDragged = (event->pos() - m_dragPickStartPosition).manhattanLength() >= QApplication::startDragDistance();
        if (isDragged && m_pickedPoints.size() == 1 && (m_mode == Mode::Points || m_mode == Mode::Rectangles))
        {
            updateMousePosition(event->pos());
            m_lastPickModifiers = event->modifiers();
            pickSnappedPoint();
        }
        else if (!isDragged && m_mode == Mode::Rectangles && m_pickedPoints.size() == 1 && m_clickRectangleSize.isValid() && !m_clickRectangleSize.isEmpty())
        {
            // A single click picks the rectangle of the default size, the clicked
            // point is its top left corner on the displayed sheet
            const PDFPage* page = getDocument() ? getDocument()->getCatalog()->getPage(m_pageIndex) : nullptr;
            QPointF right(1.0, 0.0);
            QPointF down(0.0, -1.0);
            switch (page ? page->getPageRotation() : PageRotation::None)
            {
                case PageRotation::None:
                    break;
                case PageRotation::Rotate90:
                    right = QPointF(0.0, 1.0);
                    down = QPointF(1.0, 0.0);
                    break;
                case PageRotation::Rotate180:
                    right = QPointF(-1.0, 0.0);
                    down = QPointF(0.0, 1.0);
                    break;
                case PageRotation::Rotate270:
                    right = QPointF(0.0, -1.0);
                    down = QPointF(-1.0, 0.0);
                    break;
            }

            m_lastPickModifiers = event->modifiers();
            m_isClickRectangle = true;
            const QPointF first = m_pickedPoints.front();
            addPickedPoint(m_pageIndex, first + right * m_clickRectangleSize.width() + down * m_clickRectangleSize.height());
        }
    }
}

void PDFPickTool::pickSnappedPoint()
{
    // Try to perform pick point. A snapped point is taken exactly,
    // so a measurement between two snapped points is exact.
    QPointF pagePoint;
    PDFInteger pageIndex = -1;
    getSnappedPagePoint(pageIndex, pagePoint);

    if (m_draftingConstraint.isValid())
    {
        // The point moved to the ortho or polar direction must lie on the sheet too,
        // a click next to the sheet picks nothing (as without the drafting aids)
        const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
        const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(m_pageIndex);
        if (!snapshotItem || !QRectF(snapshotItem->rect).adjusted(-1.0, -1.0, 1.0, 1.0).contains(m_draftingDevicePoint))
        {
            return;
        }
    }

    addPickedPoint(pageIndex, pagePoint);
}

bool PDFPickTool::getCursorPagePoint(PDFInteger pageIndex, QPointF& pagePoint) const
{
    PDFInteger cursorPageIndex = -1;
    if (getSnappedPagePoint(cursorPageIndex, pagePoint) && cursorPageIndex == pageIndex)
    {
        return true;
    }

    // The cursor is next to the page (or over another one), it still gives a direction
    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(pageIndex);
    if (!snapshotItem || !snapshotItem->pageToDeviceMatrix.isInvertible())
    {
        return false;
    }

    pagePoint = snapshotItem->pageToDeviceMatrix.inverted().map(getSnappedPoint());
    return true;
}

bool PDFPickTool::getSnappedPagePoint(PDFInteger& pageIndex, QPointF& pagePoint) const
{
    if (m_draftingConstraint.isValid())
    {
        // Exactly horizontal, vertical or at the polar angle from the last point
        pageIndex = m_pageIndex;
        pagePoint = m_draftingConstraint.point;
        return true;
    }

    if (!m_snapper.getSnappedPagePoint(pageIndex, pagePoint))
    {
        pageIndex = getProxy()->getPageUnderPoint(m_snapper.getSnappedPoint().toPoint(), &pagePoint);
    }

    return pageIndex != -1;
}

void PDFPickTool::pickPoint(PDFInteger pageIndex, const QPointF& pagePoint)
{
    addPickedPoint(pageIndex, pagePoint);
}

void PDFPickTool::replaceLastPickedPoint(const QPointF& pagePoint)
{
    if (m_pickedPoints.empty())
    {
        return;
    }

    m_pickedPoints.back() = pagePoint;
    m_snapper.setReferencePoint(m_pageIndex, pagePoint);
    updateDraftingConstraint();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFPickTool::addPickedPoint(PDFInteger pageIndex, const QPointF& pagePoint)
{
    if (pageIndex != -1 &&    // We have picked some point on page
        (m_pageIndex == -1 || m_pageIndex == pageIndex)) // We are under current page
    {
        m_pageIndex = pageIndex;
        m_pickedPoints.push_back(pagePoint);
        m_snapper.setReferencePoint(pageIndex, pagePoint);

        // Emit signal about picked point
        Q_EMIT pointPicked(pageIndex, pagePoint);

        if (m_mode == Mode::Rectangles && m_pickedPoints.size() == 2)
        {
            QPointF first = m_pickedPoints.front();
            QPointF second = m_pickedPoints.back();

            const qreal xMin = qMin(first.x(), second.x());
            const qreal xMax = qMax(first.x(), second.x());
            const qreal yMin = qMin(first.y(), second.y());
            const qreal yMax = qMax(first.y(), second.y());

            QRectF pageRectangle(xMin, yMin, xMax - xMin, yMax - yMin);
            Q_EMIT rectanglePicked(pageIndex, pageRectangle);

            // We must reset tool, to pick next rectangle
            resetTool();
        }

        buildSnapData();
        updateDraftingConstraint();
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFPickTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    event->accept();
    QPoint mousePos = event->pos();
    if (m_mousePosition != mousePos)
    {
        updateMousePosition(mousePos);
        Q_EMIT getProxy()->repaintNeeded();
    }

    if (event->buttons().testFlag(Qt::MiddleButton))
    {
        // The page is being dragged by the middle button (see mousePressEvent)
        event->ignore();
    }
}

void PDFPickTool::updateMousePosition(const QPoint& mousePosition)
{
    m_mousePosition = mousePosition;
    m_snapper.updateSnappedPoint(m_mousePosition);

    if (m_snapper.isGeometrySnapIndexMissing(m_mousePosition))
    {
        // The mouse entered a page, whose geometry was not indexed yet
        buildSnapData();
    }

    updateDraftingConstraint();

    // Update page index, if we are picking pages.
    if (m_mode == Mode::Pages)
    {
        QPointF pagePoint;
        m_pageIndex = getProxy()->getPageUnderPoint(m_snapper.getSnappedPoint().toPoint(), &pagePoint);
    }
}

void PDFPickTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    // F6, not a letter: the letters are typed into the command line (C is Circle)
    if (event->key() == Qt::Key_F6)
    {
        m_hideLargeCross = !m_hideLargeCross;
        Q_EMIT getProxy()->repaintNeeded();
        event->accept();
        return;
    }

    BaseClass::keyPressEvent(widget, event);
}

QPointF PDFPickTool::getSnappedPoint() const
{
    if (m_draftingConstraint.isValid())
    {
        return m_draftingDevicePoint;
    }

    return m_snapper.getSnappedPoint();
}

QPointF PDFPickTool::getStaticOrthogonalPoint(const QPointF& referencePoint, const QPointF& originalPoint)
{
    QPointF p1(referencePoint.x(), originalPoint.y());
    QPointF p2(originalPoint.x(), referencePoint.y());

    QVector2D v1(originalPoint - p1);
    QVector2D v2(originalPoint - p2);

    const qreal length1 = v1.length();
    const qreal length2 = v2.length();

    if (length1 < length2)
    {
        return p1;
    }
    else
    {
        return p2;
    }
}

QPointF PDFPickTool::getOrthogonalPoint(const QPointF& originalPoint) const
{
    if (m_pickedPoints.empty())
    {
        return originalPoint;
    }

    QPointF referencePoint = m_pickedPoints.back();
    return getStaticOrthogonalPoint(referencePoint, originalPoint);
}

void PDFPickTool::setCustomSnapPoints(PDFInteger pageIndex, const std::vector<QPointF>& snapPoints)
{
    if (m_pageIndex == pageIndex)
    {
        m_snapper.setCustomSnapPoints(snapPoints);
    }
}

void PDFPickTool::setSnapToAnnotations(bool snapToAnnotations)
{
    if (m_snapToAnnotations != snapToAnnotations)
    {
        m_snapToAnnotations = snapToAnnotations;
        buildSnapData();
    }
}

void PDFPickTool::setSnapToPageGeometry(bool snapToPageGeometry)
{
    m_snapToPageGeometry = snapToPageGeometry;
    updateGeometrySnapping();
}

void PDFPickTool::updateGeometrySnapping()
{
    // The object snap of the drafting settings (F3) switches the snapping of all tools
    const PDFDraftingSettings* settings = PDFDraftingSettings::getInstance();
    const bool isGeometrySnapping = m_snapToPageGeometry && settings->isObjectSnapEnabled();

    PDFPageGeometrySnapIndex::Kinds kinds;
    const PDFDraftingSettings::SnapModes modes = settings->getSnapModes();
    kinds.setFlag(PDFPageGeometrySnapIndex::EndpointFlag, modes.testFlag(PDFDraftingSettings::SnapEndpoint));
    kinds.setFlag(PDFPageGeometrySnapIndex::IntersectionFlag, modes.testFlag(PDFDraftingSettings::SnapIntersection));
    kinds.setFlag(PDFPageGeometrySnapIndex::MidpointFlag, modes.testFlag(PDFDraftingSettings::SnapMidpoint));
    kinds.setFlag(PDFPageGeometrySnapIndex::PerpendicularFlag, modes.testFlag(PDFDraftingSettings::SnapPerpendicular));
    kinds.setFlag(PDFPageGeometrySnapIndex::NearestFlag, modes.testFlag(PDFDraftingSettings::SnapNearest));
    m_snapper.setGeometrySnapKinds(kinds);

    if (m_snapper.isGeometrySnapping() != isGeometrySnapping)
    {
        m_snapper.setGeometrySnapping(isGeometrySnapping);
    }

    buildSnapData();

    if (isActive())
    {
        m_snapper.updateSnappedPoint(m_mousePosition);
        updateDraftingConstraint();
        Q_EMIT getProxy()->repaintNeeded();
    }
}

void PDFPickTool::setSnapToPageGeometrySuppressed(bool suppressed)
{
    m_snapper.setGeometrySnappingSuppressed(suppressed);
    m_snapper.updateSnappedPoint(m_mousePosition);
    updateDraftingConstraint();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFPickTool::setDraftingAidsEnabled(bool enabled)
{
    if (m_isDraftingAidsEnabled != enabled)
    {
        m_isDraftingAidsEnabled = enabled;
        updateDraftingConstraint();
    }
}

void PDFPickTool::onDraftingSettingsChanged()
{
    updateGeometrySnapping();
}

void PDFPickTool::updateDraftingConstraint()
{
    m_draftingConstraint = PDFDraftingSettings::Constraint();

    if (!m_isDraftingAidsEnabled || !isActive() || m_mode != Mode::Points || m_pickedPoints.empty() || m_pageIndex < 0)
    {
        return;
    }

    const PDFDraftingSettings* settings = PDFDraftingSettings::getInstance();
    if (!settings->isOrthoEnabled() && !settings->isPolarEnabled())
    {
        return;
    }

    // A point snapped to an object (end of a line, corner of a markup) is taken as it is
    if (m_snapper.isSnapped())
    {
        return;
    }

    const PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    const PDFWidgetSnapshot::SnapshotItem* snapshotItem = snapshot.getPageSnapshot(m_pageIndex);
    if (!snapshotItem || !snapshotItem->pageToDeviceMatrix.isInvertible())
    {
        return;
    }

    const QTransform& pageToDevice = snapshotItem->pageToDeviceMatrix;
    const PDFReal pixelsPerPageUnit = qSqrt(qAbs(pageToDevice.determinant()));
    if (qFuzzyIsNull(pixelsPerPageUnit))
    {
        return;
    }

    // The pages are displayed rotated by multiples of the right angle, so the
    // directions of the screen are the directions of the page coordinates
    const QPointF referencePoint = m_pickedPoints.back();
    const QPointF cursorPoint = pageToDevice.inverted().map(QPointF(m_mousePosition));
    const PDFReal tolerance = m_snapper.getSnapPointTolerance() / pixelsPerPageUnit;

    m_draftingConstraint = settings->constrain(referencePoint, cursorPoint, tolerance);
    if (m_draftingConstraint.isValid())
    {
        m_draftingDevicePoint = pageToDevice.map(m_draftingConstraint.point);
        m_draftingReferenceDevicePoint = pageToDevice.map(referencePoint);
    }
}

void PDFPickTool::drawDraftingConstraint(QPainter* painter, QRect rect) const
{
    if (!m_draftingConstraint.isValid())
    {
        return;
    }

    const QPointF vector = m_draftingDevicePoint - m_draftingReferenceDevicePoint;
    const PDFReal length = std::hypot(vector.x(), vector.y());
    if (qFuzzyIsNull(length))
    {
        return;
    }

    // Tracking line from the last point through the cursor to the edge of the view
    const PDFReal reach = std::hypot(PDFReal(rect.width()), PDFReal(rect.height()));
    const QPointF end = m_draftingReferenceDevicePoint + vector / length * (length + reach);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setClipRect(rect);

    for (int pass = 0; pass < 2; ++pass)
    {
        QPen pen(pass == 0 ? QColor(255, 255, 255, 160) : QColor(0, 150, 0));
        pen.setWidthF(pass == 0 ? 3.0 : 1.0);
        pen.setCosmetic(true);
        if (pass == 1)
        {
            pen.setStyle(Qt::DotLine);
        }
        painter->setPen(pen);
        painter->drawLine(m_draftingReferenceDevicePoint, end);
    }

    // The angle is shown, as it is seen on the screen (counterclockwise from the right)
    PDFReal degrees = qRadiansToDegrees(std::atan2(-vector.y(), vector.x()));
    if (degrees < -1e-6)
    {
        degrees += 360.0;
    }

    const bool isOrtho = m_draftingConstraint.type == PDFDraftingSettings::ConstraintType::Ortho;
    const QString text = (isOrtho ? tr("Ortho: %1°") : tr("Polar: %1°")).arg(QLocale().toString(qAbs(degrees), 'f', 1).remove(QRegularExpression(QStringLiteral("[.,]0$"))));

    QFont font = painter->font();
    font.setPointSizeF(qMax(font.pointSizeF() - 1.0, 7.0));
    painter->setFont(font);

    const QFontMetrics fontMetrics(font);
    const int margin = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 3);
    QRect textRect = fontMetrics.boundingRect(text).adjusted(-margin, -margin, margin, margin);
    textRect.moveBottomLeft(m_draftingDevicePoint.toPoint() + QPoint(4 * margin, -6 * margin));

    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 225, 230));
    painter->drawRoundedRect(textRect, margin, margin);
    painter->setPen(QColor(0, 90, 0));
    painter->drawText(textRect, Qt::AlignCenter, text);

    painter->restore();
}

void PDFPickTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        buildSnapData();

        // The cross is drawn at the cursor at once, also when the tool is started by the keyboard
        const QWidget* drawWidget = getProxy()->getWidget()->getDrawWidget()->getWidget();
        const QPoint cursorPosition = drawWidget->mapFromGlobal(QCursor::pos());
        updateMousePosition(drawWidget->rect().contains(cursorPosition) ? cursorPosition : m_mousePosition);

        // General help of the picking, the tools using it can show their own
        // message after they activate it
        switch (m_mode)
        {
            case Mode::Points:
                Q_EMIT messageDisplayRequest(tr("Click a point of the page. Esc stops the tool, F6 shows a large cross."), 15000);
                break;

            case Mode::Rectangles:
                Q_EMIT messageDisplayRequest(tr("Drag a rectangle, or click two opposite corners. Esc stops the tool."), 15000);
                break;

            case Mode::Pages:
                Q_EMIT messageDisplayRequest(tr("Click a page. Esc stops the tool."), 15000);
                break;

            case Mode::Images:
                Q_EMIT messageDisplayRequest(tr("Click an image. Esc stops the tool."), 15000);
                break;
        }
    }
    else
    {
        // Reset tool to reinitialize it for future use. If tool
        // is activated, then it should be in initial state.
        resetTool();
        m_snapper.clear();
    }
}

void PDFPickTool::resetTool()
{
    m_pickedPoints.clear();
    m_pageIndex = -1;
    m_snapper.clearReferencePoint();
    m_draftingConstraint = PDFDraftingSettings::Constraint();

    buildSnapData();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFPickTool::buildSnapData()
{
    if (!isActive() || m_mode == Mode::Pages)
    {
        return;
    }

    if (m_mode == Mode::Images)
    {
        // Snap images
        m_snapper.buildSnapImages(getProxy()->getSnapshot());
    }
    else
    {
        // Snap points
        PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
        m_snapper.buildSnapPoints(snapshot);

        if (m_snapToAnnotations && PDFDraftingSettings::getInstance()->isObjectSnapEnabled())
        {
            if (PDFWidgetAnnotationManager* annotationManager = getProxy()->getAnnotationManager())
            {
                for (const PDFWidgetSnapshot::SnapshotItem& snapshotItem : snapshot.items)
                {
                    m_snapper.addSnapInfo(snapshotItem.pageIndex,
                                          snapshotItem.pageToDeviceMatrix,
                                          annotationManager->getSnapInfo(snapshotItem.pageIndex));
                }
            }
        }

        // The page can be scrolled or zoomed under a mouse, which does not move
        updateDraftingConstraint();
    }
}

QColor PDFPickTool::getSelectionRectangleColor() const
{
    return m_selectionRectangleColor;
}

void PDFPickTool::setSelectionRectangleColor(QColor selectionRectangleColor, bool isAnnotationColor)
{
    m_selectionRectangleColor = selectionRectangleColor;
    m_isSelectionRectangleAnnotationColor = isAnnotationColor;
}

QColor PDFPickTool::getAdjustedSelectionRectangleColor(const PDFColorConvertor& convertor) const
{
    if (!m_isSelectionRectangleAnnotationColor)
    {
        return convertor.convert(m_selectionRectangleColor, false, true);
    }

    // Jakub Melka: the rectangle is a preview of an annotation, so it must be adjusted
    // exactly the same way as the created annotation will be - both the decision, if it
    // is adjusted at all, and the conversion of the color itself (see PDFAnnotation::getBrush).
    PDFColorConvertor annotationConvertor = convertor;
    PDFRenderer::applyFeaturesToAnnotationColorConvertor(getProxy()->getFeatures(), annotationConvertor);
    return annotationConvertor.convert(m_selectionRectangleColor, false, false);
}

void PDFPickTool::makeLastPointOrthogonal()
{
    auto pickedPointsCount = m_pickedPoints.size();
    if (pickedPointsCount >= 2)
    {
        m_pickedPoints[pickedPointsCount - 1] = getStaticOrthogonalPoint(m_pickedPoints[pickedPointsCount - 2], m_pickedPoints[pickedPointsCount - 1]);
    }
}

void PDFPickTool::removeLastPickedPoint()
{
    if (m_pickedPoints.empty())
    {
        return;
    }

    m_pickedPoints.pop_back();

    if (m_pickedPoints.empty())
    {
        resetTool();
        return;
    }

    m_snapper.setReferencePoint(m_pageIndex, m_pickedPoints.back());
    buildSnapData();
    updateDraftingConstraint();
    Q_EMIT getProxy()->repaintNeeded();
}

void PDFPickTool::setDrawSelectionRectangle(bool drawSelectionRectangle)
{
    m_drawSelectionRectangle = drawSelectionRectangle;
}

PDFScreenshotTool::PDFScreenshotTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFScreenshotTool::onRectanglePicked);
}

void PDFScreenshotTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    PDFWidgetSnapshot snapshot = getProxy()->getSnapshot();
    if (const PDFWidgetSnapshot::SnapshotItem* pageSnapshot = snapshot.getPageSnapshot(pageIndex))
    {
        QRect selectedRectangle = pageSnapshot->pageToDeviceMatrix.mapRect(pageRectangle).toRect();
        if (selectedRectangle.isValid())
        {
            QImage image(selectedRectangle.size(), QImage::Format_RGB888);

            {
                QPainter painter(&image);
                painter.translate(-selectedRectangle.topLeft());
                getProxy()->drawPages(&painter, getProxy()->getWidget()->rect(), getProxy()->getFeatures() | PDFRenderer::DenyExtraGraphics);
            }

            // Jakub Melka: the region is copied also as vectors (a small PDF document),
            // which is pasted by Ctrl+V onto a page of any document as a stamp, which
            // stays sharp at any size. Other applications get the image.
            QMimeData* mimeData = new QMimeData();
            mimeData->setImageData(image);

            QString message = tr("Page contents of size %1 x %2 pixels were copied to the clipboard.").arg(image.width()).arg(image.height());
            if (const PDFDocument* document = getDocument())
            {
                QApplication::setOverrideCursor(Qt::WaitCursor);
                const PDFDocument snapshot = PDFVectorSnapshot::createSnapshot(document, pageIndex, pageRectangle, getProxy()->getOptionalContentActivity(), true);
                const QByteArray data = PDFVectorSnapshot::isValid(snapshot) ? PDFVectorSnapshot::serialize(snapshot) : QByteArray();
                QApplication::restoreOverrideCursor();
                if (!data.isEmpty())
                {
                    mimeData->setData(PDFVectorSnapshot::getMimeType(), data);
                    const QSizeF size = PDFVectorSnapshot::getSize(snapshot) * PDF_POINT_TO_INCH;
                    message = tr("Snapshot of %1 x %2 in was copied to the clipboard as vectors. Press Ctrl+V to paste it onto a page, other applications get an image.").arg(size.width(), 0, 'f', 2).arg(size.height(), 0, 'f', 2);
                }
            }

            QApplication::clipboard()->setMimeData(mimeData, QClipboard::Clipboard);
            Q_EMIT messageDisplayRequest(message, 5000);
        }
    }
}

PDFZoomBoxTool::PDFZoomBoxTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFZoomBoxTool::onRectanglePicked);
}

void PDFZoomBoxTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    getProxy()->zoomToPageRectangle(pageIndex, pageRectangle);

    // The tool is used for a single zoom, unless Shift is held. It is deactivated
    // later, the pick tool is still processing the mouse event.
    if (!QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier))
    {
        QMetaObject::invokeMethod(this, [this]() { setActive(false); }, Qt::QueuedConnection);
    }
}

PDFPanTool::PDFPanTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent)
{

}

void PDFPanTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        // The markups get no mouse events in this mode, so a markup, which is under the
        // cursor now, must not stay there for the keyboard (Delete)
        if (PDFWidgetAnnotationManager* annotationManager = getProxy()->getAnnotationManager())
        {
            annotationManager->cancelMouseInput();
        }

        Q_EMIT messageDisplayRequest(tr("Pan: drag the sheet to move it, nothing on it can be selected or moved by the mouse. Press Esc or click Select to work with the markups."), 8000);
    }
}

PDFLevelPageTool::PDFLevelPageTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Points, this);
    m_pickTool->setSnapToPageGeometry(true);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::pointPicked, this, &PDFLevelPageTool::onPointPicked);
}

void PDFLevelPageTool::drawPage(QPainter* painter,
                                PDFInteger pageIndex,
                                const PDFPrecompiledPage* compiledPage,
                                PDFTextLayoutGetter& layoutGetter,
                                const QTransform& pagePointToDevicePointMatrix,
                                const PDFColorConvertor& convertor,
                                QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (pageIndex != m_pickTool->getPageIndex())
    {
        return;
    }

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.empty())
    {
        return;
    }

    // The line, which becomes horizontal or vertical, is drawn to the mouse cursor
    const QPointF first = pagePointToDevicePointMatrix.map(points.front());
    const QPointF second = m_pickTool->getSnappedPoint();

    painter->save();
    painter->resetTransform();
    painter->setRenderHint(QPainter::Antialiasing);
    QPen pen(QColor(0, 120, 215));
    pen.setWidthF(2.0);
    pen.setCosmetic(true);
    pen.setStyle(Qt::DashLine);
    painter->setPen(pen);
    painter->drawLine(first, second);
    painter->restore();
}

void PDFLevelPageTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        m_pickTool->resetTool();
        Q_EMIT messageDisplayRequest(tr("Level: click two points of a line of the drawing, which should be horizontal or vertical."), 8000);
    }
}

void PDFLevelPageTool::onPointPicked(PDFInteger pageIndex, QPointF pagePoint)
{
    Q_UNUSED(pagePoint);

    const std::vector<QPointF>& points = m_pickTool->getPickedPoints();
    if (points.size() < 2)
    {
        return;
    }

    const QPointF first = points[0];
    const QPointF second = points[1];

    // The tool is used for one line. It is deactivated later, the pick tool
    // is still processing the mouse event.
    QMetaObject::invokeMethod(this, [this, pageIndex, first, second]()
    {
        setActive(false);
        Q_EMIT lineLevelRequested(pageIndex, first, second);
    }, Qt::QueuedConnection);
}

PDFCropAsNewPageTool::PDFCropAsNewPageTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFCropAsNewPageTool::onRectanglePicked);
}

void PDFCropAsNewPageTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    QMetaObject::invokeMethod(this, [this, pageIndex, pageRectangle]()
    {
        setActive(false);
        Q_EMIT cropRequested(pageIndex, pageRectangle);
    }, Qt::QueuedConnection);
}


PDFExtractImageTool::PDFExtractImageTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Images, this);
    addTool(m_pickTool);
    connect(m_pickTool, &PDFPickTool::imagePicked, this, &PDFExtractImageTool::onImagePicked);
}

void PDFExtractImageTool::updateActions()
{
    // Jakub Melka: We do not call base class implementation here, because
    // we must verify we have right to extract content (this tool extracts content)

    if (QAction* action = getAction())
    {
        action->setChecked(isActive());
        action->setEnabled(getDocument() && getDocument()->getStorage().getSecurityHandler()->isAllowed(PDFSecurityHandler::Permission::CopyContent));
    }
}

void PDFExtractImageTool::onImagePicked(const QImage& image)
{
    if (!image.isNull())
    {
        QApplication::clipboard()->setImage(image, QClipboard::Clipboard);
        Q_EMIT messageDisplayRequest(tr("Image of size %1 x %2 pixels was copied to the clipboard.").arg(image.width()).arg(image.height()), 5000);
    }
}

PDFSelectTableTool::PDFSelectTableTool(PDFDrawWidgetProxy* proxy, QAction* action, QObject* parent) :
    BaseClass(proxy, action, parent),
    m_pickTool(nullptr),
    m_pageIndex(-1),
    m_isTransposed(false),
    m_rotation(PageRotation::None)
{
    m_pickTool = new PDFPickTool(proxy, PDFPickTool::Mode::Rectangles, this);
    connect(m_pickTool, &PDFPickTool::rectanglePicked, this, &PDFSelectTableTool::onRectanglePicked);

    setCursor(Qt::CrossCursor);
    updateActions();
}

void PDFSelectTableTool::drawPage(QPainter* painter,
                                  PDFInteger pageIndex,
                                  const PDFPrecompiledPage* compiledPage,
                                  PDFTextLayoutGetter& layoutGetter,
                                  const QTransform& pagePointToDevicePointMatrix,
                                  const PDFColorConvertor& convertor,
                                  QList<PDFRenderError>& errors) const
{
    BaseClass::drawPage(painter, pageIndex, compiledPage, layoutGetter, pagePointToDevicePointMatrix, convertor, errors);

    if (isTablePicked() && pageIndex == m_pageIndex)
    {
        PDFPainterStateGuard guard(painter);
        QColor color = QColor::fromRgbF(0.0f, 0.0f, 0.5f, 0.2f);
        QRectF rectangle = pagePointToDevicePointMatrix.mapRect(m_pickedRectangle);

        const PDFReal lineWidth = PDFWidgetUtils::scaleDPI_x(getProxy()->getWidget(), 2.0);
        QPen pen(Qt::SolidLine);
        pen.setWidthF(lineWidth);

        painter->setPen(convertor.convert(pen));
        painter->setBrush(convertor.convert(QBrush(color)));
        painter->drawRect(rectangle);

        for (const PDFReal columnPosition : m_horizontalBreaks)
        {
            QPointF startPoint(columnPosition, m_pickedRectangle.top());
            QPointF endPoint(columnPosition, m_pickedRectangle.bottom());

            painter->drawLine(pagePointToDevicePointMatrix.map(startPoint), pagePointToDevicePointMatrix.map(endPoint));
        }

        for (const PDFReal rowPosition : m_verticalBreaks)
        {
            QPointF startPoint(m_pickedRectangle.left(), rowPosition);
            QPointF endPoint(m_pickedRectangle.right(), rowPosition);

            painter->drawLine(pagePointToDevicePointMatrix.map(startPoint), pagePointToDevicePointMatrix.map(endPoint));
        }
    }
}

void PDFSelectTableTool::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mousePressEvent(widget, event);

    if (event->isAccepted() || !isTablePicked())
    {
        return;
    }

    if (event->button() == Qt::LeftButton || event->button() == Qt::RightButton)
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex != -1 && pageIndex == m_pageIndex && m_pickedRectangle.contains(pagePoint))
        {
            const PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
            bool isSelectingColumns = false;

            const PageRotation rotation = getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
            switch (rotation)
            {
                case pdf::PageRotation::None:
                case pdf::PageRotation::Rotate180:
                    isSelectingColumns = event->button() == Qt::LeftButton;
                    break;

                case pdf::PageRotation::Rotate90:
                case pdf::PageRotation::Rotate270:
                    isSelectingColumns = event->button() == Qt::RightButton;
                    break;

                default:
                    Q_ASSERT(false);
                    break;
            }

            const PDFReal distanceThresholdPixels = PDFWidgetUtils::scaleDPI_x(widget, 7.0);
            const PDFReal distanceThreshold = getProxy()->transformPixelToDeviceSpace(distanceThresholdPixels);

            if (isSelectingColumns)
            {
                auto it = std::find_if(m_horizontalBreaks.begin(), m_horizontalBreaks.end(), [distanceThreshold, pagePoint](const PDFReal value) { return qAbs(value - pagePoint.x()) < distanceThreshold; });
                if (it != m_horizontalBreaks.end())
                {
                    m_horizontalBreaks.erase(it);
                }
                else if (pagePoint.x() > m_pickedRectangle.left() + distanceThreshold && pagePoint.x() < m_pickedRectangle.right() - distanceThreshold)
                {
                    m_horizontalBreaks.insert(std::lower_bound(m_horizontalBreaks.begin(), m_horizontalBreaks.end(), pagePoint.x()), pagePoint.x());
                }
            }
            else
            {
                auto it = std::find_if(m_verticalBreaks.begin(), m_verticalBreaks.end(), [distanceThreshold, pagePoint](const PDFReal value) { return qAbs(value - pagePoint.y()) < distanceThreshold; });
                if (it != m_verticalBreaks.end())
                {
                    m_verticalBreaks.erase(it);
                }
                else if (pagePoint.y() > m_pickedRectangle.top() + distanceThreshold && pagePoint.y() < m_pickedRectangle.bottom() - distanceThreshold)
                {
                    m_verticalBreaks.insert(std::lower_bound(m_verticalBreaks.begin(), m_verticalBreaks.end(), pagePoint.y()), pagePoint.y());
                }
            }

            Q_EMIT getProxy()->repaintNeeded();
            event->accept();
        }
    }
}

void PDFSelectTableTool::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    BaseClass::mouseMoveEvent(widget, event);

    if (!event->isAccepted() && isTablePicked())
    {
        QPointF pagePoint;
        const PDFInteger pageIndex = getProxy()->getPageUnderPoint(event->pos(), &pagePoint);
        if (pageIndex != -1 && pageIndex == m_pageIndex && m_pickedRectangle.contains(pagePoint))
        {
            setCursor(Qt::CrossCursor);
        }
        else
        {
            setCursor(Qt::ArrowCursor);
        }
    }
}

void PDFSelectTableTool::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (event == QKeySequence::Copy || (event == QKeySequence::Save && isTablePicked()))
    {
        event->accept();
        return;
    }
}

void PDFSelectTableTool::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    if (!isTablePicked())
    {
        return;
    }

    if (event == QKeySequence::Save)
    {
        // Table is written into an Excel workbook (numbers as numbers)
        const PDFTextTable table = createTable();
        event->accept();

        QString fileName = QFileDialog::getSaveFileName(getProxy()->getWidget(), tr("Export Table to Excel"), tr("Table.xlsx"), tr("Excel Workbook (*.xlsx)"));
        if (fileName.isEmpty())
        {
            return;
        }

        if (!fileName.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive))
        {
            fileName += QStringLiteral(".xlsx");
        }

        QString errorMessage;
        if (PDFTableExport::writeXlsx(fileName, table, tr("Page %1").arg(m_pageIndex + 1), PDFTableExport::guessHeaderRows(table), &errorMessage))
        {
            Q_EMIT messageDisplayRequest(tr("Table with %1 rows was exported to %2.").arg(table.size()).arg(QFileInfo(fileName).fileName()), 5000);
            setActive(false);
        }
        else
        {
            QMessageBox::critical(getProxy()->getWidget(), tr("Export Table to Excel"), errorMessage);
        }
        return;
    }

    if (event == QKeySequence::Copy ||
        event->key() == Qt::Key_Return ||
        event->key() == Qt::Key_Enter)
    {
        // Cells separated by tabs and a HTML table are pasted into the cells of Excel and Word
        const PDFTextTable table = createTable();
        QMimeData* mimeData = new QMimeData();
        mimeData->setText(PDFTableExport::createTsv(table));
        mimeData->setHtml(PDFTableExport::createHtml(table));
        QApplication::clipboard()->setMimeData(mimeData);

        Q_EMIT messageDisplayRequest(tr("Table with %1 rows was copied to the clipboard.").arg(table.size()), 5000);
        setActive(false);
        event->accept();
    }
}

PDFTextTable PDFSelectTableTool::createTable()
{
    // Create table cells
    struct TableCell
    {
        size_t row = 0;
        size_t column = 0;
        QRectF rectangle;
        QString text;
    };

    std::vector<TableCell> tableCells;
    std::vector<PDFReal> horizontalBreaks = m_horizontalBreaks;
    std::vector<PDFReal> verticalBreaks = m_verticalBreaks;

    horizontalBreaks.insert(horizontalBreaks.begin(), m_pickedRectangle.left());
    horizontalBreaks.push_back(m_pickedRectangle.right());

    verticalBreaks.insert(verticalBreaks.begin(), m_pickedRectangle.top());
    verticalBreaks.push_back(m_pickedRectangle.bottom());

    tableCells.reserve((horizontalBreaks.size() - 1) * (verticalBreaks.size() - 1));
    for (size_t rowIndex = 1; rowIndex < verticalBreaks.size(); ++rowIndex)
    {
        const PDFReal top = verticalBreaks[rowIndex - 1];
        const PDFReal bottom = verticalBreaks[rowIndex];
        const PDFReal height = bottom - top;

        for (size_t columnIndex = 1; columnIndex < horizontalBreaks.size(); ++columnIndex)
        {
            const PDFReal left = horizontalBreaks[columnIndex - 1];
            const PDFReal right = horizontalBreaks[columnIndex];
            const PDFReal width = right - left;

            TableCell cell;
            cell.row = rowIndex;
            cell.column = columnIndex;
            cell.rectangle = QRectF(left, top, width, height);

            // Text is selected from the displayed top left corner of the cell to the bottom right one
            const bool isSideways = m_rotation == PageRotation::Rotate90 || m_rotation == PageRotation::Rotate270;
            const QPointF startPoint = isSideways ? cell.rectangle.topLeft() : cell.rectangle.bottomLeft();
            const QPointF endPoint = isSideways ? cell.rectangle.bottomRight() : cell.rectangle.topRight();
            PDFTextSelection textSelection = m_textLayout.createTextSelection(m_pageIndex, startPoint, endPoint, Qt::yellow, true);
            cell.text = m_textLayout.getTextFromSelection(textSelection, m_pageIndex).trimmed();
            cell.text = cell.text.simplified();

            tableCells.push_back(cell);
        }
    }

    // Rows and columns are ordered as they are displayed (from the top left corner)
    const bool isRowReversed = m_rotation == PageRotation::None || m_rotation == PageRotation::Rotate270;
    const bool isColumnReversed = m_rotation == PageRotation::Rotate180 || m_rotation == PageRotation::Rotate270;
    for (TableCell& cell : tableCells)
    {
        if (isRowReversed)
        {
            cell.row = verticalBreaks.size() - cell.row;
        }
        if (isColumnReversed)
        {
            cell.column = horizontalBreaks.size() - cell.column;
        }
    }

    if (m_isTransposed)
    {
        auto comparator = [](const TableCell& left, const TableCell right)
        {
            return std::make_pair(left.column, left.row) < std::make_pair(right.column, right.row);
        };
        std::sort(tableCells.begin(), tableCells.end(), comparator);
    }
    else
    {
        auto comparator = [](const TableCell& left, const TableCell right)
        {
            return std::make_pair(left.row, left.column) < std::make_pair(right.row, right.column);
        };
        std::sort(tableCells.begin(), tableCells.end(), comparator);
    }

    // Rows of the table (columns of the page, if the table is transposed)
    PDFTextTable table;
    size_t lastKey = 0;
    for (const TableCell& tableCell : tableCells)
    {
        const size_t key = m_isTransposed ? tableCell.column : tableCell.row;
        if (table.empty() || key != lastKey)
        {
            table.emplace_back();
            lastKey = key;
        }
        table.back() << tableCell.text;
    }

    return table;
}

void PDFSelectTableTool::setActiveImpl(bool active)
{
    BaseClass::setActiveImpl(active);

    if (active)
    {
        addTool(m_pickTool);
    }
    else
    {
        // Clear all data
        setPageIndex(-1);
        setPickedRectangle(QRectF());
        setTextLayout(PDFTextLayout());

        m_isTransposed = false;
        m_horizontalBreaks.clear();
        m_verticalBreaks.clear();
        m_rotation = PageRotation::None;

        if (getTopToolstackTool())
        {
            removeTool();
        }
    }
}

void PDFSelectTableTool::onRectanglePicked(PDFInteger pageIndex, QRectF pageRectangle)
{
    removeTool();

    setPageIndex(pageIndex);
    setPickedRectangle(pageRectangle);
    setTextLayout(getProxy()->getTextLayoutCompiler()->createTextLayout(pageIndex));

    const PDFPage* page = getDocument()->getCatalog()->getPage(pageIndex);
    const PageRotation rotation = getPageRotationCombined(page->getPageRotation(), getProxy()->getPageRotation());
    switch (rotation)
    {
        case pdf::PageRotation::None:
        case pdf::PageRotation::Rotate180:
            m_isTransposed = false;
            break;

        case pdf::PageRotation::Rotate90:
        case pdf::PageRotation::Rotate270:
            m_isTransposed = true;
            break;

        default:
            Q_ASSERT(false);
            break;
    }

    m_rotation = rotation;
    autodetectTableGeometry();

    Q_EMIT messageDisplayRequest(tr("Table region was selected. Use left/right mouse buttons to add/remove rows/columns, then press Enter to copy the table (pastes into Excel cells) or Ctrl+S to save it as an Excel workbook."), 5000);
}

void PDFSelectTableTool::autodetectTableGeometry()
{
    // Strategy: for horizontal/vertical direction,
    // detect columns/rows as follow: create overlap
    // graph for each direction, detect overlap components.
    // Then, remove "bridges" - rectangles overlapping
    // two other rectangles, and these two rectangles
    // does not overlap. These bridges are often header
    // rows / columns.

    // Detect text rectangles - divide them by lines
    std::vector<QRectF> rectangles;

    for (const PDFTextBlock& textBlock : m_textLayout.getTextBlocks())
    {
        for (const PDFTextLine& textLine : textBlock.getLines())
        {
            QRectF boundingRect = textLine.getBoundingBox().boundingRect();

            if (!m_pickedRectangle.contains(boundingRect))
            {
                continue;
            }

            rectangles.push_back(boundingRect);
        }
    }

    auto createComponents = [&](bool isHorizontal) -> std::vector<QRectF>
    {
        std::vector<QRectF> resultComponents;
        std::map<size_t, std::set<size_t>> isOverlappedGraph;

        // Create graph of overlapped rectangles
        for (size_t i = 0; i < rectangles.size(); ++i)
        {
            isOverlappedGraph[i].insert(i);

            for (size_t j = i + 1; j < rectangles.size(); ++j)
            {
                const QRectF& leftRect = rectangles[i];
                const QRectF& rightRect = rectangles[j];

                if ((isHorizontal && isRectangleHorizontallyOverlapped(leftRect, rightRect)) ||
                    (!isHorizontal && isRectangleVerticallyOverlapped(leftRect, rightRect)))
                {
                    isOverlappedGraph[i].insert(j);
                    isOverlappedGraph[j].insert(i);
                }
            }
        }

        std::set<size_t> bridges;

        // Detect bridges, i bridge <=> exist k,j, where isOverlappedGraph[i] has { k, j },
        // and isOverlappedGraph[k] has not j. Second check is not neccessary, because
        // graph is undirectional - if j is in isOverlappedGraph[k], then k is in isOverlappedGraph[j].

        for (size_t i = 0; i < rectangles.size(); ++i)
        {
            bool isBridge = false;

            for (size_t k : isOverlappedGraph[i])
            {
                if (k == i)
                {
                    continue;
                }

                for (size_t j : isOverlappedGraph[i])
                {
                    if (k == j)
                    {
                        continue;
                    }

                    if (!isOverlappedGraph[k].count(j))
                    {
                        isBridge = true;
                        break;
                    }
                }

                if (isBridge)
                {
                    break;
                }
            }

            if (isBridge)
            {
                bridges.insert(i);
            }
        }

        // Remove bridges from overlapped graph
        for (const size_t i : bridges)
        {
            isOverlappedGraph.erase(i);
        }

        for (auto& item : isOverlappedGraph)
        {
            std::set<size_t> result;
            std::set_difference(item.second.begin(), item.second.end(), bridges.begin(), bridges.end(), std::inserter(result, result.end()));
            item.second = std::move(result);
        }

        // Now, each component is a clique
        std::set<size_t> visited;

        for (auto& item : isOverlappedGraph)
        {
            if (visited.count(item.first))
            {
                continue;
            }
            visited.insert(item.second.begin(), item.second.end());

            QRectF boundingRectangle;
            for (size_t i : item.second)
            {
                boundingRectangle = boundingRectangle.united(rectangles[i]);
            }

            if (!boundingRectangle.isEmpty())
            {
                resultComponents.push_back(boundingRectangle);
            }
        }

        return resultComponents;
    };

    // Columns
    m_horizontalBreaks.clear();
    std::vector<QRectF> columnComponents = createComponents(true);
    std::sort(columnComponents.begin(), columnComponents.end(), [](const auto& left, const auto& right) { return left.center().x() < right.center().x(); });
    for (size_t i = 1; i < columnComponents.size(); ++i)
    {
        const qreal start = columnComponents[i - 1].right();
        const qreal end = columnComponents[i].left();
        const qreal middle = (start + end) * 0.5;
        m_horizontalBreaks.push_back(middle);
    }

    // Rows
    m_verticalBreaks.clear();
    std::vector<QRectF> rowComponents = createComponents(false);
    std::sort(rowComponents.begin(), rowComponents.end(), [](const auto& left, const auto& right) { return left.center().y() < right.center().y(); });
    for (size_t i = 1; i < rowComponents.size(); ++i)
    {
        const qreal start = rowComponents[i - 1].bottom();
        const qreal end = rowComponents[i].top();
        const qreal middle = (start + end) * 0.5;
        m_verticalBreaks.push_back(middle);
    }
}

bool PDFSelectTableTool::isTablePicked() const
{
    return m_pageIndex != -1 && !m_pickedRectangle.isEmpty();
}

void PDFSelectTableTool::setTextLayout(PDFTextLayout&& newTextLayout)
{
    m_textLayout = std::move(newTextLayout);
}

void PDFSelectTableTool::setPageIndex(PDFInteger newPageIndex)
{
    m_pageIndex = newPageIndex;
}

void PDFSelectTableTool::setPickedRectangle(const QRectF& newPickedRectangle)
{
    m_pickedRectangle = newPickedRectangle;
}

}   // namespace pdf
