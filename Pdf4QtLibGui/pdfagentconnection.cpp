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


#include "pdfagentconnection.h"
#include "pdfagenttools.h"
#include "pdfassistantwidget.h"
#include "pdfdocumentbuilder.h"
#include "pdfdrawwidget.h"
#include "pdfeditormainwindow.h"
#include "pdflongoperation.h"
#include "pdfplugin.h"
#include "pdfprogramcontroller.h"
#include "pdfutils.h"
#include "pdfwidgettool.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>

#include "pdfdbgheap.h"

namespace pdfviewer
{

std::vector<PDFAgentController*> PDFAgentController::s_controllers;

PDFAgentConnectionSettings PDFAgentConnectionSettings::load()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("Agent");

    PDFAgentConnectionSettings result;
    result.enabled = settings.value("enabled", false).toBool();
    result.httpEnabled = settings.value("httpEnabled", false).toBool();
    result.httpPort = qBound(1, settings.value("httpPort", int(pdf::PDFAgentHttpServer::DEFAULT_PORT)).toInt(), 65535);
    result.httpToken = pdf::PDFAssistantSettings::unprotectKey(settings.value("httpToken").toString()).toLatin1();
    settings.endGroup();
    return result;
}

void PDFAgentConnectionSettings::save() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    settings.beginGroup("Agent");
    settings.setValue("enabled", enabled);
    settings.setValue("httpEnabled", httpEnabled);
    settings.setValue("httpPort", httpPort);
    settings.setValue("httpToken", pdf::PDFAssistantSettings::protectKey(QString::fromLatin1(httpToken)));
    settings.endGroup();
}

PDFAgentController::PDFAgentController(QObject* parent) :
    BaseClass(parent),
    m_server(new pdf::PDFAgentServer(this, this)),
    m_httpServer(new pdf::PDFAgentHttpServer(m_server, this))
{
    s_controllers.push_back(this);

    connect(m_server, &pdf::PDFAgentServer::connectionCountChanged, this, &PDFAgentController::statusChanged);
}

PDFAgentController::~PDFAgentController()
{
    const bool wasServing = m_server->isListening() || m_httpServer->isListening();
    m_httpServer->stop();
    m_server->stop();
    s_controllers.erase(std::remove(s_controllers.begin(), s_controllers.end(), this), s_controllers.end());

    // Another window with tabs takes over the connection of the agents
    if (wasServing && !s_controllers.empty())
    {
        s_controllers.front()->applySettings(PDFAgentConnectionSettings::load(), nullptr);
    }
}

PDFAgentController* PDFAgentController::getInstance()
{
    return s_controllers.empty() ? nullptr : s_controllers.front();
}

PDFAgentController* PDFAgentController::getInstance(const QWidget* widget)
{
    const QWidget* window = widget ? widget->window() : nullptr;
    for (PDFAgentController* controller : s_controllers)
    {
        if (controller->parent() == window)
        {
            return controller;
        }
    }
    return getInstance();
}

void PDFAgentController::setEditorFunctions(EditorsFunction editors, CurrentEditorFunction currentEditor, OpenFunction openDocument)
{
    m_editors = std::move(editors);
    m_currentEditor = std::move(currentEditor);
    m_openDocument = std::move(openDocument);
}

bool PDFAgentController::applySettings(const PDFAgentConnectionSettings& settings, QString* errorMessage)
{
    m_settings = settings;
    if (m_settings.httpEnabled && m_settings.httpToken.size() < 16)
    {
        m_settings.httpToken = pdf::PDFAgentHttpServer::createToken();
    }
    m_settings.save();

    QStringList errors;
    if (m_settings.enabled)
    {
        QString error;
        if (!m_server->start(pdf::PDFAgentServer::getDefaultServerName(), &error))
        {
            errors << error;
        }
    }
    else
    {
        m_server->stop();
    }

    if (m_settings.httpEnabled)
    {
        QString error;
        if (!m_httpServer->start(quint16(m_settings.httpPort), m_settings.httpToken, &error))
        {
            errors << error;
        }
    }
    else
    {
        m_httpServer->stop();
    }

    if (errorMessage)
    {
        *errorMessage = errors.join('\n');
    }

    Q_EMIT statusChanged();
    return errors.isEmpty();
}

