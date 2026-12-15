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


#include "pdfagentserver.h"
#include "pdfconstants.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMap>
#include <QProcess>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <iostream>
#include <string>
#include <thread>

#if defined(Q_OS_WIN)
#include <fcntl.h>
#include <io.h>
#endif

/// Client of the agent connection of the PDF4QT Editor. It runs the commands
/// of the program: the tools of the editor used from a command line (AI agents
/// running commands, Grok Bot) and the MCP server on the standard input/output
/// passing the messages to the editor (Claude Desktop, Claude Code, Cursor).
class PDFAgentClient
{
public:
    explicit PDFAgentClient(const QString& serverName, bool startEditor) :
        m_serverName(serverName),
        m_startEditor(startEditor)
    {

    }

    int runTools(bool asJson);
    int runCall(const QString& toolName, const QJsonObject& arguments, const QString& imageDirectory);
    int runStatus();
    int runMcp();

    /// Parses the arguments of the tool: name=value pairs (the value is JSON,
    /// if it can be parsed, otherwise a text) or a JSON object after --json
    static bool parseArguments(const QStringList& texts, QJsonObject* arguments, QString* errorMessage);

    static void printUsage();

private:
    bool connectToEditor(QString* errorMessage);
    bool startEditorProgram();
    QJsonObject request(const QString& method, const QJsonObject& params, int timeoutMs, QString* errorMessage);
    static QString getEditorProgramPath();
    static QString getNotConnectedMessage(const QString& serverName);
    static void writeStdout(const QByteArray& data);
    static QString describeSchema(const QJsonObject& schema);
    static QByteArray createErrorResponse(const QJsonValue& id, const QString& method, const QString& errorMessage);
    static QByteArray getIdKey(const QJsonValue& id);

    QString m_serverName;
    bool m_startEditor = true;
    QLocalSocket m_socket;
    int m_nextId = 1;

    /// Requests passed to the editor, which are not answered yet (MCP mode): id and method
    QMap<QByteArray, std::pair<QJsonValue, QString>> m_pendingRequests;

    /// The standard input has been closed, the program ends after the last answer (MCP mode)
    bool m_isInputClosed = false;
};

QByteArray PDFAgentClient::createErrorResponse(const QJsonValue& id, const QString& method, const QString& errorMessage)
{
    QJsonObject response;
    response["jsonrpc"] = "2.0";
    response["id"] = id;
    if (method == QLatin1String("tools/call"))
    {
        // A tool error is shown to the model, which can tell the user
        QJsonObject text;
        text["type"] = "text";
        text["text"] = errorMessage;
        response["result"] = QJsonObject({ { "content", QJsonArray({ text }) }, { "isError", true } });
    }
    else
    {
        response["error"] = QJsonObject({ { "code", -32000 }, { "message", errorMessage } });
    }
    return QJsonDocument(response).toJson(QJsonDocument::Compact) + "\n";
}

QByteArray PDFAgentClient::getIdKey(const QJsonValue& id)
{
    return QJsonDocument(QJsonArray({ id })).toJson(QJsonDocument::Compact);
}

QString PDFAgentClient::getEditorProgramPath()
{
#if defined(Q_OS_WIN)
    const QString name = QStringLiteral("Pdf4QtEditor.exe");
#else
    const QString name = QStringLiteral("Pdf4QtEditor");
#endif
    return QDir(QCoreApplication::applicationDirPath()).filePath(name);
}

QString PDFAgentClient::getNotConnectedMessage(const QString& serverName)
{
    return QStringLiteral("The PDF4QT Editor is not running, or its agent connection is off. Start the editor and turn on "
                          "Home > Assistant > Agent Connection > \"Let AI agents on this computer use the editor\" (connection %1).").arg(serverName);
}

void PDFAgentClient::writeStdout(const QByteArray& data)
{
    std::fwrite(data.constData(), 1, size_t(data.size()), stdout);
    std::fflush(stdout);
}

bool PDFAgentClient::startEditorProgram()
{
    const QString program = getEditorProgramPath();
    if (!QFileInfo::exists(program))
    {
        return false;
    }

    return QProcess::startDetached(program, QStringList());
}

