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
#include "pdfexception.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QHostAddress>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QRegularExpression>
#include <QThread>
#include <QTimer>

#include "pdfdbgheap.h"


namespace pdf
{

/// Helpers of the agent connection
class PDFAgentServerHelper
{
public:
    PDFAgentServerHelper() = delete;

    /// Versions of the protocol accepted from the clients
    static QStringList getSupportedVersions()
    {
        return { QString::fromLatin1(PDFAgentServer::PROTOCOL_VERSION), QStringLiteral("2025-03-26"), QStringLiteral("2024-11-05") };
    }

    static PDFAssistantToolResult runHandler(const PDFAssistantTool& tool, PDFAssistantToolContext& context, const QJsonObject& input)
    {
        try
        {
            return tool.handler(context, input);
        }
        catch (const PDFException& exception)
        {
            return PDFAssistantToolResult::createError(QStringLiteral("The tool failed: %1").arg(exception.getMessage()));
        }
        catch (const std::exception& exception)
        {
            return PDFAssistantToolResult::createError(QStringLiteral("The tool failed: %1").arg(QString::fromLocal8Bit(exception.what())));
        }
    }
};

void PDFAgentHost::onAgentToolUsed(const QString& name, const PDFAssistantToolResult& result)
{
    Q_UNUSED(name);
    Q_UNUSED(result);
}

PDFAgentServer::PDFAgentServer(PDFAgentHost* host, QObject* parent) :
    BaseClass(parent),
    m_host(host),
    m_server(new QLocalServer(this)),
    m_alive(std::make_shared<bool>(true))
{
    // Only the current user can connect (the editor can change and save the documents)
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &PDFAgentServer::onNewConnection);
}

PDFAgentServer::~PDFAgentServer()
{
    *m_alive = false;
    stop();

    if (m_toolThread)
    {
        if (m_runningContext)
        {
            m_runningContext->setCancelled(true);
        }
        m_toolThread->wait();
        delete m_toolThread;
        m_toolThread = nullptr;
    }
}

bool PDFAgentServer::start(const QString& serverName, QString* errorMessage)
{
    if (m_server->isListening())
    {
        if (m_server->serverName() == serverName)
        {
            return true;
        }
        stop();
    }

    // Another editor may already serve the agents - its socket is not taken over
    {
        QLocalSocket socket;
        socket.connectToServer(serverName);
        if (socket.waitForConnected(300))
        {
            socket.disconnectFromServer();
            if (errorMessage)
            {
                *errorMessage = tr("Another window of the editor is already connected to the agents. Close it, or turn the agent connection off in it.");
            }
            return false;
        }
    }

    // A socket file left by an editor, which has crashed (not on Windows)
    QLocalServer::removeServer(serverName);

    if (!m_server->listen(serverName))
    {
        if (errorMessage)
        {
            *errorMessage = tr("The agent connection can't be started: %1").arg(m_server->errorString());
        }
        return false;
    }

    return true;
}

void PDFAgentServer::stop()
{
    if (m_server->isListening())
    {
        m_server->close();
    }

    const QList<QLocalSocket*> sockets = m_server->findChildren<QLocalSocket*>();
    for (QLocalSocket* socket : sockets)
    {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }

    // Requests waiting in the queue (of the HTTP endpoint) are answered
    std::deque<Request> queue;
    std::swap(queue, m_queue);
    for (const Request& request : queue)
    {
        if (request.message.contains("id"))
        {
            request.respond(createError(request.message.value("id"), -32000, QStringLiteral("The editor stopped the agent connection.")));
        }
    }
    setConnectionCount(0);
}

bool PDFAgentServer::isListening() const
{
    return m_server->isListening();
}

QString PDFAgentServer::getServerName() const
{
    return m_server->serverName();
}