QString PDFAgentController::getStatusText() const
{
    QStringList texts;
    if (m_server->isListening())
    {
        const int count = m_server->getConnectionCount();
        texts << (count > 0 ? tr("Agents on this computer: on, %1 connected.").arg(count) : tr("Agents on this computer: on, waiting for an agent."));
    }
    else
    {
        texts << tr("Agents on this computer: off.");
    }

    if (m_httpServer->isListening())
    {
        texts << tr("Internet (tunnel): on, http://localhost:%1/mcp").arg(m_httpServer->getPort());
    }
    else
    {
        texts << tr("Internet (tunnel): off.");
    }

    return texts.join('\n');
}

QString PDFAgentController::getAgentProgramPath()
{
#if defined(Q_OS_WIN)
    const QString name = QStringLiteral("Pdf4QtAgent.exe");
#else
    const QString name = QStringLiteral("Pdf4QtAgent");
#endif
    return QDir::toNativeSeparators(QDir(QCoreApplication::applicationDirPath()).filePath(name));
}

void PDFAgentController::showDialog(QWidget* parent)
{
    PDFAgentConnectionDialog dialog(this, parent);
    dialog.exec();
}

PDFEditorMainWindow* PDFAgentController::getCurrentEditor() const
{
    return m_currentEditor ? m_currentEditor() : nullptr;
}

QString PDFAgentController::getEditorFileName(const PDFEditorMainWindow* editor) const
{
    return editor ? editor->getProgramController()->getOriginalFileName() : QString();
}

std::shared_ptr<pdf::PDFAssistantToolContext> PDFAgentController::getAgentContext()
{
    PDFEditorMainWindow* editor = getCurrentEditor();
    pdf::PDFDocumentPointer documentPointer = editor ? editor->getProgramController()->getDocumentPointer() : pdf::PDFDocumentPointer();
    const pdf::PDFDocument* document = documentPointer.data();
    if (!m_context || m_contextEditor != editor || m_contextDocument != documentPointer)
    {
        // The tools work with their own copy of the document
        m_context = std::make_shared<pdf::PDFAssistantToolContext>(document, QFileInfo(getEditorFileName(editor)).fileName());
        m_contextEditor = editor;
        m_contextDocument = std::move(documentPointer);
    }

    pdf::PDFInteger currentPage = -1;
    if (editor && document)
    {
        const std::vector<pdf::PDFInteger> pages = editor->getProgramController()->getPdfWidget()->getDrawWidget()->getCurrentPages();
        if (!pages.empty())
        {
            currentPage = pages.front();
        }
    }
    m_context->setCurrentPageIndex(currentPage);
    return m_context;
}

void PDFAgentController::onAgentToolUsed(const QString& name, const pdf::PDFAssistantToolResult& result)
{
    Q_UNUSED(name);

    PDFEditorMainWindow* editor = getCurrentEditor();
    if (editor && !result.activity.isEmpty())
    {
        editor->statusBar()->showMessage(tr("AI agent: %1").arg(result.activity), 8000);
    }
}

pdf::PDFAssistantTools PDFAgentController::getAgentTools()
{
    pdf::PDFAssistantTools tools = createApplicationTools();
    if (PDFEditorMainWindow* editor = getCurrentEditor())
    {
        pdf::PDFAssistantTools editorTools = createEditorTools(editor);
        for (pdf::PDFAssistantTool& tool : editorTools)
        {
            const bool exists = std::any_of(tools.cbegin(), tools.cend(), [&tool](const pdf::PDFAssistantTool& existing) { return existing.name == tool.name; });
            if (!exists)
            {
                tools.push_back(std::move(tool));
            }
        }
    }

    if (pdf::PDFLongOperation::isAnyRunning())
    {
        // A command of the editor works with the document, its result replaces the
        // document, so a change made meanwhile would be lost.
        for (pdf::PDFAssistantTool& tool : tools)
        {
            if (tool.mainThread || tool.asyncHandler)
            {
                tool.asyncHandler = nullptr;
                tool.handler = [](pdf::PDFAssistantToolContext&, const QJsonObject&)
                {
                    return pdf::PDFAssistantToolResult::createError(QStringLiteral("The editor is working on a long command. Try it again, when the command is finished."));
                };
            }
        }
    }

    return tools;
}