bool PDFAgentClient::connectToEditor(QString* errorMessage)
{
    if (m_socket.state() == QLocalSocket::ConnectedState)
    {
        return true;
    }

    m_socket.abort();
    m_socket.connectToServer(m_serverName);
    if (m_socket.waitForConnected(1000))
    {
        return true;
    }

    // The editor is started, its agent connection starts, if it is turned on in the settings
    if (m_startEditor && startEditorProgram())
    {
        QDeadlineTimer deadline(30000);
        while (!deadline.hasExpired())
        {
            QThread::msleep(500);
            m_socket.abort();
            m_socket.connectToServer(m_serverName);
            if (m_socket.waitForConnected(1000))
            {
                return true;
            }
        }
    }

    if (errorMessage)
    {
        *errorMessage = getNotConnectedMessage(m_serverName);
    }
    return false;
}

QJsonObject PDFAgentClient::request(const QString& method, const QJsonObject& params, int timeoutMs, QString* errorMessage)
{
    if (!connectToEditor(errorMessage))
    {
        return QJsonObject();
    }

    const int id = m_nextId++;
    QJsonObject message;
    message["jsonrpc"] = "2.0";
    message["id"] = id;
    message["method"] = method;
    message["params"] = params;
    m_socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + "\n");
    m_socket.flush();

    QDeadlineTimer deadline(timeoutMs);
    while (!deadline.hasExpired())
    {
        while (m_socket.canReadLine())
        {
            const QJsonObject response = QJsonDocument::fromJson(m_socket.readLine()).object();
            if (response.value("id").toInt(-1) != id)
            {
                continue;
            }

            if (response.contains("error"))
            {
                *errorMessage = response.value("error").toObject().value("message").toString();
                return QJsonObject();
            }
            return response.value("result").toObject();
        }

        if (m_socket.state() != QLocalSocket::ConnectedState)
        {
            *errorMessage = QStringLiteral("The editor has closed the connection.");
            return QJsonObject();
        }

        m_socket.waitForReadyRead(int(qBound(qint64(1), deadline.remainingTime(), qint64(1000))));
    }

    *errorMessage = QStringLiteral("The editor didn't answer in time.");
    return QJsonObject();
}

QString PDFAgentClient::describeSchema(const QJsonObject& schema)
{
    const QJsonObject properties = schema.value("properties").toObject();
    const QJsonArray requiredArray = schema.value("required").toArray();
    QStringList required;
    for (const QJsonValue& value : requiredArray)
    {
        required << value.toString();
    }

    QStringList lines;
    for (auto it = properties.constBegin(); it != properties.constEnd(); ++it)
    {
        const QJsonObject property = it.value().toObject();
        QString type = property.value("type").toString();
        if (property.contains("enum"))
        {
            QStringList values;
            for (const QJsonValue& value : property.value("enum").toArray())
            {
                values << value.toString();
            }
            type = values.join('|');
        }
        lines << QStringLiteral("    %1%2 (%3): %4").arg(it.key(), required.contains(it.key()) ? QStringLiteral("*") : QString(), type, property.value("description").toString());
    }
    return lines.join('\n');
}

int PDFAgentClient::runTools(bool asJson)
{
    QString errorMessage;
    const QJsonObject result = request(QStringLiteral("tools/list"), QJsonObject(), 30000, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        std::cerr << errorMessage.toStdString() << std::endl;
        return 2;
    }

    if (asJson)
    {
        writeStdout(QJsonDocument(result).toJson(QJsonDocument::Indented));
        return 0;
    }

    QStringList lines;
    lines << QStringLiteral("Tools of the PDF4QT Editor (* = required parameter). Use: Pdf4QtAgent call <tool> name=value ...");
    lines << QString();
    for (const QJsonValue& value : result.value("tools").toArray())
    {
        const QJsonObject tool = value.toObject();
        lines << tool.value("name").toString();
        lines << QStringLiteral("  ") + tool.value("description").toString();
        const QString parameters = describeSchema(tool.value("inputSchema").toObject());
        if (!parameters.isEmpty())
        {
            lines << parameters;
        }
        lines << QString();
    }
    writeStdout(lines.join('\n').toUtf8() + "\n");
    return 0;
}

