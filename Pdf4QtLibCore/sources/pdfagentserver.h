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


#ifndef PDFAGENTSERVER_H
#define PDFAGENTSERVER_H

#include "pdfglobal.h"
#include "pdfassistant.h"

#include <QObject>
#include <QJsonObject>
#include <QPointer>

#include <deque>
#include <functional>
#include <memory>

class QLocalServer;
class QLocalSocket;
class QTcpServer;
class QTcpSocket;
class QThread;

namespace pdf
{

/// Application, which offers its tools to the agents connected by the agent
/// connection (\ref PDFAgentServer). The host decides, which document the
/// tools work with (the document of the current tab of the editor).
class PDF4QTLIBCORESHARED_EXPORT PDFAgentHost
{
public:
    explicit PDFAgentHost() = default;
    virtual ~PDFAgentHost() = default;

    /// Returns the tools available now
    virtual PDFAssistantTools getAgentTools() = 0;

    /// Returns the context of the tools: the copy of the current document (the
    /// context can hold no document, when no document is open). A new context
    /// is returned after the document has been changed.
    virtual std::shared_ptr<PDFAssistantToolContext> getAgentContext() = 0;

    /// Called after a tool has been used by an agent
    /// \param name Name of the tool
    /// \param result Result of the tool
    virtual void onAgentToolUsed(const QString& name, const PDFAssistantToolResult& result);
};

/// Agent connection: the tools of the editor (the tools of the AI assistant,
/// tools changing the document and the tools of the plugins) offered to AI
/// agents running on the same computer (Claude Desktop, Claude Code, Grok Bot
/// using the commands of the computer, ...). The server listens on a local
/// socket (a named pipe on Windows) accessible only by the current user. Each
/// line is a JSON-RPC 2.0 message of the Model Context Protocol (MCP), so the
/// command line program Pdf4QtAgent only passes the lines between the standard
/// input/output of an MCP client and the socket. Tool calls run one after
/// another, tools reading the document in a worker thread with their own copy
/// of the document, tools changing the document in the main thread.
class PDF4QTLIBCORESHARED_EXPORT PDFAgentServer : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAgentServer(PDFAgentHost* host, QObject* parent = nullptr);
    virtual ~PDFAgentServer() override;

    using ResponseFunction = std::function<void(const QJsonObject&)>;

    /// Starts listening. Fails, if another application already listens on the name.
    /// \param serverName Name of the local socket (\ref getDefaultServerName)
    /// \param errorMessage Error message
    bool start(const QString& serverName, QString* errorMessage);

    /// Stops listening and closes the connections (a running tool finishes in the background)
    void stop();

    bool isListening() const;
    QString getServerName() const;
    int getConnectionCount() const { return m_connectionCount; }

    /// Handles a JSON-RPC message. The response is given to the function (later, if a tool
    /// runs in the worker thread). Notifications get no response.
    /// \param message Message
    /// \param respond Function receiving the response
    void handleMessage(const QJsonObject& message, ResponseFunction respond);

    /// Handles a line of the protocol (JSON text of a message), the response is a line too
    void handleLine(const QByteArray& line, std::function<void(const QByteArray&)> respond);

    /// Returns the name of the local socket of the current user. The environment
    /// variable PDF4QT_AGENT_SERVER replaces it (tests, more instances).
    static QString getDefaultServerName();

    /// Returns the definition of the tool in the form of the tools/list result
    static QJsonObject createToolDefinition(const PDFAssistantTool& tool);

    /// Returns the result of the tools/call request
    static QJsonObject createToolCallResult(const PDFAssistantToolResult& result);

    /// Returns the instructions given to the agent in the initialize result
    static QString getInstructions();

    /// Newest version of the protocol, older versions requested by the client are accepted
    static constexpr const char* PROTOCOL_VERSION = "2025-06-18";

    /// Name of the server in the initialize result
    static constexpr const char* SERVER_NAME = "pdf4qt-editor";

    /// Maximal length of a line (a longer message closes the connection)
    static constexpr qint64 MAXIMAL_LINE_LENGTH = 64 * 1024 * 1024;

    /// Time, after which a tool finishing later is answered by an error, so the server is not blocked forever
    static constexpr int ASYNC_TOOL_TIMEOUT = 15 * 60 * 1000;

signals:
    /// Count of the connected agents has been changed
    void connectionCountChanged(int count);

    /// A tool has been used (activity, which can be shown to the user)
    void toolUsed(QString activity);

private:
    struct Request
    {
        QJsonObject message;
        ResponseFunction respond;
    };

    void onNewConnection();
    void onReadyRead(QLocalSocket* socket);
    void processQueue();
    void callTool(const Request& request);
    void finishToolCall(const Request& request, const QString& name, const PDFAssistantToolResult& result);
    void setConnectionCount(int count);

    static QJsonObject createResponse(const QJsonValue& id, const QJsonObject& result);
    static QJsonObject createError(const QJsonValue& id, int code, const QString& message);

    /// Numbers and booleans given for text properties of the schema are converted to texts
    static QJsonObject normalizeArguments(const QJsonObject& schema, QJsonObject arguments);

    PDFAgentHost* m_host;
    QLocalServer* m_server;
    std::deque<Request> m_queue;
    bool m_isBusy = false;
    QThread* m_toolThread = nullptr;
    std::shared_ptr<PDFAssistantToolContext> m_runningContext;
    int m_connectionCount = 0;
    std::shared_ptr<bool> m_alive;
};

/// Agent connection over HTTP (the Streamable HTTP transport of MCP, without the
/// server sent events), for agents running in a cloud (Grok Bot), which reach the
/// editor through a tunnel (cloudflared, ngrok, ...) forwarding the public HTTPS
/// address to this server. It listens only on the loopback interface and every
/// request must carry the secret token: header "Authorization: Bearer <token>",
/// or the address /mcp/<token> for clients, which can't set headers. Each request
/// is one JSON-RPC message, the response is JSON, the connection is closed after it.
class PDF4QTLIBCORESHARED_EXPORT PDFAgentHttpServer : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param server Server handling the messages (its local socket need not listen)
    explicit PDFAgentHttpServer(PDFAgentServer* server, QObject* parent = nullptr);
    virtual ~PDFAgentHttpServer() override;

    /// Starts listening on the loopback interface
    /// \param port Port (0 chooses a free port)
    /// \param token Secret token (at least 16 characters)
    /// \param errorMessage Error message
    bool start(quint16 port, const QByteArray& token, QString* errorMessage);
    void stop();

    bool isListening() const;
    quint16 getPort() const;

    /// Returns a new random token (43 characters of base64url)
    static QByteArray createToken();

    /// Compares the tokens in a constant time
    static bool isTokenEqual(const QByteArray& token1, const QByteArray& token2);

    static constexpr quint16 DEFAULT_PORT = 8765;
    static constexpr qint64 MAXIMAL_REQUEST_SIZE = 16 * 1024 * 1024;

signals:
    /// A request with a wrong token has been refused
    void requestRefused(QString reason);

private:
    void onNewConnection();
    void onReadyRead(QTcpSocket* socket);
    static void sendResponse(QTcpSocket* socket, int statusCode, const QByteArray& statusText, const QByteArray& body, const QByteArray& contentType = "application/json");

    PDFAgentServer* m_server;
    QTcpServer* m_tcpServer;
    QByteArray m_token;
};

}   // namespace pdf

#endif // PDFAGENTSERVER_H