QString PDFAgentServer::getDefaultServerName()
{
    const QString overriddenName = qEnvironmentVariable("PDF4QT_AGENT_SERVER");
    if (!overriddenName.isEmpty())
    {
        return overriddenName;
    }

    QString userName = qEnvironmentVariable("USERNAME");
    if (userName.isEmpty())
    {
        userName = qEnvironmentVariable("USER");
    }
    userName.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    return userName.isEmpty() ? QStringLiteral("pdf4qt-agent") : QStringLiteral("pdf4qt-agent-%1").arg(userName);
}

void PDFAgentServer::onNewConnection()
{
    while (QLocalSocket* socket = m_server->nextPendingConnection())
    {
        // The socket is a child of the server, so it is closed with the server
        socket->setParent(m_server);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket]()
        {
            socket->deleteLater();
            setConnectionCount(qMax(m_connectionCount - 1, 0));
        });
        setConnectionCount(m_connectionCount + 1);

        if (socket->bytesAvailable() > 0)
        {
            onReadyRead(socket);
        }
    }
}

void PDFAgentServer::onReadyRead(QLocalSocket* socket)
{
    QPointer<QLocalSocket> socketPointer(socket);
    while (socketPointer && socketPointer->canReadLine())
    {
        const QByteArray line = socketPointer->readLine().trimmed();
        if (line.isEmpty())
        {
            continue;
        }

        handleLine(line, [socketPointer](const QByteArray& response)
        {
            if (socketPointer && socketPointer->state() == QLocalSocket::ConnectedState)
            {
                socketPointer->write(response);
                socketPointer->write("\n");
                socketPointer->flush();
            }
        });
    }

    if (socket->bytesAvailable() > MAXIMAL_LINE_LENGTH)
    {
        socket->abort();
    }
}

void PDFAgentServer::handleLine(const QByteArray& line, std::function<void(const QByteArray&)> respond)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        respond(QJsonDocument(createError(QJsonValue(), -32700, QStringLiteral("Parse error: a line must be one JSON-RPC message (batches are not supported)."))).toJson(QJsonDocument::Compact));
        return;
    }

    handleMessage(document.object(), [respond](const QJsonObject& response)
    {
        respond(QJsonDocument(response).toJson(QJsonDocument::Compact));
    });
}

void PDFAgentServer::handleMessage(const QJsonObject& message, ResponseFunction respond)
{
    m_queue.push_back(Request{ message, std::move(respond) });
    processQueue();
}

void PDFAgentServer::processQueue()
{
    while (!m_isBusy && !m_queue.empty())
    {
        Request request = std::move(m_queue.front());
        m_queue.pop_front();

        const QJsonObject& message = request.message;
        const QString method = message.value("method").toString();
        const bool isNotification = !message.contains("id");
        const QJsonValue id = message.value("id");

        if (method.isEmpty())
        {
            // Responses of the client (we send no requests) are ignored
            if (!isNotification && !message.contains("result") && !message.contains("error"))
            {
                request.respond(createError(id, -32600, QStringLiteral("Invalid request: the method is missing.")));
            }
            continue;
        }

        if (isNotification)
        {
            // notifications/initialized, notifications/cancelled, ...
            continue;
        }

        if (method == QLatin1String("initialize"))
        {
            const QString requestedVersion = message.value("params").toObject().value("protocolVersion").toString();
            const QStringList supportedVersions = PDFAgentServerHelper::getSupportedVersions();

            QJsonObject serverInfo;
            serverInfo["name"] = QString::fromLatin1(SERVER_NAME);
            serverInfo["title"] = QStringLiteral("PDF4QT Editor");
            serverInfo["version"] = QCoreApplication::applicationVersion().isEmpty() ? QStringLiteral("1.0") : QCoreApplication::applicationVersion();

            QJsonObject tools;
            tools["listChanged"] = false;
            QJsonObject capabilities;
            capabilities["tools"] = tools;

            QJsonObject result;
            result["protocolVersion"] = supportedVersions.contains(requestedVersion) ? requestedVersion : supportedVersions.front();
            result["capabilities"] = capabilities;
            result["serverInfo"] = serverInfo;
            result["instructions"] = getInstructions();
            request.respond(createResponse(id, result));
        }
        else if (method == QLatin1String("ping"))
        {
            request.respond(createResponse(id, QJsonObject()));
        }
        else if (method == QLatin1String("tools/list"))
        {
            QJsonArray tools;
            for (const PDFAssistantTool& tool : m_host->getAgentTools())
            {
                tools.append(createToolDefinition(tool));
            }

            QJsonObject result;
            result["tools"] = tools;
            request.respond(createResponse(id, result));
        }
        else if (method == QLatin1String("tools/call"))
        {
            callTool(request);
        }
        else if (method == QLatin1String("resources/list") || method == QLatin1String("prompts/list"))
        {
            // Some clients ask also for the resources and prompts, there are none
            QJsonObject result;
            result[method == QLatin1String("resources/list") ? "resources" : "prompts"] = QJsonArray();
            request.respond(createResponse(id, result));
        }
        else
        {
            request.respond(createError(id, -32601, QStringLiteral("Method not found: %1").arg(method)));
        }
    }
}