pdf::PDFAssistantTools PDFAgentController::createApplicationTools()
{
    using Tools = pdf::PDFAssistantDocumentTools;
    pdf::PDFAssistantTools tools;
    QPointer<PDFAgentController> controller(this);

    {
        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("list_open_documents");
        tool.description = QStringLiteral("Lists the documents open in the tabs of the editor (the tools work with the current one).");
        tool.inputSchema = Tools::createSchema(QJsonObject());
        tool.mainThread = true;
        tool.needsDocument = false;
        tool.handler = [controller](pdf::PDFAssistantToolContext&, const QJsonObject&)
        {
            if (!controller || !controller->m_editors)
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The editor is not available."));
            }

            QStringList lines;
            lines << QStringLiteral("tab | file | pages | unsaved changes | current");
            int index = 0;
            const PDFEditorMainWindow* currentEditor = controller->getCurrentEditor();
            for (const PDFEditorMainWindow* editor : controller->m_editors())
            {
                ++index;
                const pdf::PDFDocument* document = editor->getProgramController()->getDocument();
                const QString fileName = controller->getEditorFileName(editor);
                lines << QStringLiteral("%1 | %2 | %3 | %4 | %5").arg(index)
                         .arg(document ? (fileName.isEmpty() ? QStringLiteral("(not saved)") : QDir::toNativeSeparators(fileName)) : QStringLiteral("(empty tab)"))
                         .arg(document ? QString::number(document->getCatalog()->getPageCount()) : QStringLiteral("-"))
                         .arg(editor->getProgramController()->hasUnsavedChanges() ? QStringLiteral("yes") : QStringLiteral("no"))
                         .arg(editor == currentEditor ? QStringLiteral("current") : QString());
            }

            pdf::PDFAssistantToolResult result;
            result.text = lines.join('\n');
            return result;
        };
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["path"] = Tools::createProperty(QStringLiteral("string"), QStringLiteral("Full path of the PDF file; a document already open is shown in its tab"));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("open_document");
        tool.description = QStringLiteral("Opens a PDF file in the editor (in a new tab, if the current tab shows another document) and makes it the current document of the tools.");
        tool.inputSchema = Tools::createSchema(properties, { QStringLiteral("path") });
        tool.mainThread = true;
        tool.needsDocument = false;
        tool.asyncHandler = [controller](pdf::PDFAssistantToolContext&, const QJsonObject& input, std::function<void(pdf::PDFAssistantToolResult)> finished)
        {
            const QString path = input.value("path").toString().trimmed();
            const QFileInfo fileInfo(path);
            if (!controller || !controller->m_openDocument)
            {
                finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("The editor is not available.")));
                return;
            }
            if (!controller->confirmFileAccess(path))
            {
                finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("The user did not allow the file %1.").arg(QDir::toNativeSeparators(path))));
                return;
            }
            if (path.isEmpty() || fileInfo.isRelative() || !fileInfo.isFile())
            {
                finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("The file %1 doesn't exist, give its full path.").arg(QDir::toNativeSeparators(path))));
                return;
            }
            if (fileInfo.suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) != 0)
            {
                finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("Only PDF files can be opened by this tool.")));
                return;
            }

            // The document can't be opened (damaged file, wrong password) - nothing is called back
            std::shared_ptr<bool> isFinished = std::make_shared<bool>(false);
            QTimer::singleShot(120000, controller, [isFinished, finished]()
            {
                if (!*isFinished)
                {
                    *isFinished = true;
                    finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("The document was not opened (the file may be damaged, protected by a password, or the user cancelled the opening).")));
                }
            });

            controller->m_openDocument(fileInfo.absoluteFilePath(), [isFinished, finished, fileInfo](PDFEditorMainWindow* editor)
            {
                if (*isFinished)
                {
                    return;
                }
                *isFinished = true;

                const pdf::PDFDocument* document = editor ? editor->getProgramController()->getDocument() : nullptr;
                if (!document)
                {
                    finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("The document was not opened.")));
                    return;
                }

                pdf::PDFAssistantToolResult result;
                result.text = QStringLiteral("Opened %1, %2 pages. Use get_document_info for the sheets.").arg(fileInfo.fileName()).arg(document->getCatalog()->getPageCount());
                result.activity = tr("Opened %1").arg(fileInfo.fileName());
                finished(result);
            });
        };
        tools.push_back(std::move(tool));
    }

    return tools;
}

