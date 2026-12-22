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


#ifndef PDFAGENTCONNECTION_H
#define PDFAGENTCONNECTION_H

#include "pdfviewerglobal.h"
#include "pdfagentserver.h"

#include <QDialog>
#include <QObject>

#include <functional>
#include <memory>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

namespace pdf
{
class PDFAgentHttpServer;
class PDFDocument;
}

namespace pdfviewer
{
class PDFEditorMainWindow;

/// Settings of the agent connection (group Agent of the application settings)
struct PDF4QTLIBGUILIBSHARED_EXPORT PDFAgentConnectionSettings
{
    /// Agents on this computer can use the editor (local socket / named pipe)
    bool enabled = false;

    /// Agents in a cloud can use the editor through a tunnel (HTTP on the loopback interface)
    bool httpEnabled = false;
    int httpPort = 8765;
    QByteArray httpToken;

    static PDFAgentConnectionSettings load();
    void save() const;
};

/// Agent connection of the editor: AI agents (Grok Bot, Claude Desktop, Claude Code, ...)
/// use the tools of the editor with the document of the current tab - the tools of the
/// AI assistant, tools opening and saving the documents, adding and removing markups,
/// exporting the takeoff and the tools of the plugins (fixture count, measurements).
/// The editor windows create a single controller, the editors reach it by \ref getInstance.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFAgentController : public QObject, public pdf::PDFAgentHost
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAgentController(QObject* parent);
    virtual ~PDFAgentController() override;

    /// Returns the controller of the application (nullptr, if there is none)
    static PDFAgentController* getInstance();

    /// Returns the controller of the window with tabs, which holds the widget
    static PDFAgentController* getInstance(const QWidget* widget);

    using EditorsFunction = std::function<std::vector<PDFEditorMainWindow*>()>;
    using CurrentEditorFunction = std::function<PDFEditorMainWindow*()>;
    using OpenFunction = std::function<void(const QString&, std::function<void(PDFEditorMainWindow*)>)>;

    /// Sets the functions giving the editors (tabs), the current editor and opening a document
    void setEditorFunctions(EditorsFunction editors, CurrentEditorFunction currentEditor, OpenFunction openDocument);

    using ConfirmationHandler = std::function<bool(const QString&)>;

    /// Sets the function asking the user a question of the agent connection (the argument is
    /// the question). A message box is shown by default, no answer in two minutes is a refusal.
    void setConfirmationHandler(ConfirmationHandler handler) { m_confirmationHandler = std::move(handler); }

    /// Asks the user, if the agent can use files on another computer. The answer Yes is
    /// valid for all files of the server, until the editor is closed.
    /// \returns true for files on this computer
    bool confirmFileAccess(const QString& fileName);

    /// Asks the user, if the agent can replace the file
    bool confirmOverwrite(const QString& fileName);

    /// Starts or stops the connections by the settings, the settings are stored
    /// \param settings Settings
    /// \param errorMessage Errors of the connections, which can't be started
    /// \returns true, if all enabled connections have been started
    bool applySettings(const PDFAgentConnectionSettings& settings, QString* errorMessage);

    const PDFAgentConnectionSettings& getSettings() const { return m_settings; }

    pdf::PDFAgentServer* getServer() const { return m_server; }
    pdf::PDFAgentHttpServer* getHttpServer() const { return m_httpServer; }

    /// Returns the text of the state of the connections
    QString getStatusText() const;

    /// Returns the path of the command line program Pdf4QtAgent
    static QString getAgentProgramPath();

    /// Shows the settings of the agent connection
    void showDialog(QWidget* parent);

    virtual pdf::PDFAssistantTools getAgentTools() override;
    virtual std::shared_ptr<pdf::PDFAssistantToolContext> getAgentContext() override;
    virtual void onAgentToolUsed(const QString& name, const pdf::PDFAssistantToolResult& result) override;

    /// Returns the tools of the editor (documents, markups, the tools of the assistant and of the plugins)
    pdf::PDFAssistantTools createEditorTools(PDFEditorMainWindow* editor);

signals:
    /// State of the connections has been changed
    void statusChanged();

private:
    pdf::PDFAssistantTools createApplicationTools();
    bool confirm(const QString& question);
    PDFEditorMainWindow* getCurrentEditor() const;
    QString getEditorFileName(const PDFEditorMainWindow* editor) const;

    static std::vector<PDFAgentController*> s_controllers;

    pdf::PDFAgentServer* m_server;
    pdf::PDFAgentHttpServer* m_httpServer;
    PDFAgentConnectionSettings m_settings;

    EditorsFunction m_editors;
    CurrentEditorFunction m_currentEditor;
    OpenFunction m_openDocument;
    ConfirmationHandler m_confirmationHandler;
    QStringList m_confirmedServers;

    /// Context of the tools (copy of the document of the editor)
    std::shared_ptr<pdf::PDFAssistantToolContext> m_context;
    const PDFEditorMainWindow* m_contextEditor = nullptr;
    pdf::PDFDocumentPointer m_contextDocument; ///< Held, so the address of the document is not used by another one
};

/// Settings of the agent connection with the instructions for the agents
class PDF4QTLIBGUILIBSHARED_EXPORT PDFAgentConnectionDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit PDFAgentConnectionDialog(PDFAgentController* controller, QWidget* parent);
    virtual ~PDFAgentConnectionDialog() override;

    virtual void accept() override;

    /// Returns the settings of the widgets
    PDFAgentConnectionSettings getSettings() const;

    /// Returns the text of the instructions for Grok Bot (commands of Pdf4QtAgent)
    static QString getCommandInstructions(const QString& programPath);

    /// Returns the MCP configuration of Claude Desktop, Cursor, ...
    static QString getMcpConfiguration(const QString& programPath);

    /// Returns the instructions of the internet connection
    static QString getTunnelInstructions(int port, const QByteArray& token);

private:
    void updateUi();

    PDFAgentController* m_controller;
    QCheckBox* m_enabledCheckBox;
    QLabel* m_statusLabel;
    QPlainTextEdit* m_commandsEdit;
    QPlainTextEdit* m_mcpEdit;
    QCheckBox* m_httpCheckBox;
    QSpinBox* m_portSpinBox;
    QLineEdit* m_tokenEdit;
    QPlainTextEdit* m_tunnelEdit;
};

}   // namespace pdfviewer

#endif // PDFAGENTCONNECTION_H
