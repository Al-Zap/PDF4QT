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
#include "pdfagenttools.h"
#include "pdfrenderer.h"
#include "pdfagentconnection.h"
#include "pdfassistant.h"
#include "pdfdocumentbuilder.h"
#include "pdfdocumentreader.h"
#include "pdfdocumentwriter.h"
#include "pdfeditormainwindow.h"
#include "pdfeditortabwindow.h"
#include "pdfmarkupslist.h"
#include "pdfprogramcontroller.h"
#include "pdfutils.h"

#include <QtTest>
#include <QBuffer>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QProcess>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

/// Host of the agent connection of the test: its own tools and document
class AgentTestHost : public pdf::PDFAgentHost
{
public:
    virtual pdf::PDFAssistantTools getAgentTools() override { return tools; }

    virtual std::shared_ptr<pdf::PDFAssistantToolContext> getAgentContext() override
    {
        return std::make_shared<pdf::PDFAssistantToolContext>(document.get(), QStringLiteral("test.pdf"));
    }

    virtual void onAgentToolUsed(const QString& name, const pdf::PDFAssistantToolResult& result) override
    {
        usedTools << name;
        Q_UNUSED(result);
    }

    pdf::PDFAssistantTools tools;
    std::shared_ptr<pdf::PDFDocument> document;
    QStringList usedTools;
};

class AgentTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void protocol();
    void toolExecution();
    void localSocket();
    void http();
    void argumentsAndOrder();
    void documentTools();
    void agentProgram();
    void agentProgramMcp();
    void editorTools();
    void dialog();

private:
    /// Tools of the test host: echo (worker thread), main (main thread), later (asynchronous),
    /// failing (exception), image (image result), document (needs the document)
    static pdf::PDFAssistantTools createTestTools();

    /// Sends the message to the server and waits for the response
    static QJsonObject call(pdf::PDFAgentServer& server, const QJsonObject& message);
    static QJsonObject callTool(pdf::PDFAgentServer& server, const QString& name, const QJsonObject& arguments);
    static QString getText(const QJsonObject& response);

    /// Document with an upright page (612 x 792 pt) and a rotated page
    static std::shared_ptr<pdf::PDFDocument> createDocument();

    /// Plan 1224 x 792 pt with six fixture symbols, written into the file
    static bool writePlan(const QString& fileName, std::vector<QPointF>* symbolCenters);

    QString getAgentProgram() const;
    bool runAgent(const QStringList& arguments, QByteArray* output, QByteArray* errorOutput, int* exitCode, const QByteArray& input = QByteArray());

    QTemporaryDir m_directory;
    QString m_serverName;
};

void AgentTest::initTestCase()
{
    QVERIFY(m_directory.isValid());

    // Settings of the application are not touched by the test
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("PDF4QT-UnitTests");
    QCoreApplication::setApplicationName("PDF4QT Agent Test");
    QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).clear();
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).removeRecursively();

    // Connection of the test only, an editor of the user is not reached
    m_serverName = QStringLiteral("pdf4qt-agent-test-%1").arg(QCoreApplication::applicationPid());
    qputenv("PDF4QT_AGENT_SERVER", m_serverName.toLatin1());
    QCOMPARE(pdf::PDFAgentServer::getDefaultServerName(), m_serverName);
}

pdf::PDFAssistantTools AgentTest::createTestTools()
{
    pdf::PDFAssistantTools tools;

    pdf::PDFAssistantTool echo;
    echo.name = QStringLiteral("echo");
    echo.description = QStringLiteral("Returns the input");
    echo.inputSchema = pdf::PDFAssistantDocumentTools::createSchema(QJsonObject());
    echo.needsDocument = false;
    echo.handler = [](pdf::PDFAssistantToolContext&, const QJsonObject& input)
    {
        pdf::PDFAssistantToolResult result;
        result.text = QString::fromUtf8(QJsonDocument(input).toJson(QJsonDocument::Compact));
        result.text += QThread::currentThread() == QCoreApplication::instance()->thread() ? QStringLiteral(" main") : QStringLiteral(" worker");
        result.activity = QStringLiteral("Echo");
        return result;
    };
    tools.push_back(echo);

    pdf::PDFAssistantTool main = echo;
    main.name = QStringLiteral("main");
    main.mainThread = true;
    tools.push_back(main);

    pdf::PDFAssistantTool later;
    later.name = QStringLiteral("later");
    later.description = QStringLiteral("Finishes later");
    later.mainThread = true;
    later.needsDocument = false;
    later.asyncHandler = [](pdf::PDFAssistantToolContext&, const QJsonObject& input, std::function<void(pdf::PDFAssistantToolResult)> finished)
    {
        QTimer::singleShot(50, QCoreApplication::instance(), [input, finished]()
        {
            pdf::PDFAssistantToolResult result;
            result.text = QStringLiteral("later %1").arg(input.value("value").toString());
            finished(result);
            finished(pdf::PDFAssistantToolResult::createError(QStringLiteral("finished twice")));
        });
    };
    tools.push_back(later);

    pdf::PDFAssistantTool failing;
    failing.name = QStringLiteral("failing");
    failing.needsDocument = false;
    failing.handler = [](pdf::PDFAssistantToolContext&, const QJsonObject&) -> pdf::PDFAssistantToolResult
    {
        throw pdf::PDFException(QStringLiteral("broken"));
    };
    tools.push_back(failing);

    pdf::PDFAssistantTool image;
    image.name = QStringLiteral("image");
    image.needsDocument = false;
    image.handler = [](pdf::PDFAssistantToolContext&, const QJsonObject&)
    {
        pdf::PDFAssistantToolResult result;
        result.text = QStringLiteral("picture");
        result.image = QImage(20, 10, QImage::Format_RGB32);
        result.image.fill(Qt::red);
        return result;
    };
    tools.push_back(image);

    pdf::PDFAssistantTool document;
    document.name = QStringLiteral("document");
    document.handler = [](pdf::PDFAssistantToolContext& context, const QJsonObject&)
    {
        pdf::PDFAssistantToolResult result;
        result.text = QStringLiteral("%1 pages").arg(context.getPageCount());
        return result;
    };
    tools.push_back(document);

    pdf::PDFAssistantTool text = echo;
    text.name = QStringLiteral("text");
    QJsonObject textProperties;
    textProperties["type"] = pdf::PDFAssistantDocumentTools::createProperty(QStringLiteral("string"), QStringLiteral("Type"));
    textProperties["count"] = pdf::PDFAssistantDocumentTools::createProperty(QStringLiteral("integer"), QStringLiteral("Count"));
    text.inputSchema = pdf::PDFAssistantDocumentTools::createSchema(textProperties);
    text.writesFiles = true;
    tools.push_back(text);

    pdf::PDFAssistantTool nested = echo;
    nested.name = QStringLiteral("nested");
    nested.mainThread = true;
    nested.handler = [](pdf::PDFAssistantToolContext&, const QJsonObject&)
    {
        // As a dialog with its own event loop
        QEventLoop loop;
        QTimer::singleShot(200, &loop, &QEventLoop::quit);
        loop.exec();

        pdf::PDFAssistantToolResult result;
        result.text = QStringLiteral("nested");
        return result;
    };
    tools.push_back(nested);

    return tools;
}

QJsonObject AgentTest::call(pdf::PDFAgentServer& server, const QJsonObject& message)
{
    std::shared_ptr<QJsonObject> response = std::make_shared<QJsonObject>();
    std::shared_ptr<bool> answered = std::make_shared<bool>(false);
    server.handleMessage(message, [response, answered](const QJsonObject& object)
    {
        *response = object;
        *answered = true;
    });

    QDeadlineTimer deadline(120000);
    while (!*answered && !deadline.hasExpired())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return *response;
}