bool PDFAgentController::confirm(const QString& question)
{
    if (m_confirmationHandler)
    {
        return m_confirmationHandler(question);
    }

    QMessageBox messageBox(QMessageBox::Warning, tr("Agent Connection"), question, QMessageBox::Yes | QMessageBox::No, QApplication::activeWindow());
    messageBox.setTextFormat(Qt::PlainText);
    messageBox.setDefaultButton(QMessageBox::No);

    // Nobody can be at the computer, the agent must get an answer
    QTimer::singleShot(120000, &messageBox, &QMessageBox::reject);
    return messageBox.exec() == QMessageBox::Yes;
}

bool PDFAgentController::confirmFileAccess(const QString& fileName)
{
    if (!pdf::PDFSysUtils::isNetworkPath(fileName))
    {
        return true;
    }

    const QString server = pdf::PDFSysUtils::getNetworkPathServer(fileName);
    if (m_confirmedServers.contains(server))
    {
        return true;
    }

    if (!confirm(tr("An AI agent wants to use a file on another computer:\n\n%1\n\nAllow the agent to use the files of '%2' until the editor is closed?").arg(QDir::toNativeSeparators(fileName), server)))
    {
        return false;
    }

    m_confirmedServers << server;
    return true;
}

bool PDFAgentController::confirmOverwrite(const QString& fileName)
{
    return confirm(tr("An AI agent wants to replace an existing file:\n\n%1\n\nReplace the file?").arg(QDir::toNativeSeparators(fileName)));
}

pdf::PDFAssistantTools PDFAgentController::createEditorTools(PDFEditorMainWindow* editor)
{
    using Tools = pdf::PDFAssistantDocumentTools;
    QPointer<PDFEditorMainWindow> editorPointer(editor);
    QPointer<PDFAgentController> agentController(this);
    PDFProgramController* programController = editor->getProgramController();

    pdf::PDFAssistantTools tools = Tools::createTools();
    if (PDFAssistantWidget* assistantWidget = editor->getAssistantWidget())
    {
        tools.push_back(assistantWidget->createShowOnPageTool());
    }

    {
        QJsonObject properties;
        properties["path"] = Tools::createProperty(QStringLiteral("string"), QStringLiteral("Full path of a new file (save as); the file of the document when omitted"));
        properties["overwrite"] = Tools::createProperty(QStringLiteral("boolean"), QStringLiteral("Replace an existing other file (default false)"));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("save_document");
        tool.description = QStringLiteral("Saves the current document with all changes (markups, counts, measurements) into its file, or into a new file. "
                                          "Ask the user before overwriting the original drawing set.");
        tool.inputSchema = Tools::createSchema(properties);
        tool.mainThread = true;
        tool.writesFiles = true;
        tool.handler = [editorPointer, agentController](pdf::PDFAssistantToolContext&, const QJsonObject& input)
        {
            if (!editorPointer)
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The document was closed."));
            }

            PDFProgramController* controller = editorPointer->getProgramController();
            const QString originalFileName = controller->getOriginalFileName();
            QString path = input.value("path").toString().trimmed();
            if (path.isEmpty())
            {
                path = originalFileName;
            }

            const QFileInfo fileInfo(path);
            if (path.isEmpty() || fileInfo.isRelative())
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The document has no file yet, give the full path."));
            }
            if (fileInfo.suffix().compare(QLatin1String("pdf"), Qt::CaseInsensitive) != 0)
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The file must have the extension .pdf."));
            }
            const bool isOriginal = !originalFileName.isEmpty() && QFileInfo(originalFileName).absoluteFilePath() == fileInfo.absoluteFilePath();
            if (!isOriginal && agentController && !agentController->confirmFileAccess(path))
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The user did not allow the file %1.").arg(QDir::toNativeSeparators(path)));
            }
            if (!fileInfo.absoluteDir().exists())
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The folder %1 doesn't exist.").arg(QDir::toNativeSeparators(fileInfo.absolutePath())));
            }

            if (!isOriginal && fileInfo.exists() && !input.value("overwrite").toBool(false))
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The file %1 already exists. Use another name, or set overwrite to true.").arg(QDir::toNativeSeparators(path)));
            }

            if (!isOriginal && fileInfo.exists() && agentController && !agentController->confirmOverwrite(path))
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The user did not allow to replace the file %1. Use another name.").arg(QDir::toNativeSeparators(path)));
            }
            if (!editorPointer)
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The document was closed."));
            }

            if (!controller->saveDocumentTo(fileInfo.absoluteFilePath()))
            {
                return pdf::PDFAssistantToolResult::createError(QStringLiteral("The document was not saved."));
            }

            // The user can choose another file, when the program warns before the save
            const QFileInfo savedFileInfo(controller->getOriginalFileName());

            pdf::PDFAssistantToolResult result;
            result.text = QStringLiteral("Saved to %1.").arg(QDir::toNativeSeparators(savedFileInfo.absoluteFilePath()));
            result.activity = tr("Saved %1").arg(savedFileInfo.fileName());
            return result;
        };
        tools.push_back(std::move(tool));
    }

    pdf::PDFAgentEditor agentEditor;
    agentEditor.getDocument = [editorPointer]() -> const pdf::PDFDocument*
    {
        return editorPointer ? editorPointer->getProgramController()->getDocument() : nullptr;
    };
    agentEditor.applyModification = [editorPointer](pdf::PDFDocumentModifier& modifier)
    {
        if (editorPointer)
        {
            pdf::PDFToolManager* toolManager = editorPointer->getProgramController()->getPdfWidget()->getToolManager();
            Q_EMIT toolManager->documentModified(pdf::PDFModifiedDocument(modifier.getDocument(), nullptr, modifier.getFlags()));
        }
    };
    agentEditor.confirmFileAccess = [agentController](const QString& fileName) { return !agentController || agentController->confirmFileAccess(fileName); };
    agentEditor.confirmOverwrite = [agentController](const QString& fileName) { return !agentController || agentController->confirmOverwrite(fileName); };
    pdf::PDFAssistantTools documentTools = pdf::PDFAgentDocumentTools::createTools(agentEditor);
    std::move(documentTools.begin(), documentTools.end(), std::back_inserter(tools));

    for (pdf::PDFPlugin* plugin : programController->getPlugins())
    {
        pdf::PDFAssistantTools pluginTools = plugin->getAssistantTools();
        pdf::PDFAssistantTools agentTools = plugin->getAgentTools();
        std::move(agentTools.begin(), agentTools.end(), std::back_inserter(pluginTools));
        for (pdf::PDFAssistantTool& tool : pluginTools)
        {
            const bool exists = std::any_of(tools.cbegin(), tools.cend(), [&tool](const pdf::PDFAssistantTool& existing) { return existing.name == tool.name; });
            if (!exists)
            {
                tools.push_back(std::move(tool));
            }
        }
    }

    return tools;
}

