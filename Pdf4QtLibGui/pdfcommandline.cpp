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


#include "pdfcommandline.h"
#include "pdfactioncombobox.h"
#include "pdfwidgetutils.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>

#include "pdfdbgheap.h"

namespace pdfviewer
{

PDFCommandLine::PDFCommandLine(QWidget* parent) :
    BaseClass(parent)
{
    setObjectName("cadCommandLine");

    QHBoxLayout* layout = new QHBoxLayout(this);
    const int margin = pdf::PDFWidgetUtils::scaleDPI_x(this, 6);
    layout->setContentsMargins(margin, 2, margin, 2);
    layout->setSpacing(margin);

    m_promptLabel = new QLabel(tr("Command:"), this);
    m_promptLabel->setObjectName("cadCommandLinePrompt");
    layout->addWidget(m_promptLabel);

    m_lineEdit = new QLineEdit(this);
    m_lineEdit->setObjectName("cadCommandLineEdit");
    m_lineEdit->setFixedWidth(pdf::PDFWidgetUtils::scaleDPI_x(this, 150));
    m_lineEdit->setFocusPolicy(Qt::ClickFocus);
    m_lineEdit->setClearButtonEnabled(true);
    m_lineEdit->setPlaceholderText(tr("Type a command"));
    m_lineEdit->setToolTip(tr("Type the short name of a command anywhere in the page (L line, PL polyline, REC rectangle, C circle, M move, CO copy, RO rotate, MI mirror, SC scale, TR trim, O offset, E erase, DI distance, Z zoom) and press Enter or Space. Enter or Space alone repeats the last command, Esc cancels."));
    m_lineEdit->installEventFilter(this);
    layout->addWidget(m_lineEdit);

    m_hintLabel = new QLabel(this);
    m_hintLabel->setObjectName("cadCommandLineHint");
    m_hintLabel->setTextFormat(Qt::RichText);
    m_hintLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_hintLabel, 1);

    connect(m_lineEdit, &QLineEdit::textChanged, this, &PDFCommandLine::onTextEdited);
    connect(m_lineEdit, &QLineEdit::returnPressed, this, &PDFCommandLine::onReturnPressed);

    updateHint();
}

PDFCommandLine::~PDFCommandLine()
{

}