int PDFAgentClient::runCall(const QString& toolName, const QJsonObject& arguments, const QString& imageDirectory)
{
    QJsonObject params;
    params["name"] = toolName;
    params["arguments"] = arguments;

    QString errorMessage;
    const QJsonObject result = request(QStringLiteral("tools/call"), params, 60 * 60 * 1000, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        std::cerr << errorMessage.toStdString() << std::endl;
        return 2;
    }

    QStringList outputLines;
    int imageIndex = 0;
    for (const QJsonValue& value : result.value("content").toArray())
    {
        const QJsonObject content = value.toObject();
        const QString type = content.value("type").toString();
        if (type == QLatin1String("text"))
        {
            outputLines << content.value("text").toString();
        }
        else if (type == QLatin1String("image"))
        {
            // The image is written into a file, the agent opens the file
            QDir directory(imageDirectory);
            directory.mkpath(QStringLiteral("."));
            const QString fileName = directory.filePath(QStringLiteral("%1-%2-%3.png").arg(toolName, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"))).arg(++imageIndex));
            QFile file(fileName);
            if (file.open(QFile::WriteOnly))
            {
                file.write(QByteArray::fromBase64(content.value("data").toString().toLatin1()));
                file.close();
                outputLines << QStringLiteral("Image: %1").arg(QDir::toNativeSeparators(fileName));
            }
            else
            {
                outputLines << QStringLiteral("The image can't be written into %1.").arg(QDir::toNativeSeparators(fileName));
            }
        }
    }

    const QByteArray output = outputLines.join('\n').toUtf8() + "\n";
    if (result.value("isError").toBool())
    {
        std::cerr << "Error: " << output.toStdString();
        std::cerr.flush();
        return 1;
    }

    writeStdout(output);
    return 0;
}

int PDFAgentClient::runStatus()
{
    m_startEditor = false;
    QString errorMessage;
    const QJsonObject result = request(QStringLiteral("tools/call"), QJsonObject({ { "name", QStringLiteral("list_open_documents") }, { "arguments", QJsonObject() } }), 30000, &errorMessage);
    if (!errorMessage.isEmpty())
    {
        std::cerr << errorMessage.toStdString() << std::endl;
        return 2;
    }

    QStringList lines;
    lines << QStringLiteral("Connected to the PDF4QT Editor.");
    for (const QJsonValue& value : result.value("content").toArray())
    {
        lines << value.toObject().value("text").toString();
    }
    writeStdout(lines.join('\n').toUtf8() + "\n");
    return 0;
}

int PDFAgentClient::runMcp()
{
#if defined(Q_OS_WIN)
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stdin), _O_BINARY);
#endif

    QCoreApplication* application = QCoreApplication::instance();

    // Lines of the editor go to the standard output
    QObject::connect(&m_socket, &QLocalSocket::readyRead, application, [this]()
    {
        while (m_socket.canReadLine())
        {
            const QByteArray line = m_socket.readLine().trimmed();
            const QJsonObject message = QJsonDocument::fromJson(line).object();
            if (message.contains("id") && (message.contains("result") || message.contains("error")))
            {
                m_pendingRequests.remove(getIdKey(message.value("id")));
            }
            writeStdout(line + "\n");
        }

        if (m_isInputClosed && m_pendingRequests.isEmpty())
        {
            QCoreApplication::quit();
        }
    });
    QObject::connect(&m_socket, &QLocalSocket::disconnected, application, [this]()
    {
        // Requests of the closed connection are answered by an error, so the client does not wait
        for (const auto& [id, method] : std::as_const(m_pendingRequests))
        {
            writeStdout(createErrorResponse(id, method, QStringLiteral("The editor closed the connection before it answered (was the editor closed?).")));
        }
        m_pendingRequests.clear();
        if (m_isInputClosed)
        {
            QCoreApplication::quit();
        }
    });

    auto handleLine = [this](const QByteArray& line)
    {
        const QJsonDocument document = QJsonDocument::fromJson(line);
        const QJsonObject message = document.object();
        const QString method = message.value("method").toString();
        const bool isRequest = message.contains("id") && !method.isEmpty();

        if (m_socket.state() != QLocalSocket::ConnectedState)
        {
            if (method == QLatin1String("initialize"))
            {
                // The client starts the server before the editor may run, so the
                // initialization is answered here and the editor is connected later
                // The editor is not started by the start of the client application
                QString errorMessage;
                const bool startEditor = m_startEditor;
                m_startEditor = false;
                const bool isConnected = connectToEditor(&errorMessage);
                m_startEditor = startEditor;
                if (!isConnected)
                {
                    QJsonObject serverInfo;
                    serverInfo["name"] = QString::fromLatin1(pdf::PDFAgentServer::SERVER_NAME);
                    serverInfo["version"] = QCoreApplication::applicationVersion();

                    QJsonObject result;
                    const QString requestedVersion = message.value("params").toObject().value("protocolVersion").toString();
                    result["protocolVersion"] = requestedVersion.isEmpty() ? QString::fromLatin1(pdf::PDFAgentServer::PROTOCOL_VERSION) : requestedVersion;
                    result["capabilities"] = QJsonObject({ { "tools", QJsonObject({ { "listChanged", false } }) } });
                    result["serverInfo"] = serverInfo;
                    result["instructions"] = pdf::PDFAgentServer::getInstructions() + QStringLiteral(" ") + errorMessage;

                    QJsonObject response;
                    response["jsonrpc"] = "2.0";
                    response["id"] = message.value("id");
                    response["result"] = result;
                    writeStdout(QJsonDocument(response).toJson(QJsonDocument::Compact) + "\n");
                    return;
                }
            }
            else if (isRequest)
            {
                QString errorMessage;
                if (!connectToEditor(&errorMessage))
                {
                    writeStdout(createErrorResponse(message.value("id"), method, errorMessage));
                    return;
                }
            }
            else
            {
                // Notifications are not needed by the editor
                return;
            }
        }

        if (isRequest)
        {
            m_pendingRequests.insert(getIdKey(message.value("id")), std::make_pair(message.value("id"), method));
        }
        m_socket.write(line + "\n");
        m_socket.flush();
    };

    // Standard input is read by a thread, the lines are handled in the main thread
    std::thread inputThread([this, application, handleLine]()
    {
        std::string line;
        while (std::getline(std::cin, line))
        {
            QByteArray data = QByteArray::fromStdString(line).trimmed();
            if (data.isEmpty())
            {
                continue;
            }
            QMetaObject::invokeMethod(application, [handleLine, data]() { handleLine(data); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(application, [this]()
        {
            // The answers of the editor are written before the end
            m_isInputClosed = true;
            if (m_pendingRequests.isEmpty())
            {
                QCoreApplication::quit();
            }
        }, Qt::QueuedConnection);
    });
    inputThread.detach();

    return application->exec();
}

bool PDFAgentClient::parseArguments(const QStringList& texts, QJsonObject* arguments, QString* errorMessage)
{
    for (int i = 0; i < texts.size(); ++i)
    {
        const QString& text = texts[i];
        if (text == QLatin1String("--json"))
        {
            if (i + 1 >= texts.size())
            {
                *errorMessage = QStringLiteral("--json needs a JSON object.");
                return false;
            }

            QString json = texts[++i];
            if (json.startsWith('@'))
            {
                QFile file(json.mid(1));
                if (!file.open(QFile::ReadOnly))
                {
                    *errorMessage = QStringLiteral("The file %1 can't be read.").arg(json.mid(1));
                    return false;
                }
                json = QString::fromUtf8(file.readAll());
            }

            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8(), &parseError);
            if (!document.isObject())
            {
                *errorMessage = QStringLiteral("--json is not a JSON object: %1").arg(parseError.errorString());
                return false;
            }

            const QJsonObject object = document.object();
            for (auto it = object.constBegin(); it != object.constEnd(); ++it)
            {
                arguments->insert(it.key(), it.value());
            }
            continue;
        }

        const qsizetype equals = text.indexOf('=');
        if (equals <= 0)
        {
            *errorMessage = QStringLiteral("The argument '%1' is not name=value.").arg(text);
            return false;
        }

        const QString name = text.left(equals).trimmed();
        const QString valueText = text.mid(equals + 1);
        const QJsonDocument document = QJsonDocument::fromJson(QByteArray("[") + valueText.toUtf8() + QByteArray("]"));
        if (document.isArray() && document.array().size() == 1)
        {
            arguments->insert(name, document.array().first());
        }
        else
        {
            arguments->insert(name, valueText);
        }
    }

    return true;
}

void PDFAgentClient::printUsage()
{
    std::cout << "Pdf4QtAgent - AI agents use the PDF4QT Editor (agent connection)\n"
                 "\n"
                 "  Pdf4QtAgent tools [--json]                       list the tools of the editor\n"
                 "  Pdf4QtAgent call <tool> [name=value ...]         use a tool (values are JSON or text)\n"
                 "  Pdf4QtAgent call <tool> --json \"{...}\"           arguments as a JSON object (@file reads a file)\n"
                 "  Pdf4QtAgent status                               state of the connection and the open documents\n"
                 "  Pdf4QtAgent mcp                                  MCP server on the standard input/output (Claude Desktop, ...)\n"
                 "\n"
                 "Options: --server <name> (connection name), --no-start (don't start the editor), --images <folder> (images of view_page)\n"
                 "\n"
                 "Examples:\n"
                 "  Pdf4QtAgent call open_document \"path=C:\\Plans\\Site Lighting.pdf\"\n"
                 "  Pdf4QtAgent call view_page page=2 region=[0.5,0.5,1,1]\n"
                 "  Pdf4QtAgent call count_similar_fixtures type=A1 page=2 sample_region=[0.41,0.32,0.43,0.34] all_sheets=true\n"
                 "  Pdf4QtAgent call export_takeoff \"path=C:\\Plans\\takeoff.xlsx\"\n";
    std::cout.flush();
}

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName("MelkaJ");
    QCoreApplication::setApplicationName("PDF4QT Agent");
    QCoreApplication::setApplicationVersion(pdf::PDF_LIBRARY_VERSION);

    QStringList arguments = QCoreApplication::arguments().mid(1);
    QString serverName = pdf::PDFAgentServer::getDefaultServerName();
    QString imageDirectory = QDir(QDir::tempPath()).filePath(QStringLiteral("pdf4qt-agent"));
    bool startEditor = true;
    bool asJson = false;

    // Options of the program (the arguments of the tool follow the tool name)
    QStringList positional;
    for (int i = 0; i < arguments.size(); ++i)
    {
        const QString& argument = arguments[i];
        const bool isToolArgument = positional.size() >= 2 && positional.front() == QLatin1String("call");
        if (!isToolArgument && argument == QLatin1String("--server") && i + 1 < arguments.size())
        {
            serverName = arguments[++i];
        }
        else if (!isToolArgument && argument == QLatin1String("--images") && i + 1 < arguments.size())
        {
            imageDirectory = arguments[++i];
        }
        else if (!isToolArgument && argument == QLatin1String("--no-start"))
        {
            startEditor = false;
        }
        else if (!isToolArgument && argument == QLatin1String("--json") && positional.value(0) == QLatin1String("tools"))
        {
            asJson = true;
        }
        else if (!isToolArgument && (argument == QLatin1String("--help") || argument == QLatin1String("-h") || argument == QLatin1String("/?")))
        {
            PDFAgentClient::printUsage();
            return 0;
        }
        else
        {
            positional << argument;
        }
    }

    const QString command = positional.value(0);
    if (command == QLatin1String("mcp"))
    {
        // An MCP client starts the server with the application, the editor is started, when a tool is used
        PDFAgentClient client(serverName, startEditor);
        return client.runMcp();
    }

    PDFAgentClient client(serverName, startEditor);
    if (command == QLatin1String("tools"))
    {
        return client.runTools(asJson);
    }

    if (command == QLatin1String("status"))
    {
        return client.runStatus();
    }

    if (command == QLatin1String("call") && positional.size() >= 2)
    {
        QJsonObject toolArguments;
        QString errorMessage;
        if (!PDFAgentClient::parseArguments(positional.mid(2), &toolArguments, &errorMessage))
        {
            std::cerr << errorMessage.toStdString() << std::endl;
            return 2;
        }
        return client.runCall(positional[1], toolArguments, imageDirectory);
    }

    PDFAgentClient::printUsage();
    return command.isEmpty() ? 0 : 2;
}