QJsonObject AgentTest::callTool(pdf::PDFAgentServer& server, const QString& name, const QJsonObject& arguments)
{
    static int id = 1000;
    QJsonObject params;
    params["name"] = name;
    params["arguments"] = arguments;

    QJsonObject message;
    message["jsonrpc"] = "2.0";
    message["id"] = ++id;
    message["method"] = "tools/call";
    message["params"] = params;
    return call(server, message);
}

QString AgentTest::getText(const QJsonObject& response)
{
    QStringList texts;
    for (const QJsonValue& value : response.value("result").toObject().value("content").toArray())
    {
        texts << value.toObject().value("text").toString();
    }
    return texts.join('\n');
}

void AgentTest::protocol()
{
    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);

    // Initialization, older versions of the protocol are accepted
    QJsonObject initialize;
    initialize["jsonrpc"] = "2.0";
    initialize["id"] = 1;
    initialize["method"] = "initialize";
    initialize["params"] = QJsonObject({ { "protocolVersion", "2025-03-26" } });
    QJsonObject response = call(server, initialize);
    QCOMPARE(response.value("id").toInt(), 1);
    QJsonObject result = response.value("result").toObject();
    QCOMPARE(result.value("protocolVersion").toString(), QStringLiteral("2025-03-26"));
    QVERIFY(result.value("capabilities").toObject().contains("tools"));
    QCOMPARE(result.value("serverInfo").toObject().value("name").toString(), QStringLiteral("pdf4qt-editor"));
    QVERIFY(result.value("instructions").toString().contains("fractions"));

    initialize["params"] = QJsonObject({ { "protocolVersion", "1999-01-01" } });
    QCOMPARE(call(server, initialize).value("result").toObject().value("protocolVersion").toString(), QString::fromLatin1(pdf::PDFAgentServer::PROTOCOL_VERSION));

    // Ping, list of the tools with the hints
    QCOMPARE(call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", "p" }, { "method", "ping" } })).value("id").toString(), QStringLiteral("p"));
    const QJsonArray tools = call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", 2 }, { "method", "tools/list" } })).value("result").toObject().value("tools").toArray();
    QCOMPARE(tools.size(), int(host.tools.size()));
    QCOMPARE(tools[0].toObject().value("name").toString(), QStringLiteral("echo"));
    QVERIFY(tools[0].toObject().value("annotations").toObject().value("readOnlyHint").toBool());
    QVERIFY(!tools[1].toObject().value("annotations").toObject().value("readOnlyHint").toBool());
    QCOMPARE(tools[0].toObject().value("inputSchema").toObject().value("type").toString(), QStringLiteral("object"));

    // Errors of the protocol
    QCOMPARE(call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", 3 }, { "method", "resources/templates/list" } })).value("error").toObject().value("code").toInt(), -32601);
    QCOMPARE(callTool(server, QStringLiteral("unknown"), QJsonObject()).value("error").toObject().value("code").toInt(), -32602);
    QJsonObject badArguments({ { "jsonrpc", "2.0" }, { "id", 4 }, { "method", "tools/call" }, { "params", QJsonObject({ { "name", "echo" }, { "arguments", 5 } }) } });
    QCOMPARE(call(server, badArguments).value("error").toObject().value("code").toInt(), -32602);
    QCOMPARE(call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", 5 } })).value("error").toObject().value("code").toInt(), -32600);

    QByteArray lineResponse;
    server.handleLine("{not json", [&lineResponse](const QByteArray& line) { lineResponse = line; });
    QCOMPARE(QJsonDocument::fromJson(lineResponse).object().value("error").toObject().value("code").toInt(), -32700);
    lineResponse.clear();
    server.handleLine("[1, 2]", [&lineResponse](const QByteArray& line) { lineResponse = line; });
    QCOMPARE(QJsonDocument::fromJson(lineResponse).object().value("error").toObject().value("code").toInt(), -32700);

    // Notifications and responses of the client get no response
    bool answered = false;
    server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "method", "notifications/initialized" } }), [&answered](const QJsonObject&) { answered = true; });
    server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 7 }, { "result", QJsonObject() } }), [&answered](const QJsonObject&) { answered = true; });
    QCoreApplication::processEvents();
    QVERIFY(!answered);
}

void AgentTest::toolExecution()
{
    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);

    // Tools reading the document run in the worker thread, the others in the main thread
    QJsonObject response = callTool(server, QStringLiteral("echo"), QJsonObject({ { "value", 3 } }));
    QCOMPARE(getText(response), QStringLiteral("{\"value\":3} worker"));
    QVERIFY(!response.value("result").toObject().value("isError").toBool());
    QCOMPARE(getText(callTool(server, QStringLiteral("main"), QJsonObject())), QStringLiteral("{} main"));
    QCOMPARE(host.usedTools, QStringList({ "echo", "main" }));

    // Asynchronous tool, answered once
    response = callTool(server, QStringLiteral("later"), QJsonObject({ { "value", "x" } }));
    QCOMPARE(getText(response), QStringLiteral("later x"));
    QVERIFY(!response.value("result").toObject().value("isError").toBool());

    // Requests are answered in their order, also when the first one finishes later
    QStringList order;
    server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/call" }, { "params", QJsonObject({ { "name", "later" } }) } }), [&order](const QJsonObject&) { order << "later"; });
    server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 2 }, { "method", "tools/call" }, { "params", QJsonObject({ { "name", "main" } }) } }), [&order](const QJsonObject&) { order << "main"; });
    server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 3 }, { "method", "ping" } }), [&order](const QJsonObject&) { order << "ping"; });
    QTRY_COMPARE(order.size(), 3);
    QCOMPARE(order, QStringList({ "later", "main", "ping" }));

    // Exceptions are errors of the tool
    response = callTool(server, QStringLiteral("failing"), QJsonObject());
    QVERIFY(response.value("result").toObject().value("isError").toBool());
    QVERIFY(getText(response).contains("broken"));

    // Images are PNG data
    response = callTool(server, QStringLiteral("image"), QJsonObject());
    const QJsonArray content = response.value("result").toObject().value("content").toArray();
    QCOMPARE(content.size(), 2);
    QCOMPARE(content[1].toObject().value("type").toString(), QStringLiteral("image"));
    QCOMPARE(content[1].toObject().value("mimeType").toString(), QStringLiteral("image/png"));
    const QImage image = QImage::fromData(QByteArray::fromBase64(content[1].toObject().value("data").toString().toLatin1()), "PNG");
    QCOMPARE(image.size(), QSize(20, 10));

    // Tools of the document need the document
    response = callTool(server, QStringLiteral("document"), QJsonObject());
    QVERIFY(response.value("result").toObject().value("isError").toBool());
    QVERIFY(getText(response).contains("open_document"));
    host.document = createDocument();
    QCOMPARE(getText(callTool(server, QStringLiteral("document"), QJsonObject())), QStringLiteral("2 pages"));
}