const std::vector<PDFCommandLine::Alias>& PDFCommandLine::getAliases()
{
    // Jakub Melka: the names follow AutoCAD, so a CAD user does not have to learn
    // them. The first name of an action is the one shown to the user. Commands,
    // which the editor does not have (or a plugin is not loaded), are skipped.
    static const std::vector<Alias> aliases =
    {
        // Draw
        { "L", "actionCreateStraightLine" },
        { "LINE", "actionCreateStraightLine" },
        { "PL", "actionCreatePolyline" },
        { "PLINE", "actionCreatePolyline" },
        { "REC", "actionCreateRectangle" },
        { "RECTANG", "actionCreateRectangle" },
        { "RECTANGLE", "actionCreateRectangle" },
        { "C", "actionCreateCircle" },
        { "CIRCLE", "actionCreateCircle" },
        { "EL", "actionCreateEllipse" },
        { "ELLIPSE", "actionCreateEllipse" },
        { "POL", "actionCreatePolygon" },
        { "POLYGON", "actionCreatePolygon" },
        { "LE", "actionCreateArrow" },
        { "LEADER", "actionCreateArrow" },
        { "ARROW", "actionCreateArrow" },
        { "RC", "actionCreateCloudRectangle" },
        { "REVCLOUD", "actionCreateCloudRectangle" },
        { "CLOUD", "actionCreateCloudRectangle" },
        { "RCP", "actionCreateCloudPolygon" },
        { "SK", "actionCreateFreehandCurve" },
        { "SKETCH", "actionCreateFreehandCurve" },
        { "T", "actionInlineText" },
        { "MT", "actionInlineText" },
        { "DT", "actionInlineText" },
        { "TEXT", "actionInlineText" },
        { "MTEXT", "actionInlineText" },
        { "NOTE", "actionStickyNoteComment" },

        // Modify
        { "M", "actionCadMove" },
        { "MOVE", "actionCadMove" },
        { "CO", "actionCadCopy" },
        { "CP", "actionCadCopy" },
        { "COPY", "actionCadCopy" },
        { "RO", "actionCadRotate" },
        { "ROTATE", "actionCadRotate" },
        { "MI", "actionCadMirror" },
        { "MIRROR", "actionCadMirror" },
        { "SC", "actionCadScale" },
        { "SCALE", "actionCadScale" },
        { "TR", "actionCadTrim" },
        { "TRIM", "actionCadTrim" },
        { "E", "actionCadErase" },
        { "ERASE", "actionCadErase" },
        { "DEL", "actionCadErase" },
        { "DELETE", "actionCadErase" },
        { "O", "dimensiontool_OffsetAction" },
        { "OFFSET", "dimensiontool_OffsetAction" },
        { "F", "dimensiontool_RoundCornersAction" },
        { "FILLET", "dimensiontool_RoundCornersAction" },
        { "AR", "dimensiontool_MultiplyAction" },
        { "ARRAY", "dimensiontool_MultiplyAction" },
        { "U", "actionUndo" },
        { "UNDO", "actionUndo" },
        { "REDO", "actionRedo" },

        // Measure
        { "DI", "dimensiontool_LinearAction" },
        { "DIST", "dimensiontool_LinearAction" },
        { "DLI", "dimensiontool_LinearAction" },
        { "MEA", "actionMeasureLastUsed" },
        { "MEASURE", "actionMeasureLastUsed" },
        { "DPL", "dimensiontool_PolylineAction" },
        { "AA", "dimensiontool_AreaAction" },
        { "AREA", "dimensiontool_AreaAction" },
        { "DAN", "dimensiontool_AngleAction" },
        { "DRA", "dimensiontool_CircleRadiusAction" },
        { "DDI", "dimensiontool_CircleDiameterAction" },
        { "CAL", "dimensiontool_CalibrateAction" },
        { "COUNT", "fixturecount_CountAction" },

        // View
        { "Z", "actionZoomBox" },
        { "ZOOM", "actionZoomBox" },
        { "ZW", "actionZoomBox" },
        { "ZE", "actionFitPage" },
        { "ZA", "actionFitPage" },
        { "P", "actionHandTool" },
        { "PAN", "actionHandTool" },

        // File
        { "PLOT", "actionPrint" },
        { "PRINT", "actionPrint" },
        { "SAVE", "actionSave" },
        { "QSAVE", "actionSave" },
        { "SAVEAS", "actionSave_As" },
        { "OPEN", "actionOpen" },
        { "FIND", "actionFind" },
        { "OP", "actionOptions" },
        { "OPTIONS", "actionOptions" },

        // Drafting aids
        { "OS", "actionCadObjectSnap" },
        { "OSNAP", "actionCadObjectSnap" },
        { "ORTHO", "actionCadOrtho" },
        { "POLAR", "actionCadPolar" }
    };

    return aliases;
}

const std::vector<PDFCommandLine::Option>& PDFCommandLine::getOptions()
{
    // Zoom is followed by its option in the CAD programs: Z, Enter, E, Enter,
    // and Trim by T, which chooses the cutting edges
    static const std::vector<Option> options =
    {
        { "actionZoomBox", "E", "actionFitPage" },
        { "actionZoomBox", "A", "actionFitPage" },
        { "actionZoomBox", "W", "actionZoomBox" },
        { "actionCadTrim", "T", "actionCadTrimEdges" }
    };

    return options;
}

QString PDFCommandLine::getAlias(const QString& actionName)
{
    for (const Alias& alias : getAliases())
    {
        if (actionName == QLatin1String(alias.actionName))
        {
            return QString::fromLatin1(alias.alias);
        }
    }

    return QString();
}

QString PDFCommandLine::normalize(const QString& text)
{
    return text.trimmed().toUpper();
}

QString PDFCommandLine::getCommandName(const QAction* action)
{
    return action ? PDFActionComboBox::getActionName(action) : QString();
}