void PDFAgentServer::callTool(const Request& request)
{
    const QJsonValue id = request.message.value("id");
    const QJsonObject params = request.message.value("params").toObject();
    const QString name = params.value("name").toString();
    const QJsonValue arguments = params.value("arguments");

    if (!arguments.isUndefined() && !arguments.isNull() && !arguments.isObject())
    {
        request.respond(createError(id, -32602, QStringLiteral("Invalid params: the arguments must be an object.")));
        return;
    }

    const PDFAssistantTools tools = m_host->getAgentTools();
    auto it = std::find_if(tools.cbegin(), tools.cend(), [&name](const PDFAssistantTool& tool) { return tool.name == name; });
    if (it == tools.cend() || (!it->handler && !it->asyncHandler))
    {
        request.respond(createError(id, -32602, QStringLiteral("Unknown tool: %1").arg(name)));
        return;
    }

    const PDFAssistantTool tool = *it;
    const QJsonObject input = normalizeArguments(tool.inputSchema, arguments.toObject());
    std::shared_ptr<PDFAssistantToolContext> context = m_host->getAgentContext();
    if (!context)
    {
        context = std::make_shared<PDFAssistantToolContext>(nullptr, QString());
    }

    if (tool.needsDocument && !context->getDocument())
    {
        finishToolCall(request, name, PDFAssistantToolResult::createError(QStringLiteral("No document is open in the editor. Open one by the tool open_document.")));
        return;
    }

    if (tool.asyncHandler)
    {
        m_isBusy = true;
        std::shared_ptr<bool> alive = m_alive;
        std::shared_ptr<bool> finished = std::make_shared<bool>(false);
        std::function<void(PDFAssistantToolResult)> finish = [this, alive, finished, request, name, context](PDFAssistantToolResult result)
        {
            if (!*alive || *finished)
            {
                return;
            }

            *finished = true;
            Q_UNUSED(context); // The context is held, until the tool finishes
            m_isBusy = false;
            finishToolCall(request, name, result);
            processQueue();
        };

        // A tool, whose owner disappeared (closed tab), never calls back
        QTimer::singleShot(ASYNC_TOOL_TIMEOUT, this, [finish]()
        {
            finish(PDFAssistantToolResult::createError(QStringLiteral("The tool did not finish in time (the document may have been closed).")));
        });
        tool.asyncHandler(*context, input, finish);
        return;
    }

    if (tool.mainThread)
    {
        // A tool can show a dialog with its own event loop, other requests wait
        m_isBusy = true;
        const PDFAssistantToolResult result = PDFAgentServerHelper::runHandler(tool, *context, input);
        m_isBusy = false;
        finishToolCall(request, name, result);
        return;
    }

    // Tools reading the document run in the worker thread with the copy of the document
    m_isBusy = true;
    m_runningContext = context;
    std::shared_ptr<PDFAssistantToolResult> result = std::make_shared<PDFAssistantToolResult>();
    m_toolThread = QThread::create([tool, context, input, result]()
    {
        *result = PDFAgentServerHelper::runHandler(tool, *context, input);
    });
    connect(m_toolThread, &QThread::finished, this, [this, request, name, result]()
    {
        m_toolThread->wait();
        m_toolThread->deleteLater();
        m_toolThread = nullptr;
        m_runningContext.reset();
        m_isBusy = false;
        finishToolCall(request, name, *result);
        processQueue();
    });
    m_toolThread->start();
}