PDFAgentConnectionDialog::PDFAgentConnectionDialog(PDFAgentController* controller, QWidget* parent) :
    BaseClass(parent),
    m_controller(controller),
    m_enabledCheckBox(new QCheckBox(tr("&Let AI agents on this computer use the editor"), this)),
    m_statusLabel(new QLabel(this)),
    m_commandsEdit(new QPlainTextEdit(this)),
    m_mcpEdit(new QPlainTextEdit(this)),
    m_httpCheckBox(new QCheckBox(tr("Let an agent in a &cloud use the editor through a tunnel"), this)),
    m_portSpinBox(new QSpinBox(this)),
    m_tokenEdit(new QLineEdit(this)),
    m_tunnelEdit(new QPlainTextEdit(this))
{
    setWindowTitle(tr("Agent Connection"));
    setObjectName("PDFAgentConnectionDialog");

    const PDFAgentConnectionSettings& settings = controller->getSettings();
    const QString programPath = PDFAgentController::getAgentProgramPath();

    QVBoxLayout* layout = new QVBoxLayout(this);

    QLabel* introLabel = new QLabel(tr("AI agents (Grok Bot, Claude Desktop, Claude Code, ...) can use the tools of the editor: read the sheets, count fixtures by Find Similar, "
                                       "measure, add markups, export the takeoff and save. They work with the document of the current tab, you see every change "
                                       "and each change can be undone (Ctrl+Z). Only agents you start yourself can connect."), this);
    introLabel->setWordWrap(true);
    layout->addWidget(introLabel);

    m_enabledCheckBox->setObjectName("enabledCheckBox");
    m_enabledCheckBox->setChecked(settings.enabled);
    layout->addWidget(m_enabledCheckBox);

    m_statusLabel->setObjectName("statusLabel");
    layout->addWidget(m_statusLabel);

    auto addCopyBox = [this, layout](const QString& title, const QString& help, QPlainTextEdit* edit, const QString& text)
    {
        QGroupBox* groupBox = new QGroupBox(title, this);
        QVBoxLayout* groupLayout = new QVBoxLayout(groupBox);
        QLabel* helpLabel = new QLabel(help, groupBox);
        helpLabel->setWordWrap(true);
        groupLayout->addWidget(helpLabel);
        edit->setReadOnly(true);
        edit->setPlainText(text);
        edit->setMaximumHeight(edit->fontMetrics().lineSpacing() * 6 + 12);
        groupLayout->addWidget(edit);
        QPushButton* copyButton = new QPushButton(tr("Copy"), groupBox);
        connect(copyButton, &QPushButton::clicked, edit, [edit]() { QApplication::clipboard()->setText(edit->toPlainText()); });
        QHBoxLayout* buttonLayout = new QHBoxLayout();
        buttonLayout->addStretch();
        buttonLayout->addWidget(copyButton);
        groupLayout->addLayout(buttonLayout);
        layout->addWidget(groupBox);
    };

    m_commandsEdit->setObjectName("commandsEdit");
    addCopyBox(tr("Grok Bot and other agents running commands"),
               tr("Allow the agent to run commands on this computer (Grok: Settings > Computer > Your computer), then paste this text into the chat:"),
               m_commandsEdit, getCommandInstructions(programPath));

    m_mcpEdit->setObjectName("mcpEdit");
    addCopyBox(tr("Claude Desktop, Claude Code, Cursor, Grok Build (MCP)"),
               tr("Add this server to the MCP configuration of the application (Claude Desktop: Settings > Developer > Edit Config):"),
               m_mcpEdit, getMcpConfiguration(programPath));

    QGroupBox* httpGroupBox = new QGroupBox(tr("Internet (agents in a cloud)"), this);
    QVBoxLayout* httpLayout = new QVBoxLayout(httpGroupBox);
    QLabel* warningLabel = new QLabel(tr("Agents running in a cloud can't reach this computer directly. A tunnel (for example cloudflared) gives the editor "
                                         "a public https address. Anyone with the address and the secret token can read and change the open documents, "
                                         "so keep the token secret and turn this off, when it is not used."), httpGroupBox);
    warningLabel->setWordWrap(true);
    httpLayout->addWidget(warningLabel);
    m_httpCheckBox->setObjectName("httpCheckBox");
    m_httpCheckBox->setChecked(settings.httpEnabled);
    httpLayout->addWidget(m_httpCheckBox);

    QHBoxLayout* portLayout = new QHBoxLayout();
    portLayout->addWidget(new QLabel(tr("Port:"), httpGroupBox));
    m_portSpinBox->setObjectName("portSpinBox");
    m_portSpinBox->setRange(1024, 65535);
    m_portSpinBox->setValue(settings.httpPort);
    portLayout->addWidget(m_portSpinBox);
    portLayout->addSpacing(12);
    portLayout->addWidget(new QLabel(tr("Token:"), httpGroupBox));
    m_tokenEdit->setObjectName("tokenEdit");
    m_tokenEdit->setReadOnly(true);
    m_tokenEdit->setEchoMode(QLineEdit::Password);
    m_tokenEdit->setText(QString::fromLatin1(settings.httpToken.isEmpty() ? pdf::PDFAgentHttpServer::createToken() : settings.httpToken));
    portLayout->addWidget(m_tokenEdit, 1);
    QPushButton* showTokenButton = new QPushButton(tr("Show"), httpGroupBox);
    showTokenButton->setCheckable(true);
    connect(showTokenButton, &QPushButton::toggled, m_tokenEdit, [this](bool checked) { m_tokenEdit->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password); });
    portLayout->addWidget(showTokenButton);
    QPushButton* newTokenButton = new QPushButton(tr("New Token"), httpGroupBox);
    newTokenButton->setObjectName("newTokenButton");
    connect(newTokenButton, &QPushButton::clicked, this, [this]()
    {
        m_tokenEdit->setText(QString::fromLatin1(pdf::PDFAgentHttpServer::createToken()));
        updateUi();
    });
    portLayout->addWidget(newTokenButton);
    httpLayout->addLayout(portLayout);

    m_tunnelEdit->setObjectName("tunnelEdit");
    m_tunnelEdit->setReadOnly(true);
    m_tunnelEdit->setMaximumHeight(m_tunnelEdit->fontMetrics().lineSpacing() * 7 + 12);
    httpLayout->addWidget(m_tunnelEdit);
    QPushButton* copyTunnelButton = new QPushButton(tr("Copy"), httpGroupBox);
    connect(copyTunnelButton, &QPushButton::clicked, this, [this]() { QApplication::clipboard()->setText(m_tunnelEdit->toPlainText()); });
    QHBoxLayout* tunnelButtonLayout = new QHBoxLayout();
    tunnelButtonLayout->addStretch();
    tunnelButtonLayout->addWidget(copyTunnelButton);
    httpLayout->addLayout(tunnelButtonLayout);
    layout->addWidget(httpGroupBox);

    QDialogButtonBox* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PDFAgentConnectionDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PDFAgentConnectionDialog::reject);
    layout->addWidget(buttonBox);

    connect(m_httpCheckBox, &QCheckBox::toggled, this, &PDFAgentConnectionDialog::updateUi);
    connect(m_portSpinBox, QOverload<int>::of(&QSpinBox::valueChanged), this, &PDFAgentConnectionDialog::updateUi);
    connect(controller, &PDFAgentController::statusChanged, this, &PDFAgentConnectionDialog::updateUi);

    resize(fontMetrics().averageCharWidth() * 100, sizeHint().height());
    updateUi();
}