QAction* PDFCommandLine::findAction(const QString& actionName) const
{
    if (!m_actionProvider)
    {
        return nullptr;
    }

    for (QAction* action : m_actionProvider())
    {
        if (action && action->objectName() == actionName)
        {
            return action;
        }
    }

    return nullptr;
}

QAction* PDFCommandLine::findActionByShortcut(const QString& text) const
{
    if (!m_actionProvider || text.size() != 1)
    {
        return nullptr;
    }

    const QKeySequence keySequence(text);
    for (QAction* action : m_actionProvider())
    {
        if (action && action->shortcuts().contains(keySequence))
        {
            return action;
        }
    }

    return nullptr;
}

std::vector<PDFCommandLine::Suggestion> PDFCommandLine::getSuggestions(const QString& text) const
{
    std::vector<Suggestion> suggestions;

    const QString name = normalize(text);
    if (name.isEmpty())
    {
        return suggestions;
    }

    auto addSuggestion = [&suggestions](const QString& alias, QAction* action, bool isFirst)
    {
        if (!action || !action->isEnabled())
        {
            return;
        }

        // A command is offered once, by the name nearest to the typed text
        for (const Suggestion& suggestion : suggestions)
        {
            if (suggestion.action == action)
            {
                return;
            }
        }

        if (isFirst)
        {
            suggestions.insert(suggestions.begin(), Suggestion{ alias, action });
        }
        else
        {
            suggestions.push_back(Suggestion{ alias, action });
        }
    };

    // 1) Option of the running command
    for (const Option& option : getOptions())
    {
        if (name == QLatin1String(option.option))
        {
            const QAction* runningAction = findAction(QString::fromLatin1(option.runningActionName));
            if (runningAction && runningAction->isCheckable() && runningAction->isChecked())
            {
                addSuggestion(name, findAction(QString::fromLatin1(option.actionName)), false);
                return suggestions;
            }
        }
    }

    // 2) The name of a command
    for (const Alias& alias : getAliases())
    {
        if (name == QLatin1String(alias.alias))
        {
            addSuggestion(name, findAction(QString::fromLatin1(alias.actionName)), false);
        }
    }

    // 3) A command with this single key shortcut (if the key is not a name)
    if (suggestions.empty())
    {
        addSuggestion(name, findActionByShortcut(name), false);
    }

    // 4) Names starting with the typed text, the shorter names first
    std::vector<const Alias*> startingAliases;
    for (const Alias& alias : getAliases())
    {
        const QLatin1String aliasName(alias.alias);
        if (aliasName.size() > name.size() && aliasName.startsWith(name))
        {
            startingAliases.push_back(&alias);
        }
    }

    std::stable_sort(startingAliases.begin(), startingAliases.end(), [](const Alias* left, const Alias* right)
    {
        return qstrlen(left->alias) < qstrlen(right->alias);
    });

    for (const Alias* alias : startingAliases)
    {
        addSuggestion(QString::fromLatin1(alias->alias), findAction(QString::fromLatin1(alias->actionName)), false);
    }

    // 5) A command found by its name. Short texts are names of the table only,
    //    otherwise a mistyped name would run a command the user did not mean.
    if (suggestions.empty() && name.size() >= 3 && m_actionSearch)
    {
        addSuggestion(name, m_actionSearch(text.trimmed()), false);
    }

    return suggestions;
}

QAction* PDFCommandLine::findCommand(const QString& text) const
{
    const QString name = normalize(text);
    const std::vector<Suggestion> suggestions = getSuggestions(text);
    if (suggestions.empty())
    {
        return nullptr;
    }

    // A name, which only starts with the typed text, is not run - "RE" is not REC
    const Suggestion& suggestion = suggestions.front();
    return suggestion.alias == name ? suggestion.action : nullptr;
}

QString PDFCommandLine::getText() const
{
    return m_lineEdit->text();
}

void PDFCommandLine::setText(const QString& text)
{
    m_lineEdit->setText(text);
}