void PDFAgentServer::finishToolCall(const Request& request, const QString& name, const PDFAssistantToolResult& result)
{
    m_host->onAgentToolUsed(name, result);
    if (!result.activity.isEmpty())
    {
        Q_EMIT toolUsed(result.activity);
    }
    request.respond(createResponse(request.message.value("id"), createToolCallResult(result)));
}

void PDFAgentServer::setConnectionCount(int count)
{
    if (m_connectionCount != count)
    {
        m_connectionCount = count;
        Q_EMIT connectionCountChanged(count);
    }
}

QJsonObject PDFAgentServer::createToolDefinition(const PDFAssistantTool& tool)
{
    QJsonObject definition;
    definition["name"] = tool.name;
    definition["description"] = tool.description;
    definition["inputSchema"] = tool.inputSchema.isEmpty() ? QJsonObject({ { "type", "object" } }) : tool.inputSchema;

    // Tools reading the document only run in the worker thread
    const bool isReadOnly = !tool.mainThread && !tool.asyncHandler && !tool.writesFiles;
    QJsonObject annotations;
    annotations["readOnlyHint"] = isReadOnly;
    if (!isReadOnly)
    {
        // A written file can replace another file
        annotations["destructiveHint"] = tool.writesFiles;
    }
    annotations["openWorldHint"] = false;
    definition["annotations"] = annotations;
    return definition;
}

QJsonObject PDFAgentServer::createToolCallResult(const PDFAssistantToolResult& result)
{
    QJsonArray content;
    if (!result.text.isEmpty() || result.image.isNull())
    {
        QJsonObject text;
        text["type"] = "text";
        text["text"] = result.text.isEmpty() ? QStringLiteral("Done.") : result.text;
        content.append(text);
    }

    if (!result.image.isNull())
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        result.image.save(&buffer, "PNG");

        QJsonObject image;
        image["type"] = "image";
        image["mimeType"] = "image/png";
        image["data"] = QString::fromLatin1(data.toBase64());
        content.append(image);
    }

    QJsonObject callResult;
    callResult["content"] = content;
    callResult["isError"] = result.error;
    return callResult;
}

QString PDFAgentServer::getInstructions()
{
    return QStringLiteral(
        "Tools of the PDF4QT Editor running on the computer of the user. The tools work with the document of the current tab of the editor; "
        "the user sees every change, each change is one step of the undo history (Ctrl+Z), and nothing is saved until save_document is used. "
        "Pages are 1-based. Positions are fractions of the page as it is displayed: [x, y] points and [left, top, right, bottom] regions, "
        "(0, 0) is the top left corner and (1, 1) the bottom right corner. "
        "Typical takeoff: open_document, get_document_info, view_page and get_page_text to read the sheets and the schedules, "
        "get_sheet_scale / set_sheet_scale to check the scale, find_similar_symbols with a region around one fixture symbol and then "
        "add_count_markers with the found points to count the fixtures of a type, add_measurement for lengths (wire runs, trenches) and areas, "
        "add_markup for clouds and comments, get_takeoff_summary or get_fixture_counts for the totals and export_takeoff for a spreadsheet. "
        "Look at the page (view_page with a region) before counting, and tell the user what was counted and what is uncertain.");
}