PDFAgentConnectionDialog::~PDFAgentConnectionDialog() = default;

PDFAgentConnectionSettings PDFAgentConnectionDialog::getSettings() const
{
    PDFAgentConnectionSettings settings;
    settings.enabled = m_enabledCheckBox->isChecked();
    settings.httpEnabled = m_httpCheckBox->isChecked();
    settings.httpPort = m_portSpinBox->value();
    settings.httpToken = m_tokenEdit->text().toLatin1();
    return settings;
}

void PDFAgentConnectionDialog::accept()
{
    QString errorMessage;
    if (!m_controller->applySettings(getSettings(), &errorMessage))
    {
        QMessageBox::warning(this, tr("Agent Connection"), errorMessage);
        return;
    }

    BaseClass::accept();
}

void PDFAgentConnectionDialog::updateUi()
{
    m_statusLabel->setText(m_controller->getStatusText());
    m_portSpinBox->setEnabled(m_httpCheckBox->isChecked());
    m_tokenEdit->setEnabled(m_httpCheckBox->isChecked());
    m_tunnelEdit->setEnabled(m_httpCheckBox->isChecked());
    m_tunnelEdit->setPlainText(getTunnelInstructions(m_portSpinBox->value(), m_tokenEdit->text().toLatin1()));
}