void AgentTest::localSocket()
{
    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);
    QSignalSpy connectionSpy(&server, &pdf::PDFAgentServer::connectionCountChanged);

    QString errorMessage;
    QVERIFY2(server.start(m_serverName, &errorMessage), qPrintable(errorMessage));
    QVERIFY(server.isListening());
    QCOMPARE(server.getServerName(), m_serverName);

    // The second editor does not take over the connection
    pdf::PDFAgentServer secondServer(&host);
    QVERIFY(!secondServer.start(m_serverName, &errorMessage));
    QVERIFY(errorMessage.contains("Another window"));

    QLocalSocket socket;
    socket.connectToServer(m_serverName);
    QVERIFY(socket.waitForConnected(3000));
    QTRY_COMPARE(server.getConnectionCount(), 1);

    // Two messages in one write, the responses are lines
    socket.write("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}\n"
                 "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n");
    socket.write("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"a\":\"\xc5\xbe\"}}}\n");
    socket.flush();

    QList<QJsonObject> responses;
    QTRY_VERIFY_WITH_TIMEOUT([&]()
    {
        while (socket.canReadLine())
        {
            responses << QJsonDocument::fromJson(socket.readLine()).object();
        }
        return responses.size() >= 2;
    }(), 10000);
    QCOMPARE(responses[0].value("id").toInt(), 1);
    QCOMPARE(responses[1].value("id").toInt(), 2);
    QCOMPARE(getText(responses[1]), QStringLiteral("{\"a\":\"ž\"} worker"));

    socket.disconnectFromServer();
    QTRY_COMPARE(server.getConnectionCount(), 0);
    QVERIFY(connectionSpy.count() >= 2);

    server.stop();
    QVERIFY(!server.isListening());

    // The name is free again
    QVERIFY(secondServer.start(m_serverName, &errorMessage));
    secondServer.stop();
}

void AgentTest::http()
{
    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);
    pdf::PDFAgentHttpServer httpServer(&server);

    QString errorMessage;
    QVERIFY(!httpServer.start(0, "short", &errorMessage));

    const QByteArray token = pdf::PDFAgentHttpServer::createToken();
    QCOMPARE(token.size(), 43);
    QVERIFY(token != pdf::PDFAgentHttpServer::createToken());
    QVERIFY(pdf::PDFAgentHttpServer::isTokenEqual(token, token));
    QVERIFY(!pdf::PDFAgentHttpServer::isTokenEqual(token, token.left(42) + "x"));
    QVERIFY(!pdf::PDFAgentHttpServer::isTokenEqual(QByteArray(), QByteArray()));

    QVERIFY2(httpServer.start(0, token, &errorMessage), qPrintable(errorMessage));
    QVERIFY(httpServer.isListening());
    const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(httpServer.getPort());
    QSignalSpy refusedSpy(&httpServer, &pdf::PDFAgentHttpServer::requestRefused);

    QNetworkAccessManager manager;
    auto send = [&](const QByteArray& verb, const QString& path, const QByteArray& authorization, const QByteArray& body, QByteArray* responseBody) -> int
    {
        QNetworkRequest request(QUrl(baseUrl + path));
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        request.setRawHeader("Accept", "application/json, text/event-stream");
        if (!authorization.isEmpty())
        {
            request.setRawHeader("Authorization", authorization);
        }

        QNetworkReply* reply = manager.sendCustomRequest(request, verb, body);
        QSignalSpy finishedSpy(reply, &QNetworkReply::finished);
        if (!reply->isFinished() && !finishedSpy.wait(10000))
        {
            return -1;
        }
        *responseBody = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        reply->deleteLater();
        return status;
    };

    const QByteArray toolCall = "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"b\":1}}}";
    QByteArray body;
    QCOMPARE(send("POST", "/mcp", "Bearer " + token, toolCall, &body), 200);
    QCOMPARE(getText(QJsonDocument::fromJson(body).object()), QStringLiteral("{\"b\":1} worker"));

    // Token in the path
    QCOMPARE(send("POST", "/mcp/" + QString::fromLatin1(token), QByteArray(), toolCall, &body), 200);
    QCOMPARE(QJsonDocument::fromJson(body).object().value("id").toInt(), 9);

    // Wrong or missing token
    QCOMPARE(send("POST", "/mcp", "Bearer wrong", toolCall, &body), 401);
    QCOMPARE(send("POST", "/mcp", QByteArray(), toolCall, &body), 401);
    QCOMPARE(send("POST", "/mcp/" + QString::fromLatin1(token.left(20)), QByteArray(), toolCall, &body), 401);
    QCOMPARE(refusedSpy.count(), 3);

    // Other paths and methods, notifications
    QCOMPARE(send("POST", "/other", "Bearer " + token, toolCall, &body), 404);
    QCOMPARE(send("GET", "/mcp", "Bearer " + token, QByteArray(), &body), 405);
    QCOMPARE(send("POST", "/mcp", "Bearer " + token, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", &body), 202);
    QVERIFY(body.isEmpty());
    QCOMPARE(send("POST", "/mcp", "Bearer " + token, "{broken", &body), 200);
    QCOMPARE(QJsonDocument::fromJson(body).object().value("error").toObject().value("code").toInt(), -32700);

    // A chunked body is refused, the endpoint needs the length
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, httpServer.getPort());
    QTRY_COMPARE(socket.state(), QAbstractSocket::ConnectedState);
    socket.write("POST /mcp HTTP/1.1\r\nHost: localhost\r\nAuthorization: Bearer " + token + "\r\nTransfer-Encoding: chunked\r\n\r\n" +
                 QByteArray::number(toolCall.size(), 16) + "\r\n" + toolCall + "\r\n0\r\n\r\n");
    QByteArray rawResponse;
    QDeadlineTimer rawDeadline(5000);
    while (!rawResponse.contains("\r\n\r\n") && !rawDeadline.hasExpired())
    {
        // The server runs in this thread, the events are processed
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        rawResponse += socket.readAll();
    }
    QVERIFY2(rawResponse.startsWith("HTTP/1.1 411"), rawResponse.constData());

    httpServer.stop();
    QVERIFY(!httpServer.isListening());
}

void AgentTest::argumentsAndOrder()
{
    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);

    // Numbers given for texts (a fixture type 2 typed on the command line) become texts, other values stay
    QCOMPARE(getText(callTool(server, QStringLiteral("text"), QJsonObject({ { "type", 2 }, { "count", 3 } }))), QStringLiteral("{\"count\":3,\"type\":\"2\"} worker"));
    QCOMPARE(getText(callTool(server, QStringLiteral("text"), QJsonObject({ { "type", true } }))), QStringLiteral("{\"type\":\"true\"} worker"));

    // A tool writing files is not read only
    const QJsonObject list = call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/list" } }));
    for (const QJsonValue& value : list.value("result").toObject().value("tools").toArray())
    {
        const QJsonObject tool = value.toObject();
        const QJsonObject annotations = tool.value("annotations").toObject();
        if (tool.value("name").toString() == QLatin1String("text"))
        {
            QVERIFY(!annotations.value("readOnlyHint").toBool());
            QVERIFY(annotations.value("destructiveHint").toBool());
        }
        else if (tool.value("name").toString() == QLatin1String("echo"))
        {
            QVERIFY(annotations.value("readOnlyHint").toBool());
        }
    }

    // A request coming during the event loop of a tool (dialog) waits for its end
    std::shared_ptr<QStringList> order = std::make_shared<QStringList>();
    QTimer::singleShot(50, &server, [&server, order]()
    {
        server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 3 }, { "method", "tools/call" }, { "params", QJsonObject({ { "name", "main" }, { "arguments", QJsonObject() } }) } }),
                             [order](const QJsonObject&) { order->append(QStringLiteral("main")); });
    });
    server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 2 }, { "method", "tools/call" }, { "params", QJsonObject({ { "name", "nested" }, { "arguments", QJsonObject() } }) } }),
                         [order](const QJsonObject&) { order->append(QStringLiteral("nested")); });
    QTRY_COMPARE(order->size(), 2);
    QCOMPARE(*order, QStringList({ QStringLiteral("nested"), QStringLiteral("main") }));

    // Requests waiting in the queue are answered, when the server stops
    std::shared_ptr<QJsonObject> stopped = std::make_shared<QJsonObject>();
    QTimer::singleShot(50, &server, [&server, stopped]()
    {
        server.handleMessage(QJsonObject({ { "jsonrpc", "2.0" }, { "id", 5 }, { "method", "tools/list" } }), [stopped](const QJsonObject& response) { *stopped = response; });
        server.stop();
    });
    call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", 4 }, { "method", "tools/call" }, { "params", QJsonObject({ { "name", "nested" }, { "arguments", QJsonObject() } }) } }));
    QCOMPARE(stopped->value("error").toObject().value("code").toInt(), -32000);
}