QJsonObject PDFAgentServer::createResponse(const QJsonValue& id, const QJsonObject& result)
{
    QJsonObject response;
    response["jsonrpc"] = "2.0";
    response["id"] = id;
    response["result"] = result;
    return response;
}

QJsonObject PDFAgentServer::normalizeArguments(const QJsonObject& schema, QJsonObject arguments)
{
    const QJsonObject properties = schema.value("properties").toObject();
    for (auto it = arguments.begin(); it != arguments.end(); ++it)
    {
        const QJsonValue value = it.value();
        if (properties.value(it.key()).toObject().value("type").toString() == QLatin1String("string") && (value.isDouble() || value.isBool()))
        {
            it.value() = value.toVariant().toString();
        }
    }
    return arguments;
}

QJsonObject PDFAgentServer::createError(const QJsonValue& id, int code, const QString& message)
{
    QJsonObject error;
    error["code"] = code;
    error["message"] = message;

    QJsonObject response;
    response["jsonrpc"] = "2.0";
    response["id"] = id.isUndefined() ? QJsonValue() : id;
    response["error"] = error;
    return response;
}

PDFAgentHttpServer::PDFAgentHttpServer(PDFAgentServer* server, QObject* parent) :
    BaseClass(parent),
    m_server(server),
    m_tcpServer(new QTcpServer(this))
{
    connect(m_tcpServer, &QTcpServer::newConnection, this, &PDFAgentHttpServer::onNewConnection);
}

PDFAgentHttpServer::~PDFAgentHttpServer()
{
    stop();
}

bool PDFAgentHttpServer::start(quint16 port, const QByteArray& token, QString* errorMessage)
{
    stop();

    if (token.size() < 16)
    {
        if (errorMessage)
        {
            *errorMessage = tr("The secret token is too short.");
        }
        return false;
    }

    // Only the loopback interface - the tunnel runs on the same computer
    if (!m_tcpServer->listen(QHostAddress::LocalHost, port))
    {
        if (errorMessage)
        {
            *errorMessage = tr("The port %1 can't be used: %2").arg(port).arg(m_tcpServer->errorString());
        }
        return false;
    }

    m_token = token;
    return true;
}

void PDFAgentHttpServer::stop()
{
    if (m_tcpServer->isListening())
    {
        m_tcpServer->close();
    }
    m_token.clear();
}

bool PDFAgentHttpServer::isListening() const
{
    return m_tcpServer->isListening();
}

quint16 PDFAgentHttpServer::getPort() const
{
    return m_tcpServer->serverPort();
}