bool PDFCommandLine::execute(QAction* action)
{
    if (!action || !action->isEnabled())
    {
        return false;
    }

    m_unknownText.clear();
    m_lineEdit->clear();
    setLastCommand(action);

    const bool wasChecked = action->isCheckable() && action->isChecked();
    const bool wasToolActive = m_isToolActive && m_isToolActive();

    action->trigger();

    // A checked tool is started again (the user wants to draw the next line). A switch,
    // such as Dim Drawing or a panel, is only switched - it does not stop the tool.
    if (wasChecked && wasToolActive && !action->isChecked() && !m_isToolActive())
    {
        action->trigger();
    }

    Q_EMIT commandExecuted(action);
    updateHint();
    return true;
}

bool PDFCommandLine::executeText(const QString& text)
{
    if (normalize(text).isEmpty())
    {
        return repeatLastCommand();
    }

    QAction* action = findCommand(text);
    if (!action)
    {
        m_unknownText = text.trimmed();
        updateHint();
        return false;
    }

    return execute(action);
}

bool PDFCommandLine::repeatLastCommand()
{
    return execute(m_lastCommand);
}

void PDFCommandLine::setLastCommand(QAction* action)
{
    if (!action || action->property("cadSwitch").toBool())
    {
        // A switch (object snap, ortho mode) is not a command to repeat
        return;
    }

    m_lastCommand = action;
    updateHint();
}

void PDFCommandLine::setCaptureEnabled(bool enabled)
{
    m_isCaptureEnabled = enabled;
}

QString PDFCommandLine::getHintText() const
{
    return m_hintLabel->text();
}

void PDFCommandLine::onTextEdited()
{
    m_unknownText.clear();

    // The names are capitals, as in the CAD programs
    const QString text = m_lineEdit->text();
    const QString upperText = text.toUpper();
    if (text != upperText)
    {
        const int cursorPosition = m_lineEdit->cursorPosition();
        m_lineEdit->setText(upperText);
        m_lineEdit->setCursorPosition(cursorPosition);
        return;
    }

    updateHint();
}

void PDFCommandLine::onReturnPressed()
{
    if (executeText(m_lineEdit->text()))
    {
        Q_EMIT pageFocusRequested();
    }
}

void PDFCommandLine::updateHint()
{
    if (!m_hintLabel)
    {
        return;
    }

    const QString text = m_lineEdit->text();
    if (normalize(text).isEmpty())
    {
        if (m_lastCommand)
        {
            m_hintLabel->setText(tr("Enter or Space repeats <b>%1</b>").arg(getCommandName(m_lastCommand).toHtmlEscaped()));
        }
        else
        {
            m_hintLabel->setText(tr("L line &nbsp; PL polyline &nbsp; REC rectangle &nbsp; M move &nbsp; CO copy &nbsp; RO rotate &nbsp; E erase &nbsp; DI distance &nbsp; then Enter or Space"));
        }
        return;
    }

    if (!m_unknownText.isEmpty())
    {
        m_hintLabel->setText(tr("Unknown command \"%1\". Esc clears it.").arg(m_unknownText.toHtmlEscaped()));
        return;
    }

    const QString name = normalize(text);
    const std::vector<Suggestion> suggestions = getSuggestions(text);
    if (suggestions.empty())
    {
        m_hintLabel->setText(tr("No command starts with \"%1\"").arg(name.toHtmlEscaped()));
        return;
    }

    QStringList items;
    const size_t count = qMin<size_t>(suggestions.size(), 6);
    for (size_t i = 0; i < count; ++i)
    {
        const Suggestion& suggestion = suggestions[i];
        const QString item = QStringLiteral("%1 %2").arg(suggestion.alias.toHtmlEscaped(), getCommandName(suggestion.action).toHtmlEscaped());

        // The command, which Enter runs, is bold
        const bool isRun = i == 0 && suggestion.alias == name;
        items << (isRun ? QStringLiteral("<b>%1</b>").arg(item) : item);
    }

    m_hintLabel->setText(items.join(QStringLiteral(" &nbsp;·&nbsp; ")));
}