std::shared_ptr<pdf::PDFDocument> AgentTest::createDocument()
{
    pdf::PDFDocumentBuilder builder;
    builder.appendPage(QRectF(0, 0, 612, 792));
    const pdf::PDFObjectReference rotatedPage = builder.appendPage(QRectF(0, 0, 612, 792));
    builder.setPageRotation(rotatedPage, pdf::PageRotation::Rotate90);
    return std::make_shared<pdf::PDFDocument>(builder.build());
}

void AgentTest::documentTools()
{
    std::shared_ptr<pdf::PDFDocument> document = createDocument();
    int modificationCount = 0;

    pdf::PDFAgentEditor editor;
    editor.getDocument = [&document]() -> const pdf::PDFDocument* { return document.get(); };
    editor.applyModification = [&document, &modificationCount](pdf::PDFDocumentModifier& modifier)
    {
        document = std::make_shared<pdf::PDFDocument>(*modifier.getDocument());
        ++modificationCount;
    };

    pdf::PDFAssistantTools tools = pdf::PDFAgentDocumentTools::createTools(editor);
    auto run = [&](const QString& name, const QJsonObject& input)
    {
        auto it = std::find_if(tools.cbegin(), tools.cend(), [&name](const pdf::PDFAssistantTool& tool) { return tool.name == name; });
        if (it == tools.cend())
        {
            return pdf::PDFAssistantToolResult::createError(QStringLiteral("missing tool"));
        }
        pdf::PDFAssistantToolContext context(document.get(), QStringLiteral("plan.pdf"));
        return it->handler(context, input);
    };

    // The matrix is the inverse of the matrix of the assistant (also on the rotated page)
    for (pdf::PDFInteger pageIndex : { 0, 1 })
    {
        pdf::PDFAssistantToolContext context(document.get(), QString());
        const QTransform roundTrip = context.getPageToViewMatrix(pageIndex) * pdf::PDFAgentDocumentTools::getViewToPageMatrix(document.get(), pageIndex);
        QVERIFY(qFuzzyCompare(roundTrip.m11(), 1.0) && qFuzzyIsNull(roundTrip.m12()) && qFuzzyIsNull(roundTrip.m21()) && qFuzzyCompare(roundTrip.m22(), 1.0));
        QVERIFY(qAbs(roundTrip.dx()) < 1e-9 && qAbs(roundTrip.dy()) < 1e-9);
    }
    QCOMPARE(pdf::PDFAgentDocumentTools::getViewToPageMatrix(document.get(), 0).map(QPointF(0.0, 0.0)), QPointF(0.0, 792.0));
    QCOMPARE(pdf::PDFAgentDocumentTools::getViewToPageMatrix(document.get(), 1).map(QPointF(0.0, 0.0)), QPointF(0.0, 0.0));

    // The fractions cover the whole page, also when a rotated page is not a square
    QCOMPARE(pdf::PDFAgentDocumentTools::getViewToPageMatrix(document.get(), 1).map(QPointF(1.0, 1.0)), QPointF(612.0, 792.0));
    QCOMPARE(pdf::PDFAgentDocumentTools::getViewToPageMatrix(document.get(), 1).map(QPointF(1.0, 0.0)), QPointF(0.0, 792.0));
    for (pdf::PageRotation rotation : { pdf::PageRotation::None, pdf::PageRotation::Rotate90, pdf::PageRotation::Rotate180, pdf::PageRotation::Rotate270 })
    {
        const QRectF pageBox(10, 20, 612, 792);
        const QRectF deviceRectangle(5, 7, 300, 100);
        const QTransform matrix = pdf::PDFRenderer::createMediaBoxToDevicePointMatrix(pdf::PDFPage::getRotatedBox(pageBox, rotation), deviceRectangle, rotation);
        const QRectF mapped = matrix.mapRect(pageBox);
        QVERIFY2(qAbs(mapped.left() - 5) < 1e-6 && qAbs(mapped.top() - 7) < 1e-6 && qAbs(mapped.right() - 305) < 1e-6 && qAbs(mapped.bottom() - 107) < 1e-6,
                 qPrintable(QString("rotation %1").arg(int(rotation))));
    }

    // Every kind of the markup
    const QJsonArray region({ 0.1, 0.1, 0.3, 0.2 });
    const QJsonArray points({ QJsonArray({ 0.5, 0.5 }), QJsonArray({ 0.6, 0.5 }), QJsonArray({ 0.6, 0.6 }) });
    const QJsonArray twoPoints({ QJsonArray({ 0.5, 0.7 }), QJsonArray({ 0.7, 0.8 }) });
    const QList<QJsonObject> inputs =
    {
        QJsonObject({ { "page", 1 }, { "kind", "cloud" }, { "region", region }, { "comment", "Check the pole" }, { "subject", "Review" } }),
        QJsonObject({ { "page", 1 }, { "kind", "cloud" }, { "points", points } }),
        QJsonObject({ { "page", 1 }, { "kind", "rectangle" }, { "region", region }, { "color", "#0000ff" } }),
        QJsonObject({ { "page", 1 }, { "kind", "ellipse" }, { "region", region } }),
        QJsonObject({ { "page", 1 }, { "kind", "polygon" }, { "points", points } }),
        QJsonObject({ { "page", 2 }, { "kind", "polyline" }, { "points", points }, { "width", 3 } }),
        QJsonObject({ { "page", 2 }, { "kind", "line" }, { "points", twoPoints } }),
        QJsonObject({ { "page", 2 }, { "kind", "arrow" }, { "points", twoPoints } }),
        QJsonObject({ { "page", "2" }, { "kind", "text_box" }, { "region", region }, { "comment", "Pole P-3" } }),
        QJsonObject({ { "page", 2 }, { "kind", "note" }, { "region", region }, { "comment", "Note" } }),
        QJsonObject({ { "page", 2 }, { "kind", "highlight" }, { "region", region } })
    };

    QStringList ids;
    for (const QJsonObject& input : inputs)
    {
        const pdf::PDFAssistantToolResult result = run(QStringLiteral("add_markup"), input);
        QVERIFY2(!result.error, qPrintable(result.text));
        QVERIFY(!result.activity.isEmpty());
        const QRegularExpressionMatch match = QRegularExpression(QStringLiteral("with id (\\d+) on page")).match(result.text);
        QVERIFY(match.hasMatch());
        ids << match.captured(1);
    }
    QCOMPARE(modificationCount, inputs.size());

    pdf::PDFMarkupsListItems items = pdf::PDFMarkupsList::collect(document.get());
    QCOMPARE(int(items.size()), inputs.size());
    QCOMPARE(items[0].subject, QStringLiteral("Review"));
    QCOMPARE(items[0].contents, QStringLiteral("Check the pole"));
    QCOMPARE(items[0].kind, pdf::PDFMarkupKind::Cloud);

    // The rectangle lies in the region (612 x 792 pt, the border widens it a little)
    const QRectF rectangle = items[2].rectangle;
    QVERIFY(qAbs(rectangle.left() - 61.2) < 3.0 && qAbs(rectangle.right() - 183.6) < 3.0);
    QVERIFY(qAbs(rectangle.top() - 633.6) < 3.0 && qAbs(rectangle.bottom() - 712.8) < 3.0);

    // The cloud has the cloudy border
    const pdf::PDFDictionary* cloud = document->getStorage().getDictionaryFromObject(document->getObjectByReference(items[0].annotation));
    QVERIFY(cloud && cloud->hasKey("BE"));

    // list_markups of the assistant shows the ids
    {
        pdf::PDFAssistantTools assistantTools = pdf::PDFAssistantDocumentTools::createTools();
        auto it = std::find_if(assistantTools.cbegin(), assistantTools.cend(), [](const pdf::PDFAssistantTool& tool) { return tool.name == QLatin1String("list_markups"); });
        pdf::PDFAssistantToolContext context(document.get(), QString());
        const pdf::PDFAssistantToolResult result = it->handler(context, QJsonObject());
        QVERIFY(result.text.contains(QStringLiteral("id | page")));
        QVERIFY(result.text.contains(QStringLiteral("\n%1 | 1 | ").arg(ids[0])));
        QVERIFY(result.text.contains(QStringLiteral("[0.100, 0.100, 0.300, 0.200]")) || result.text.contains(QStringLiteral("[0.09")));
    }

    // Invalid input
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 3 }, { "kind", "cloud" }, { "region", region } })).error);
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "star" }, { "region", region } })).error);
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "rectangle" } })).error);
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "line" }, { "points", points } })).error);
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "polygon" }, { "points", twoPoints } })).error);
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "text_box" }, { "region", region } })).error);
    QVERIFY(run(QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "polygon" }, { "points", QJsonArray({ 1, 2, 3 }) } })).error);
    QCOMPARE(modificationCount, inputs.size());

    // Status
    pdf::PDFAssistantToolResult result = run(QStringLiteral("set_markup_status"), QJsonObject({ { "ids", QJsonArray({ ids[0].toInt(), ids[1] }) }, { "status", "done" } }));
    QVERIFY2(!result.error, qPrintable(result.text));
    items = pdf::PDFMarkupsList::collect(document.get());
    QCOMPARE(items[0].status, pdf::PDFMarkupStatus::Done);
    QCOMPARE(items[1].status, pdf::PDFMarkupStatus::Done);
    QCOMPARE(items[2].status, pdf::PDFMarkupStatus::Open);
    QVERIFY(run(QStringLiteral("set_markup_status"), QJsonObject({ { "ids", QJsonArray({ ids[0].toInt() }) }, { "status", "finished" } })).error);

    // Removal (unknown ids remove nothing)
    QVERIFY(run(QStringLiteral("remove_markups"), QJsonObject({ { "ids", QJsonArray({ ids[0].toInt(), 99999 }) } })).error);
    QVERIFY(run(QStringLiteral("remove_markups"), QJsonObject()).error);
    result = run(QStringLiteral("remove_markups"), QJsonObject({ { "ids", QJsonArray({ ids[0].toInt(), ids[3].toInt() }) } }));
    QVERIFY2(!result.error, qPrintable(result.text));
    items = pdf::PDFMarkupsList::collect(document.get());
    QCOMPARE(int(items.size()), inputs.size() - 2);

    // Export of the takeoff
    for (const QString& suffix : { QStringLiteral("xlsx"), QStringLiteral("csv"), QStringLiteral("pdf") })
    {
        const QString path = m_directory.filePath(QStringLiteral("takeoff.%1").arg(suffix));
        result = run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", path } }));
        QVERIFY2(!result.error, qPrintable(result.text));
        QVERIFY(QFileInfo(path).size() > 100);

        QVERIFY(run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", path } })).error);
        QVERIFY(!run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", path }, { "overwrite", true } })).error);
    }

    QFile csv(m_directory.filePath(QStringLiteral("takeoff.csv")));
    QVERIFY(csv.open(QFile::ReadOnly));
    QVERIFY(csv.readAll().contains("Pole P-3"));

    // The user is asked before a file is replaced and before a file of another computer is used
    QStringList questions;
    editor.confirmOverwrite = [&questions](const QString& fileName) { questions << fileName; return false; };
    editor.confirmFileAccess = [&questions](const QString& fileName) { questions << fileName; return !pdf::PDFSysUtils::isNetworkPath(fileName); };
    tools = pdf::PDFAgentDocumentTools::createTools(editor);
    const QString csvFileName = m_directory.filePath(QStringLiteral("takeoff.csv"));
    QVERIFY(run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", csvFileName }, { "overwrite", true } })).error);
    QCOMPARE(questions, QStringList({ csvFileName, csvFileName }));
    questions.clear();
    const QString networkFileName = QStringLiteral("//server.invalid/share/takeoff.csv");
    QVERIFY(run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", networkFileName } })).error);
    QCOMPARE(questions, QStringList({ networkFileName }));

    QVERIFY(run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", QStringLiteral("takeoff.xlsx") } })).error);
    QVERIFY(run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", m_directory.filePath(QStringLiteral("takeoff.txt")) } })).error);
    QVERIFY(run(QStringLiteral("export_takeoff"), QJsonObject({ { "path", m_directory.filePath(QStringLiteral("missing/takeoff.xlsx")) } })).error);
}

QString AgentTest::getAgentProgram() const
{
#if defined(Q_OS_WIN)
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("Pdf4QtAgent.exe"));
#else
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("Pdf4QtAgent"));
#endif
}

bool AgentTest::runAgent(const QStringList& arguments, QByteArray* output, QByteArray* errorOutput, int* exitCode, const QByteArray& input)
{
    QProcess process;
    process.start(getAgentProgram(), arguments);
    if (!process.waitForStarted(10000))
    {
        return false;
    }

    if (!input.isEmpty())
    {
        process.write(input);
    }
    process.closeWriteChannel();

    // The server of the test runs in this thread, the events are processed while waiting
    QDeadlineTimer deadline(60000);
    while (process.state() != QProcess::NotRunning && !deadline.hasExpired())
    {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        process.waitForFinished(20);
    }

    if (process.state() != QProcess::NotRunning)
    {
        process.kill();
        process.waitForFinished();
        return false;
    }

    // The text output of Windows has CR LF line ends
    *output = process.readAllStandardOutput().replace("\r\n", "\n");
    *errorOutput = process.readAllStandardError().replace("\r\n", "\n");
    *exitCode = process.exitCode();
    return process.exitStatus() == QProcess::NormalExit;
}

void AgentTest::agentProgram()
{
    if (!QFileInfo::exists(getAgentProgram()))
    {
        QSKIP("Pdf4QtAgent was not built.");
    }

    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);
    QString errorMessage;
    QVERIFY2(server.start(m_serverName, &errorMessage), qPrintable(errorMessage));

    QByteArray output;
    QByteArray errorOutput;
    int exitCode = -1;

    // Arguments name=value: JSON values or texts
    QVERIFY(runAgent({ "--no-start", "call", "echo", "page=3", "region=[0.1,0.2,0.3,0.4]", "kind=cloud", "comment=Check this = now", "flag=true", "tag=007" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 0);
    const QJsonObject echoed = QJsonDocument::fromJson(output.trimmed().chopped(QByteArray(" worker").size())).object();
    QCOMPARE(echoed.value("page").toInt(), 3);
    QCOMPARE(echoed.value("region").toArray().size(), 4);
    QCOMPARE(echoed.value("kind").toString(), QStringLiteral("cloud"));
    QCOMPARE(echoed.value("comment").toString(), QStringLiteral("Check this = now"));
    QCOMPARE(echoed.value("flag").toBool(), true);
    QCOMPARE(echoed.value("tag").toString(), QStringLiteral("007"));

    // JSON object of the arguments, also from a file
    QVERIFY(runAgent({ "--no-start", "call", "echo", "--json", "{\"a\": [1, 2]}" }, &output, &errorOutput, &exitCode));
    QCOMPARE(output.trimmed(), QByteArray("{\"a\":[1,2]} worker"));
    QFile argumentsFile(m_directory.filePath("arguments.json"));
    QVERIFY(argumentsFile.open(QFile::WriteOnly));
    argumentsFile.write("{\"b\": \"x\"}");
    argumentsFile.close();
    QVERIFY(runAgent({ "--no-start", "call", "echo", "--json", "@" + argumentsFile.fileName() }, &output, &errorOutput, &exitCode));
    QCOMPARE(output.trimmed(), QByteArray("{\"b\":\"x\"} worker"));
    QVERIFY(runAgent({ "--no-start", "call", "echo", "--json", "[1]" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 2);
    QVERIFY(runAgent({ "--no-start", "call", "echo", "novalue" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 2);

    // Errors of the tools, the images in the files
    QVERIFY(runAgent({ "--no-start", "call", "failing" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 1);
    QVERIFY(errorOutput.contains("broken"));
    QVERIFY(runAgent({ "--no-start", "call", "unknown" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 2);

    const QString imageDirectory = m_directory.filePath("images");
    QVERIFY(runAgent({ "--no-start", "--images", imageDirectory, "call", "image" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 0);
    QVERIFY(output.contains("picture"));
    const QRegularExpressionMatch match = QRegularExpression(QStringLiteral("Image: (.+\\.png)")).match(QString::fromUtf8(output));
    QVERIFY(match.hasMatch());
    QCOMPARE(QImage(match.captured(1)).size(), QSize(20, 10));

    // List of the tools, status
    QVERIFY(runAgent({ "--no-start", "tools" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 0);
    QVERIFY(output.contains("echo\n  Returns the input"));
    QVERIFY(runAgent({ "--no-start", "tools", "--json" }, &output, &errorOutput, &exitCode));
    QCOMPARE(QJsonDocument::fromJson(output).object().value("tools").toArray().size(), int(host.tools.size()));
    QVERIFY(runAgent({ "--help" }, &output, &errorOutput, &exitCode));
    QVERIFY(output.contains("Pdf4QtAgent call <tool>"));

    // No editor
    server.stop();
    QVERIFY(runAgent({ "--no-start", "call", "echo" }, &output, &errorOutput, &exitCode));
    QCOMPARE(exitCode, 2);
    QVERIFY(errorOutput.contains("Agent Connection"));
}

void AgentTest::agentProgramMcp()
{
    if (!QFileInfo::exists(getAgentProgram()))
    {
        QSKIP("Pdf4QtAgent was not built.");
    }

    QByteArray output;
    QByteArray errorOutput;
    int exitCode = -1;
    const QByteArray input = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-06-18\"}}\n"
                             "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n"
                             "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"c\":2}}}\n";

    // Without the editor the client initializes and reports the error of the tool to the model
    QVERIFY(runAgent({ "--no-start", "mcp" }, &output, &errorOutput, &exitCode, input));
    QList<QByteArray> lines = output.trimmed().split('\n');
    QCOMPARE(lines.size(), 2);
    QJsonObject initializeResult = QJsonDocument::fromJson(lines[0]).object().value("result").toObject();
    QCOMPARE(initializeResult.value("protocolVersion").toString(), QStringLiteral("2025-06-18"));
    QVERIFY(initializeResult.value("instructions").toString().contains("not running"));
    QVERIFY(QJsonDocument::fromJson(lines[1]).object().value("result").toObject().value("isError").toBool());

    // The editor answers
    AgentTestHost host;
    host.tools = createTestTools();
    pdf::PDFAgentServer server(&host);
    QString errorMessage;
    QVERIFY2(server.start(m_serverName, &errorMessage), qPrintable(errorMessage));

    QVERIFY(runAgent({ "--no-start", "mcp" }, &output, &errorOutput, &exitCode, input));
    lines = output.trimmed().split('\n');
    QCOMPARE(lines.size(), 2);
    QCOMPARE(QJsonDocument::fromJson(lines[0]).object().value("result").toObject().value("serverInfo").toObject().value("name").toString(), QStringLiteral("pdf4qt-editor"));
    QCOMPARE(getText(QJsonDocument::fromJson(lines[1]).object()), QStringLiteral("{\"c\":2} worker"));
    server.stop();
}

bool AgentTest::writePlan(const QString& fileName, std::vector<QPointF>* symbolCenters)
{
    QFile file(fileName);
    if (!file.open(QFile::WriteOnly))
    {
        return false;
    }

    QPdfWriter writer(&file);
    writer.setResolution(72);
    writer.setPageSize(QPageSize(QSizeF(1224, 792), QPageSize::Point));
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));

    QPainter painter(&writer);
    painter.setRenderHint(QPainter::Antialiasing);
    symbolCenters->clear();
    for (int i = 0; i < 6; ++i)
    {
        // Asymmetric fixture symbol (2x4 troffer), painter coordinates (y down)
        const QPointF center(200 + 150 * i, i % 2 == 0 ? 300 : 500);
        symbolCenters->push_back(center);
        painter.save();
        painter.translate(center);
        painter.rotate(i == 3 ? 90.0 : 0.0);
        painter.setPen(QPen(Qt::black, 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(-15, -7.5, 30, 15));
        painter.drawLine(QPointF(-15, -7.5), QPointF(15, 7.5));
        painter.drawLine(QPointF(15, -7.5), QPointF(21, -13.5));
        painter.restore();
    }

    // A circle, which is not a fixture
    painter.setPen(QPen(Qt::black, 1.5));
    painter.drawEllipse(QPointF(600, 700), 10, 10);
    painter.end();
    return true;
}

void AgentTest::editorTools()
{
    const QString planFileName = m_directory.filePath("plan.pdf");
    std::vector<QPointF> symbolCenters;
    QVERIFY(writePlan(planFileName, &symbolCenters));

    pdfviewer::PDFEditorTabWindow window;
    window.resize(1400, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    pdfviewer::PDFAgentController* controller = window.getAgentController();
    QVERIFY(controller);
    QCOMPARE(pdfviewer::PDFAgentController::getInstance(), controller);
    QVERIFY(!controller->getServer()->isListening());
    pdf::PDFAgentServer& server = *controller->getServer();

    // Without a document only the tools of the application work
    QVERIFY(getText(callTool(server, QStringLiteral("list_open_documents"), QJsonObject())).contains("(empty tab)"));
    QVERIFY(callTool(server, QStringLiteral("get_document_info"), QJsonObject()).value("result").toObject().value("isError").toBool());
    QVERIFY(callTool(server, QStringLiteral("open_document"), QJsonObject({ { "path", m_directory.filePath("missing.pdf") } })).value("result").toObject().value("isError").toBool());

    QJsonObject response = callTool(server, QStringLiteral("open_document"), QJsonObject({ { "path", planFileName } }));
    QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
    QVERIFY(getText(response).contains("1 pages"));
    pdfviewer::PDFEditorMainWindow* editor = window.getCurrentEditor();
    QVERIFY(editor->getProgramController()->getDocument());
    QVERIFY(getText(callTool(server, QStringLiteral("list_open_documents"), QJsonObject())).contains("plan.pdf | 1 | no | current"));

    // The tools of the assistant, of the editor and of the plugins
    const QJsonArray tools = call(server, QJsonObject({ { "jsonrpc", "2.0" }, { "id", 1 }, { "method", "tools/list" } })).value("result").toObject().value("tools").toArray();
    QStringList toolNames;
    for (const QJsonValue& value : tools)
    {
        toolNames << value.toObject().value("name").toString();
    }
    for (const char* name : { "list_open_documents", "open_document", "get_document_info", "view_page", "list_markups", "get_takeoff_summary", "show_on_page",
                              "save_document", "add_markup", "remove_markups", "set_markup_status", "export_takeoff" })
    {
        QVERIFY2(toolNames.contains(QLatin1String(name)), name);
    }
    QCOMPARE(toolNames.removeDuplicates(), 0);
    QVERIFY(getText(callTool(server, QStringLiteral("get_document_info"), QJsonObject())).contains("plan.pdf"));

    // Markup in the document of the editor, undone by the undo of the editor
    response = callTool(server, QStringLiteral("add_markup"), QJsonObject({ { "page", 1 }, { "kind", "cloud" }, { "region", QJsonArray({ 0.1, 0.1, 0.2, 0.2 }) }, { "comment", "Agent" } }));
    QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
    QCOMPARE(pdf::PDFMarkupsList::collect(editor->getProgramController()->getDocument()).size(), size_t(1));
    QVERIFY(getText(callTool(server, QStringLiteral("list_open_documents"), QJsonObject())).contains("plan.pdf | 1 | yes | current"));
    QVERIFY(getText(callTool(server, QStringLiteral("list_markups"), QJsonObject())).contains("Agent"));

    const bool hasPlugins = toolNames.contains(QStringLiteral("count_similar_fixtures"));
    if (hasPlugins)
    {
        QVERIFY(toolNames.contains(QStringLiteral("add_count_markers")));
        QVERIFY(toolNames.contains(QStringLiteral("remove_count_markers")));
        QVERIFY(toolNames.contains(QStringLiteral("get_fixture_counts")));
        QVERIFY(toolNames.contains(QStringLiteral("add_measurement")));
        QVERIFY(toolNames.contains(QStringLiteral("get_sheet_scale")));
        QVERIFY(toolNames.contains(QStringLiteral("set_sheet_scale")));

        // Find Similar from the first symbol counts all six symbols (one rotated)
        const QPointF sample = symbolCenters.front();
        const QJsonArray sampleRegion({ (sample.x() - 24) / 1224.0, (sample.y() - 18) / 792.0, (sample.x() + 24) / 1224.0, (sample.y() + 18) / 792.0 });
        response = callTool(server, QStringLiteral("count_similar_fixtures"), QJsonObject({ { "type", "A1" }, { "description", "2x4 troffer" }, { "page", 1 }, { "sample_region", sampleRegion } }));
        QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
        QVERIFY2(getText(response).contains("A1 is counted 6 time(s) on page 1"), qPrintable(getText(response)));

        // Counted fixtures are not counted again, new points are
        const QJsonArray countedPoint({ symbolCenters[1].x() / 1224.0, symbolCenters[1].y() / 792.0 });
        response = callTool(server, QStringLiteral("add_count_markers"), QJsonObject({ { "type", "a1" }, { "page", 1 }, { "points", QJsonArray({ countedPoint, QJsonArray({ 0.49, 0.88 }), QJsonArray({ 0.491, 0.881 }) }) } }));
        QVERIFY2(getText(response).contains("1 marker(s) of A1 added"), qPrintable(getText(response)));
        QVERIFY(getText(callTool(server, QStringLiteral("get_fixture_counts"), QJsonObject())).contains("7"));

        // Another type, removal of a type
        // A list of one point is built by append, QJsonArray({ QJsonArray(...) }) is a copy of the inner array for MSVC
        QJsonArray onePoint;
        onePoint.append(QJsonArray({ 0.05, 0.05 }));
        response = callTool(server, QStringLiteral("add_count_markers"), QJsonObject({ { "type", "B" }, { "page", 1 }, { "points", onePoint } }));
        QVERIFY2(getText(response).contains("1 marker(s) of B added"), qPrintable(getText(response)));
        response = callTool(server, QStringLiteral("remove_count_markers"), QJsonObject({ { "type", "A1" } }));
        QVERIFY2(getText(response).contains("7 count marker(s) removed"), qPrintable(getText(response)));
        QVERIFY(callTool(server, QStringLiteral("remove_count_markers"), QJsonObject()).value("result").toObject().value("isError").toBool());
        response = callTool(server, QStringLiteral("remove_count_markers"), QJsonObject({ { "page", 1 }, { "region", QJsonArray({ 0.0, 0.0, 0.1, 0.1 }) } }));
        QVERIFY2(getText(response).contains("1 count marker(s) removed"), qPrintable(getText(response)));

        // Scale of the sheet for the measurements placed by the application (tool chest)
        auto hasMeasure = [editor]()
        {
            const std::vector<pdf::PDFPlugin*> plugins = editor->getProgramController()->getPlugins();
            return std::any_of(plugins.cbegin(), plugins.cend(), [](const pdf::PDFPlugin* plugin) { return !plugin->getMeasureAt(0, QPointF(100, 100)).isNull(); });
        };
        QVERIFY(!hasMeasure());

        // Scale of the sheet and a measurement in it (17 in wide sheet, 1 in = 20 ft)
        QVERIFY(getText(callTool(server, QStringLiteral("get_sheet_scale"), QJsonObject({ { "page", 1 } }))).contains("not calibrated"));
        response = callTool(server, QStringLiteral("set_sheet_scale"), QJsonObject({ { "page", 1 }, { "paper_value", 1 }, { "paper_unit", "in" }, { "real_value", 20 }, { "real_unit", "ft" } }));
        QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
        QVERIFY(getText(callTool(server, QStringLiteral("get_sheet_scale"), QJsonObject({ { "page", 1 } }))).contains("this sheet"));
        QVERIFY(hasMeasure());
        QVERIFY(callTool(server, QStringLiteral("set_sheet_scale"), QJsonObject({ { "page", 1 }, { "paper_value", 1 }, { "paper_unit", "inch" }, { "real_value", 20 }, { "real_unit", "ft" } })).value("result").toObject().value("isError").toBool());

        response = callTool(server, QStringLiteral("add_measurement"), QJsonObject({ { "page", 1 }, { "kind", "length" }, { "points", QJsonArray({ QJsonArray({ 0.1, 0.5 }), QJsonArray({ 0.6, 0.5 }) }) }, { "subject", "Trench" } }));
        QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
        QVERIFY2(getText(response).contains("170") || getText(response).contains("51.8"), qPrintable(getText(response)));
        QVERIFY(!getText(response).contains("not calibrated"));
        QVERIFY(getText(callTool(server, QStringLiteral("get_takeoff_summary"), QJsonObject())).contains("Trench"));

        response = callTool(server, QStringLiteral("add_measurement"), QJsonObject({ { "page", 1 }, { "kind", "area" }, { "points", QJsonArray({ QJsonArray({ 0.1, 0.1 }), QJsonArray({ 0.2, 0.1 }), QJsonArray({ 0.2, 0.2 }) }) } }));
        QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
        QJsonArray singlePoint;
        singlePoint.append(QJsonArray({ 0.1, 0.5 }));
        QVERIFY(callTool(server, QStringLiteral("add_measurement"), QJsonObject({ { "page", 1 }, { "kind", "length" }, { "points", singlePoint } })).value("result").toObject().value("isError").toBool());
    }
    else
    {
        qWarning() << "The plugins were not loaded, their tools are not tested.";
    }

    // Saved into a new file, the original is not overwritten without the request
    const QString savedFileName = m_directory.filePath("plan-takeoff.pdf");
    QVERIFY(callTool(server, QStringLiteral("save_document"), QJsonObject({ { "path", m_directory.filePath("plan-takeoff.txt") } })).value("result").toObject().value("isError").toBool());
    response = callTool(server, QStringLiteral("save_document"), QJsonObject({ { "path", savedFileName } }));
    QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
    QVERIFY(QFileInfo::exists(savedFileName));
    QVERIFY(callTool(server, QStringLiteral("save_document"), QJsonObject({ { "path", planFileName } })).value("result").toObject().value("isError").toBool());
    QVERIFY(!callTool(server, QStringLiteral("save_document"), QJsonObject()).value("result").toObject().value("isError").toBool());

    // Another existing file is replaced only when the user allows it
    int questionCount = 0;
    bool answer = false;
    controller->setConfirmationHandler([&](const QString&) { ++questionCount; return answer; });
    auto getFileHash = [](const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QFile::ReadOnly) ? QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256) : QByteArray();
    };
    const QByteArray planHash = getFileHash(planFileName);
    const QJsonObject overwrite({ { "path", planFileName }, { "overwrite", true } });
    QVERIFY(callTool(server, QStringLiteral("save_document"), overwrite).value("result").toObject().value("isError").toBool());
    QCOMPARE(questionCount, 1);
    QCOMPARE(getFileHash(planFileName), planHash);
    answer = true;
    response = callTool(server, QStringLiteral("save_document"), overwrite);
    QVERIFY2(!response.value("result").toObject().value("isError").toBool(), qPrintable(getText(response)));
    QVERIFY(getText(response).contains("plan.pdf"));
    QCOMPARE(questionCount, 2);
    QVERIFY(getFileHash(planFileName) != planHash);

    // A server is confirmed once, files on this computer are not asked
    answer = false;
    QVERIFY(controller->confirmFileAccess(planFileName));
    QCOMPARE(questionCount, 2);
    QVERIFY(!controller->confirmFileAccess("//server.invalid/share/a.pdf"));
    QVERIFY(callTool(server, QStringLiteral("open_document"), QJsonObject({ { "path", "\\\\server.invalid\\share\\a.pdf" } })).value("result").toObject().value("isError").toBool());
    QCOMPARE(questionCount, 4);
    answer = true;
    QVERIFY(controller->confirmFileAccess("//server.invalid/share/a.pdf"));
    answer = false;
    QVERIFY(controller->confirmFileAccess("//SERVER.invalid/other/b.pdf"));
    QVERIFY(!controller->confirmFileAccess("//other.invalid/share/b.pdf"));

    pdf::PDFDocumentReader reader(nullptr, nullptr, false, false);
    const pdf::PDFDocument savedDocument = reader.readFromFile(savedFileName);
    QCOMPARE(reader.getReadingResult(), pdf::PDFDocumentReader::Result::OK);
    QVERIFY(!pdf::PDFMarkupsList::collect(&savedDocument).empty());

    for (int i = 0; i < window.getEditorCount(); ++i)
    {
        window.getEditor(i)->getProgramController()->closeDocument();
    }
    window.close();
}

void AgentTest::dialog()
{
    pdfviewer::PDFEditorTabWindow window;
    pdfviewer::PDFAgentController* controller = window.getAgentController();

    // Instructions for the agents
    const QString programPath = pdfviewer::PDFAgentController::getAgentProgramPath();
    QVERIFY(programPath.contains("Pdf4QtAgent"));
    const QString commands = pdfviewer::PDFAgentConnectionDialog::getCommandInstructions(programPath);
    QVERIFY(commands.contains(programPath) && commands.contains(" call "));
    const QJsonObject mcp = QJsonDocument::fromJson(pdfviewer::PDFAgentConnectionDialog::getMcpConfiguration(programPath).toUtf8()).object();
    QCOMPARE(mcp.value("mcpServers").toObject().value("pdf4qt").toObject().value("args").toArray().first().toString(), QStringLiteral("mcp"));
    QVERIFY(pdfviewer::PDFAgentConnectionDialog::getTunnelInstructions(8765, "secret-token-123456").contains("localhost:8765"));
    QVERIFY(pdfviewer::PDFAgentConnectionDialog::getTunnelInstructions(8765, "secret-token-123456").contains("Bearer secret-token-123456"));

    // Turned on by the dialog, the settings are remembered
    {
        pdfviewer::PDFAgentConnectionDialog dialog(controller, &window);
        QCheckBox* enabledCheckBox = dialog.findChild<QCheckBox*>("enabledCheckBox");
        QCheckBox* httpCheckBox = dialog.findChild<QCheckBox*>("httpCheckBox");
        QVERIFY(enabledCheckBox && httpCheckBox);
        QVERIFY(!enabledCheckBox->isChecked());
        enabledCheckBox->setChecked(true);
        httpCheckBox->setChecked(true);
        QVERIFY(dialog.findChild<QPlainTextEdit*>("tunnelEdit")->toPlainText().contains("Bearer"));

        // A port which is free now (a fixed one can be used or reserved by the system)
        QTcpServer portServer;
        QVERIFY(portServer.listen(QHostAddress::LocalHost, 0));
        const int port = portServer.serverPort();
        portServer.close();
        dialog.findChild<QSpinBox*>("portSpinBox")->setValue(port);

        // A warning of the dialog would wait for the user, it fails the test instead
        QString warningText;
        QTimer warningTimer;
        connect(&warningTimer, &QTimer::timeout, &dialog, [&warningText]()
        {
            if (QMessageBox* messageBox = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            {
                warningText = messageBox->text();
                messageBox->close();
            }
        });
        warningTimer.start(100);
        dialog.accept();
        QVERIFY2(warningText.isEmpty(), qPrintable(warningText));
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
    }
    QVERIFY(controller->getServer()->isListening());
    QVERIFY(controller->getHttpServer()->isListening());
    QVERIFY(controller->getStatusText().contains("waiting for an agent"));

    const pdfviewer::PDFAgentConnectionSettings settings = pdfviewer::PDFAgentConnectionSettings::load();
    QVERIFY(settings.enabled && settings.httpEnabled);
    QCOMPARE(settings.httpToken, controller->getSettings().httpToken);
    QVERIFY(settings.httpToken.size() >= 16);

    QString errorMessage;
    pdfviewer::PDFAgentConnectionSettings offSettings = settings;
    offSettings.enabled = false;
    offSettings.httpEnabled = false;
    QVERIFY(controller->applySettings(offSettings, &errorMessage));
    QVERIFY(!controller->getServer()->isListening());
    QVERIFY(!controller->getHttpServer()->isListening());
    QVERIFY(!pdfviewer::PDFAgentConnectionSettings::load().enabled);
}

QTEST_MAIN(AgentTest)

#include "tst_agenttest.moc"