QByteArray PDFAgentHttpServer::createToken()
{
    QByteArray data(32, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(data.data()), data.size() / int(sizeof(quint32)));
    return data.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

bool PDFAgentHttpServer::isTokenEqual(const QByteArray& token1, const QByteArray& token2)
{
    if (token1.isEmpty() || token1.size() != token2.size())
    {
        return false;
    }

    unsigned char difference = 0;
    for (qsizetype i = 0; i < token1.size(); ++i)
    {
        difference |= static_cast<unsigned char>(token1[i] ^ token2[i]);
    }
    return difference == 0;
}

void PDFAgentHttpServer::onNewConnection()
{
    while (QTcpSocket* socket = m_tcpServer->nextPendingConnection())
    {
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void PDFAgentHttpServer::onReadyRead(QTcpSocket* socket)
{
    if (socket->property("pdf4qtHandled").toBool())
    {
        socket->readAll();
        return;
    }

    QByteArray request = socket->property("pdf4qtRequest").toByteArray() + socket->readAll();
    if (request.size() > MAXIMAL_REQUEST_SIZE)
    {
        sendResponse(socket, 413, "Payload Too Large", QByteArray());
        return;
    }

    const qsizetype headerEnd = request.indexOf("\r\n\r\n");
    if (headerEnd < 0)
    {
        socket->setProperty("pdf4qtRequest", request);
        return;
    }

    const QList<QByteArray> headerLines = request.left(headerEnd).split('\n');
    const QList<QByteArray> requestLine = headerLines.value(0).trimmed().split(' ');
    const QByteArray method = requestLine.value(0);
    const QByteArray path = requestLine.value(1);

    QByteArray authorization;
    qint64 contentLength = 0;
    bool isChunked = false;
    for (qsizetype i = 1; i < headerLines.size(); ++i)
    {
        const QByteArray line = headerLines[i].trimmed();
        const qsizetype colon = line.indexOf(':');
        if (colon < 0)
        {
            continue;
        }

        const QByteArray name = line.left(colon).trimmed().toLower();
        const QByteArray value = line.mid(colon + 1).trimmed();
        if (name == "content-length")
        {
            contentLength = value.toLongLong();
        }
        else if (name == "authorization")
        {
            authorization = value;
        }
        else if (name == "transfer-encoding" && value.toLower() != "identity")
        {
            isChunked = true;
        }
    }

    if (isChunked)
    {
        sendResponse(socket, 411, "Length Required", QByteArray());
        return;
    }

    if (contentLength < 0 || contentLength > MAXIMAL_REQUEST_SIZE)
    {
        sendResponse(socket, 413, "Payload Too Large", QByteArray());
        return;
    }

    const QByteArray body = request.mid(headerEnd + 4);
    if (body.size() < contentLength)
    {
        socket->setProperty("pdf4qtRequest", request);
        return;
    }
    socket->setProperty("pdf4qtRequest", QVariant());
    socket->setProperty("pdf4qtHandled", true);

    // Token in the header or in the path /mcp/<token>
    QByteArray token;
    if (authorization.toLower().startsWith("bearer "))
    {
        token = authorization.mid(7).trimmed();
    }

    QByteArray route = path;
    const qsizetype queryStart = route.indexOf('?');
    if (queryStart >= 0)
    {
        route.truncate(queryStart);
    }

    if (route.startsWith("/mcp/"))
    {
        if (token.isEmpty())
        {
            token = route.mid(5);
        }
        route = "/mcp";
    }

    if (route != "/mcp")
    {
        sendResponse(socket, 404, "Not Found", QByteArray());
        return;
    }

    if (!isTokenEqual(token, m_token))
    {
        Q_EMIT requestRefused(tr("A request with a wrong token has been refused."));
        sendResponse(socket, 401, "Unauthorized", QByteArray("{\"error\":\"unauthorized\"}"));
        return;
    }

    if (method != "POST")
    {
        // No stream of the server messages (GET) and no sessions (DELETE)
        sendResponse(socket, 405, "Method Not Allowed", QByteArray());
        return;
    }

    QPointer<QTcpSocket> socketPointer(socket);
    const QJsonDocument document = QJsonDocument::fromJson(body.left(contentLength));
    const bool isRequest = document.isObject() && document.object().contains("id") && document.object().contains("method");
    if (document.isObject() && !isRequest)
    {
        // Notifications and responses of the client
        m_server->handleMessage(document.object(), [](const QJsonObject&) { });
        sendResponse(socket, 202, "Accepted", QByteArray());
        return;
    }

    m_server->handleLine(body.left(contentLength), [socketPointer](const QByteArray& response)
    {
        if (socketPointer)
        {
            PDFAgentHttpServer::sendResponse(socketPointer, 200, "OK", response);
        }
    });
}

void PDFAgentHttpServer::sendResponse(QTcpSocket* socket, int statusCode, const QByteArray& statusText, const QByteArray& body, const QByteArray& contentType)
{
    QByteArray response = "HTTP/1.1 " + QByteArray::number(statusCode) + " " + statusText + "\r\n";
    if (!body.isEmpty())
    {
        response += "Content-Type: " + contentType + "\r\n";
    }
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Cache-Control: no-store\r\n";
    response += "Connection: close\r\n\r\n";
    response += body;
    socket->write(response);
    socket->flush();
    socket->disconnectFromHost();
}

}   // namespace pdf