QString PDFAgentConnectionDialog::getCommandInstructions(const QString& programPath)
{
    return tr("You can use the PDF4QT Editor open on my computer to do takeoff. Run the program \"%1\":\n"
              "  \"%1\" tools - lists the tools with their parameters\n"
              "  \"%1\" call <tool> name=value ... - uses a tool, for example: \"%1\" call get_document_info\n"
              "Values are JSON (numbers, [0.1, 0.2, 0.3, 0.4]) or text; a whole JSON object can be given instead: call <tool> --json \"{...}\". "
              "Pages are 1-based, positions are fractions of the displayed page from the top left corner. "
              "Images of view_page are saved as PNG files, their paths are printed.").arg(QDir::toNativeSeparators(programPath));
}

QString PDFAgentConnectionDialog::getMcpConfiguration(const QString& programPath)
{
    QJsonObject server;
    server["command"] = QDir::fromNativeSeparators(programPath);
    server["args"] = QJsonArray({ QStringLiteral("mcp") });

    QJsonObject servers;
    servers["pdf4qt"] = server;

    QJsonObject configuration;
    configuration["mcpServers"] = servers;
    return QString::fromUtf8(QJsonDocument(configuration).toJson(QJsonDocument::Indented)).trimmed();
}

QString PDFAgentConnectionDialog::getTunnelInstructions(int port, const QByteArray& token)
{
    return tr("1. Start a tunnel to the editor, for example: cloudflared tunnel --url http://localhost:%1\n"
              "2. Add a custom connector (Grok: Connect apps > Add a custom connector > Remote HTTPS) with the server URL\n"
              "   https://<address of the tunnel>/mcp and the header Authorization: Bearer %2\n"
              "   (or the URL https://<address of the tunnel>/mcp/%2, if the headers can't be set).").arg(port).arg(QString::fromLatin1(token));
}

}   // namespace pdfviewer