PDFCommandLine::KeyKind PDFCommandLine::getKeyKind(const QKeyEvent* event) const
{
    if (!m_isCaptureEnabled || !isVisible())
    {
        return KeyKind::None;
    }

    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
    {
        return KeyKind::None;
    }

    const bool hasText = !m_lineEdit->text().isEmpty();
    switch (event->key())
    {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
        {
            if (hasText)
            {
                return KeyKind::Execute;
            }

            // Enter and Space of a running tool finish its shape, they do not start it again
            const bool isToolActive = m_isToolActive && m_isToolActive();
            return (m_lastCommand && m_lastCommand->isEnabled() && !isToolActive) ? KeyKind::Repeat : KeyKind::None;
        }

        case Qt::Key_Escape:
            return hasText ? KeyKind::Clear : KeyKind::None;

        case Qt::Key_Backspace:
            return hasText ? KeyKind::Backspace : KeyKind::None;

        default:
            break;
    }

    const QString text = event->text();
    if (text.size() != 1)
    {
        return KeyKind::None;
    }

    // A name starts with a letter, digits can follow
    const QChar character = text.front();
    const bool isLetter = character.isLetter() && character.unicode() < 128;
    if (isLetter || (hasText && character.isDigit()))
    {
        return KeyKind::Character;
    }

    return KeyKind::None;
}

void PDFCommandLine::shortcutOverrideEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    // The key is not a single key shortcut of a command, it is typed into the command line
    if (getKeyKind(event) != KeyKind::None)
    {
        event->accept();
    }
}

void PDFCommandLine::keyPressEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);

    switch (getKeyKind(event))
    {
        case KeyKind::None:
            return;

        case KeyKind::Character:
            m_lineEdit->setText(m_lineEdit->text() + event->text().toUpper());
            break;

        case KeyKind::Backspace:
        {
            QString text = m_lineEdit->text();
            text.chop(1);
            m_lineEdit->setText(text);
            break;
        }

        case KeyKind::Clear:
            m_lineEdit->clear();
            break;

        case KeyKind::Execute:
            executeText(m_lineEdit->text());
            break;

        case KeyKind::Repeat:
            repeatLastCommand();
            break;
    }

    event->accept();
}

void PDFCommandLine::keyReleaseEvent(QWidget* widget, QKeyEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFCommandLine::mousePressEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFCommandLine::mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFCommandLine::mouseReleaseEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFCommandLine::mouseMoveEvent(QWidget* widget, QMouseEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFCommandLine::wheelEvent(QWidget* widget, QWheelEvent* event)
{
    Q_UNUSED(widget);
    Q_UNUSED(event);
}

void PDFCommandLine::setPageWidget(QWidget* pageWidget)
{
    if (m_pageWidget)
    {
        m_pageWidget->removeEventFilter(this);
    }

    m_pageWidget = pageWidget;

    if (m_pageWidget)
    {
        m_pageWidget->installEventFilter(this);
    }
}

bool PDFCommandLine::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_pageWidget && event->type() == QEvent::MouseButtonPress && !m_lineEdit->text().isEmpty() &&
        static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton)
    {
        // The user goes on by the mouse. A forgotten letter would otherwise take the keys
        // typed into the clicked form field, or the length typed into a tool.
        m_unknownText.clear();
        m_lineEdit->clear();
        updateHint();
    }

    if (watched == m_pageWidget && !m_lineEdit->text().isEmpty() &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress))
    {
        // A name is being typed: its keys are taken before the tools
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        if (getKeyKind(keyEvent) != KeyKind::None)
        {
            if (event->type() == QEvent::KeyPress)
            {
                keyPressEvent(m_pageWidget, keyEvent);
            }

            keyEvent->accept();
            return true;
        }
    }

    if (watched == m_lineEdit && event->type() == QEvent::KeyPress)
    {
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        switch (keyEvent->key())
        {
            case Qt::Key_Escape:
            {
                // Esc clears the typed text and returns to the page
                m_lineEdit->clear();
                Q_EMIT pageFocusRequested();
                return true;
            }

            case Qt::Key_Space:
            {
                // Space is Enter
                onReturnPressed();
                return true;
            }

            default:
                break;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

}   // namespace pdfviewer
