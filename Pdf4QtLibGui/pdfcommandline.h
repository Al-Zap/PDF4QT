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


#ifndef PDFCOMMANDLINE_H
#define PDFCOMMANDLINE_H

#include "pdfviewerglobal.h"
#include "pdfdocumentdrawinterface.h"

#include <QWidget>
#include <QPointer>
#include <QAction>

#include <functional>
#include <vector>

class QLabel;
class QLineEdit;

namespace pdfviewer
{

/// Command line of the editor, as a CAD application has it. The user types the
/// short name of a command (L line, PL polyline, M move, CO copy, RO rotate...)
/// anywhere in the page and presses Enter or Space; nothing has to be clicked
/// first. Enter or Space without a typed text repeats the last command. Esc
/// clears the typed text. The names follow AutoCAD; a text, which is not a name
/// of the table, runs the command with that single key shortcut, or the command
/// found by its name ("cloud", "highlight"). While the user types, the commands
/// matching the text are listed next to it - the first one is run by Enter.
///
/// The command line only finds and triggers the actions of the editor, it knows
/// nothing about what they do. It is an input interface of the page after the
/// tools and the forms, which get their keys first (a typed length of a measurement
/// or a text of a form field is not a command), and before the selection of the
/// markups: Enter repeats the last command also with a selected markup, as in
/// a CAD application (F2 and a double click open the properties of the markup).
class PDF4QTLIBGUILIBSHARED_EXPORT PDFCommandLine : public QWidget, public pdf::IDrawWidgetInputInterface
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFCommandLine(QWidget* parent);
    virtual ~PDFCommandLine() override;

    /// Name of a command
    struct Alias
    {
        const char* alias = nullptr;        ///< Typed name (capitals)
        const char* actionName = nullptr;   ///< Object name of the action
    };

    /// Option of a running command: a text typed while the action is checked
    struct Option
    {
        const char* runningActionName = nullptr;    ///< Object name of the checked action
        const char* option = nullptr;               ///< Typed text
        const char* actionName = nullptr;           ///< Object name of the action, which is run
    };

    /// Command offered for a typed text
    struct Suggestion
    {
        QString alias;          ///< Name, which runs the command
        QAction* action = nullptr;
    };

    using ActionProvider = std::function<std::vector<QAction*>()>;
    using ActionSearch = std::function<QAction*(const QString&)>;

    /// Returns the names of the commands
    static const std::vector<Alias>& getAliases();

    /// Returns the options of the running commands
    static const std::vector<Option>& getOptions();

    /// Returns the shortest name of the command with the object name
    /// (empty, if the command has no name)
    static QString getAlias(const QString& actionName);

    /// Sets the function returning the commands of the editor
    void setActionProvider(ActionProvider provider) { m_actionProvider = std::move(provider); }

    /// Sets the function finding a command by its name (command search of the ribbon)
    void setActionSearch(ActionSearch search) { m_actionSearch = std::move(search); }

    /// Sets the function telling, whether a tool is active (Enter and Space then
    /// belong to the tool and do not repeat the last command)
    void setToolActiveFunction(std::function<bool()> function) { m_isToolActive = std::move(function); }

    /// Sets the widget of the page. While a name is being typed, its keys (the next
    /// characters, Enter, Space, Backspace, Esc) belong to the command line before
    /// the running tool gets them, so Enter runs the typed command instead of
    /// finishing the shape of the tool.
    void setPageWidget(QWidget* pageWidget);

    /// Returns the commands offered for the text, the first one is run by Enter.
    /// Commands, which can't be used now, are not offered.
    /// \param text Typed text
    std::vector<Suggestion> getSuggestions(const QString& text) const;

    /// Returns the command, which is run for the typed text, or nullptr
    QAction* findCommand(const QString& text) const;

    /// Returns the typed text
    QString getText() const;

    /// Sets the typed text
    void setText(const QString& text);

    /// Runs the command of the text
    /// \param text Typed text
    /// \returns true, if a command was run
    bool executeText(const QString& text);

    /// Runs the last command again
    /// \returns true, if a command was run
    bool repeatLastCommand();

    /// Returns the last command (run by the command line, or a tool started by the user)
    QAction* getLastCommand() const { return m_lastCommand; }

    /// Sets the last command (a tool started from the ribbon is repeated too)
    void setLastCommand(QAction* action);

    /// Keys typed in the page go to the command line (it is so, when the command line is shown)
    bool isCaptureEnabled() const { return m_isCaptureEnabled; }
    void setCaptureEnabled(bool enabled);

    /// Returns the text of the label next to the typed text
    QString getHintText() const;

    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyReleaseEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void wheelEvent(QWidget* widget, QWheelEvent* event) override;
    virtual QString getTooltip() const override { return QString(); }
    virtual const std::optional<QCursor>& getCursor() const override { return m_cursor; }
    virtual int getInputPriority() const override { return FormPriority + 5; }

    virtual bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    /// A command was run by the command line
    void commandExecuted(QAction* action);

    /// The keyboard focus should return to the page
    void pageFocusRequested();

private:
    enum class KeyKind
    {
        None,       ///< The key does not belong to the command line
        Character,  ///< Character of a name
        Backspace,
        Clear,      ///< Esc with a typed text
        Execute,    ///< Enter or Space with a typed text
        Repeat      ///< Enter or Space without a typed text
    };

    KeyKind getKeyKind(const QKeyEvent* event) const;

    /// Returns the action with the object name, or nullptr
    QAction* findAction(const QString& actionName) const;

    /// Returns the action with the single key shortcut
    QAction* findActionByShortcut(const QString& text) const;

    /// Runs the action
    bool execute(QAction* action);

    void onTextEdited();
    void onReturnPressed();
    void updateHint();

    /// Returns the name of the command shown to the user
    static QString getCommandName(const QAction* action);

    /// Returns the typed text as the name of a command
    static QString normalize(const QString& text);

    QLabel* m_promptLabel = nullptr;
    QLineEdit* m_lineEdit = nullptr;
    QLabel* m_hintLabel = nullptr;
    ActionProvider m_actionProvider;
    ActionSearch m_actionSearch;
    std::function<bool()> m_isToolActive;
    QPointer<QWidget> m_pageWidget;
    QPointer<QAction> m_lastCommand;
    QString m_unknownText;
    bool m_isCaptureEnabled = true;
    std::optional<QCursor> m_cursor;
};

}   // namespace pdfviewer

#endif // PDFCOMMANDLINE_H
