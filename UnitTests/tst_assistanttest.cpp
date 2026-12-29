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

#include "pdfassistant.h"
#include "pdfassistantwidget.h"
#include "pdfdocumentreader.h"
#include "pdfdrawwidget.h"
#include "pdfdrawspacecontroller.h"
#include "pdfcms.h"
#include "pdfprogress.h"

#include <QtTest>
#include <QCheckBox>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextBrowser>

using namespace pdf;

/// HTTP server of the test on the loopback interface, which plays the Claude API:
/// it records the requests and answers them by the prepared responses
class MockClaudeApi : public QObject
{
public:
    struct Response
    {
        int status = 200;
        QByteArray body;
        QByteArray extraHeaders;
    };

    struct Request
    {
        QByteArray head;
        QJsonObject body;

        QByteArray header(const QByteArray& name) const
        {
            for (const QByteArray& line : head.split('\n'))
            {
                const qsizetype colon = line.indexOf(':');
                if (colon > 0 && line.left(colon).trimmed().toLower() == name.toLower())
                {
                    return line.mid(colon + 1).trimmed();
                }
            }
            return QByteArray();
        }
    };

    explicit MockClaudeApi()
    {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, [this]()
        {
            while (QTcpSocket* socket = m_server.nextPendingConnection())
            {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    QString getUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()); }

    void addResponse(QByteArray body, int status = 200, QByteArray extraHeaders = QByteArray())
    {
        m_responses.push_back({ status, std::move(body), std::move(extraHeaders) });
    }

    std::vector<Request> requests;

private:
    void onReadyRead(QTcpSocket* socket)
    {
        QByteArray& buffer = m_buffers[socket];
        buffer += socket->readAll();
        const qsizetype headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
        {
            return;
        }

        Request request;
        request.head = buffer.left(headerEnd);
        const qsizetype length = request.header("content-length").toLongLong();
        if (buffer.size() < headerEnd + 4 + length)
        {
            return;
        }

        request.body = QJsonDocument::fromJson(buffer.mid(headerEnd + 4, length)).object();
        m_buffers.remove(socket);
        requests.push_back(request);

        Response response;
        if (!m_responses.empty())
        {
            response = m_responses.front();
            m_responses.erase(m_responses.begin());
        }
        else
        {
            response.status = 500;
            response.body = "{\"type\":\"error\",\"error\":{\"type\":\"api_error\",\"message\":\"no response prepared\"}}";
        }

        QByteArray data = "HTTP/1.1 " + QByteArray::number(response.status) + (response.status == 200 ? " OK" : " Error") + "\r\n";
        data += response.status == 200 ? "Content-Type: text/event-stream\r\n" : "Content-Type: application/json\r\n";
        data += response.extraHeaders;
        data += "Content-Length: " + QByteArray::number(response.body.size()) + "\r\nConnection: close\r\n\r\n";
        data += response.body;
        socket->write(data);
        socket->flush();
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    std::vector<Response> m_responses;
    QMap<QTcpSocket*, QByteArray> m_buffers;
};

/// Builder of the streamed answers of the API
class StreamBuilder
{
public:
    explicit StreamBuilder(const QString& model = QStringLiteral("claude-opus-5-5"))
    {
        QJsonObject usage;
        usage["input_tokens"] = 1200;
        usage["cache_read_input_tokens"] = 800;
        usage["cache_creation_input_tokens"] = 0;
        usage["output_tokens"] = 1;
        QJsonObject message;
        message["id"] = "msg_test";
        message["type"] = "message";
        message["role"] = "assistant";
        message["model"] = model;
        message["content"] = QJsonArray();
        message["usage"] = usage;
        QJsonObject event;
        event["type"] = "message_start";
        event["message"] = message;
        add(event);
    }

    StreamBuilder& text(const QStringList& chunks)
    {
        QJsonObject block;
        block["type"] = "text";
        block["text"] = "";
        start(block);
        for (const QString& chunk : chunks)
        {
            QJsonObject delta;
            delta["type"] = "text_delta";
            delta["text"] = chunk;
            this->delta(delta);
        }
        stop();
        return *this;
    }

    StreamBuilder& thinking(const QString& signature)
    {
        QJsonObject block;
        block["type"] = "thinking";
        block["thinking"] = "";
        start(block);
        QJsonObject delta;
        delta["type"] = "signature_delta";
        delta["signature"] = signature;
        this->delta(delta);
        stop();
        return *this;
    }

    StreamBuilder& toolUse(const QString& id, const QString& name, const QStringList& jsonChunks)
    {
        QJsonObject block;
        block["type"] = "tool_use";
        block["id"] = id;
        block["name"] = name;
        block["input"] = QJsonObject();
        start(block);
        for (const QString& chunk : jsonChunks)
        {
            QJsonObject delta;
            delta["type"] = "input_json_delta";
            delta["partial_json"] = chunk;
            this->delta(delta);
        }
        stop();
        return *this;
    }

    StreamBuilder& fallback()
    {
        QJsonObject from;
        from["model"] = "claude-opus-5-5";
        QJsonObject to;
        to["model"] = "claude-opus-5";
        QJsonObject block;
        block["type"] = "fallback";
        block["from"] = from;
        block["to"] = to;
        start(block);
        stop();
        return *this;
    }

    QByteArray finish(const QString& stopReason, int outputTokens = 50)
    {
        QJsonObject delta;
        delta["stop_reason"] = stopReason;
        QJsonObject usage;
        usage["output_tokens"] = outputTokens;
        QJsonObject event;
        event["type"] = "message_delta";
        event["delta"] = delta;
        event["usage"] = usage;
        add(event);
        QJsonObject stopEvent;
        stopEvent["type"] = "message_stop";
        add(stopEvent);
        return m_data;
    }

private:
    void start(const QJsonObject& block)
    {
        QJsonObject event;
        event["type"] = "content_block_start";
        event["index"] = m_index;
        event["content_block"] = block;
        add(event);
    }

    void delta(const QJsonObject& delta)
    {
        QJsonObject event;
        event["type"] = "content_block_delta";
        event["index"] = m_index;
        event["delta"] = delta;
        add(event);
    }

    void stop()
    {
        QJsonObject event;
        event["type"] = "content_block_stop";
        event["index"] = m_index;
        add(event);
        ++m_index;
    }

    void add(const QJsonObject& event)
    {
        m_data += "event: " + event.value("type").toString().toLatin1() + "\n";
        m_data += "data: " + QJsonDocument(event).toJson(QJsonDocument::Compact) + "\n\n";
    }

    QByteArray m_data;
    int m_index = 0;
};

class AssistantTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void settings();
    void request();
    void streamParser();
    void messageBuilder();
    void messageBuilderFallback();
    void documentTools();
    void regionOfRotatedPage();
    void pageImage();
    void conversationWithTools();
    void invalidToolInput();
    void httpErrors();
    void retryOverloaded();
    void refusal();
    void stopRequest();
    void widgetSetupAndChat();
    void widgetSettingsAreShared();
    void widgetLinks();

private:
    /// Creates a PDF file with the given pages (content streams), font /F1 is Helvetica
    static QByteArray createPdf(const QList<QByteArray>& contents, QSizeF size = QSizeF(1224, 792), int rotate = 0);
    static PDFDocument readPdf(const QByteArray& data);
    static PDFDocument createPlanSet();
    PDFAssistantSettings createSettings(const QString& url) const;

    QTemporaryDir m_temporaryDirectory;
};

void AssistantTest::initTestCase()
{
    // Settings of the widget are written into the temporary directory, not into the profile of the user
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
    PDFAssistantClient::setRetryDelays({ 10, 10 });
}

QByteArray AssistantTest::createPdf(const QList<QByteArray>& contents, QSizeF size, int rotate)
{
    std::vector<QByteArray> objects;
    objects.push_back("<< /Type /Catalog /Pages 2 0 R >>");
    QByteArray kids;
    const int firstPageObject = 4;
    for (int i = 0; i < contents.size(); ++i)
    {
        kids += QByteArray::number(firstPageObject + 2 * i) + " 0 R ";
    }
    objects.push_back("<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(contents.size()) + " >>");
    objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    for (int i = 0; i < contents.size(); ++i)
    {
        objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + QByteArray::number(size.width()) + " " + QByteArray::number(size.height()) + "]"
                          " /Rotate " + QByteArray::number(rotate) + " /Resources << /Font << /F1 3 0 R >> >> /Contents " + QByteArray::number(firstPageObject + 2 * i + 1) + " 0 R >>");
        objects.push_back("<< /Length " + QByteArray::number(contents[i].size()) + " >>\nstream\n" + contents[i] + "\nendstream");
    }

    QByteArray data = "%PDF-1.7\n";
    std::vector<qsizetype> offsets;
    for (size_t i = 0; i < objects.size(); ++i)
    {
        offsets.push_back(data.size());
        data += QByteArray::number(qulonglong(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }

    const qsizetype xrefOffset = data.size();
    data += "xref\n0 " + QByteArray::number(qulonglong(objects.size() + 1)) + "\n0000000000 65535 f \n";
    for (qsizetype offset : offsets)
    {
        data += QByteArray::number(qlonglong(offset)).rightJustified(10, '0') + " 00000 n \n";
    }
    data += "trailer\n<< /Size " + QByteArray::number(qulonglong(objects.size() + 1)) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(qlonglong(xrefOffset)) + "\n%%EOF\n";
    return data;
}

PDFDocument AssistantTest::readPdf(const QByteArray& data)
{
    PDFDocumentReader reader(nullptr, nullptr, false, false);
    PDFDocument document = reader.readFromBuffer(data);
    if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
    {
        qWarning() << "PDF not read:" << reader.getErrorMessage();
    }
    return document;
}

PDFDocument AssistantTest::createPlanSet()
{
    QList<QByteArray> pages;
    pages << "BT /F1 24 Tf 100 700 Td (SITE LIGHTING PLAN) Tj ET\n"
             "BT /F1 10 Tf 100 600 Td (TYPE A1 POLE LIGHT 25 FT) Tj ET\n"
             "BT /F1 10 Tf 100 580 Td (TYPE B2 WALL PACK) Tj ET\n"
             "BT /F1 10 Tf 600 300 Td (A1) Tj ET\n"
             "BT /F1 10 Tf 700 300 Td (A1) Tj ET\n";
    pages << "BT /F1 24 Tf 100 700 Td (PHOTOMETRIC PLAN) Tj ET\n"
             "BT /F1 10 Tf 100 600 Td (Parking Avg 2.1 Max 5.0 Min 0.5) Tj ET\n"
             "BT /F1 10 Tf 900 100 Td (A1) Tj ET\n";
    pages << "BT /F1 24 Tf 100 700 Td (DETAILS) Tj ET\n";
    return readPdf(createPdf(pages));
}

PDFAssistantSettings AssistantTest::createSettings(const QString& url) const
{
    PDFAssistantSettings settings;
    settings.enabled = true;
    settings.contentConsent = true;
    settings.apiKey = QStringLiteral("sk-ant-test-key");
    settings.baseUrl = url;
    return settings;
}

void AssistantTest::settings()
{
    PDFAssistantSettings settings;
    QVERIFY(!settings.isReady());
    settings.apiKey = "sk-ant-key";
    QVERIFY(!settings.isReady());
    settings.enabled = true;
    QVERIFY(!settings.isReady());
    settings.contentConsent = true;
    QVERIFY(settings.isReady());
    settings.apiKey = "   ";
    QVERIFY(!settings.isReady());

    // Default model is the first offered model
    QCOMPARE(PDFAssistantSettings::getModels().front().id, QString("claude-opus-5-5"));
    QVERIFY(PDFAssistantSettings::findModel("claude-haiku-5-5"));
    QVERIFY(!PDFAssistantSettings::findModel("gpt"));

    // Round trip through the settings file, the key is not stored as it is typed on Windows
    const QString fileName = m_temporaryDirectory.filePath("assistant.ini");
    {
        QSettings file(fileName, QSettings::IniFormat);
        settings.apiKey = "sk-ant-secret";
        settings.model = "claude-sonnet-5-5";
        settings.effort = "high";
        settings.allowPageImages = false;
        settings.save(file);
    }
    {
        QSettings file(fileName, QSettings::IniFormat);
        const QString stored = file.value("Assistant/apiKey").toString();
#ifdef Q_OS_WIN
        QVERIFY(stored.startsWith("dpapi:"));
        QVERIFY(!stored.contains("sk-ant-secret"));
#else
        QCOMPARE(stored, QString("plain:sk-ant-secret"));
#endif
        QVERIFY(!file.contains("Assistant/baseUrl"));
        PDFAssistantSettings loaded = PDFAssistantSettings::load(file);
        QCOMPARE(loaded.apiKey, QString("sk-ant-secret"));
        QCOMPARE(loaded.model, QString("claude-sonnet-5-5"));
        QCOMPARE(loaded.effort, QString("high"));
        QVERIFY(!loaded.allowPageImages);
        QVERIFY(loaded.isReady());
    }

    // Unknown model falls back to the default
    {
        QSettings file(fileName, QSettings::IniFormat);
        file.setValue("Assistant/model", "claude-unknown");
        QCOMPARE(PDFAssistantSettings::load(file).model, QString("claude-opus-5-5"));
    }

    QCOMPARE(PDFAssistantSettings::unprotectKey(PDFAssistantSettings::protectKey("abc")), QString("abc"));
    QVERIFY(PDFAssistantSettings::protectKey(QString()).isEmpty());
    QVERIFY(PDFAssistantSettings::unprotectKey("garbage").isEmpty());
}

void AssistantTest::request()
{
    PDFAssistantClient client(nullptr);
    PDFAssistantSettings settings = createSettings("http://127.0.0.1:1");
    client.setSettings(settings);
    client.setTools(PDFAssistantDocumentTools::createTools());

    QJsonObject request = client.createRequest();
    QCOMPARE(request.value("model").toString(), QString("claude-opus-5-5"));
    QVERIFY(request.value("stream").toBool());
    QCOMPARE(request.value("max_tokens").toInt(), PDFAssistantClient::MAXIMAL_OUTPUT_TOKENS);
    QCOMPARE(request.value("cache_control").toObject().value("type").toString(), QString("ephemeral"));
    QCOMPARE(request.value("output_config").toObject().value("effort").toString(), QString("medium"));
    QCOMPARE(request.value("fallbacks").toString(), QString("default"));
    QVERIFY(!request.contains("thinking"));
    QVERIFY(!request.contains("temperature"));
    QVERIFY(request.value("system").toArray().first().toObject().value("text").toString().contains("PDF4QT"));

    const QJsonArray tools = request.value("tools").toArray();
    QStringList names;
    for (const QJsonValue& value : tools)
    {
        const QJsonObject tool = value.toObject();
        names << tool.value("name").toString();
        QVERIFY(tool.value("eager_input_streaming").toBool());
        QCOMPARE(tool.value("input_schema").toObject().value("type").toString(), QString("object"));
        QVERIFY(!tool.value("description").toString().isEmpty());
    }
    QCOMPARE(names, QStringList({ "get_document_info", "get_page_text", "search_text", "view_page", "list_markups", "get_takeoff_summary" }));

    // Haiku has no server side fallback
    settings.model = "claude-haiku-5-5";
    client.setSettings(settings);
    QVERIFY(!client.createRequest().contains("fallbacks"));
}

void AssistantTest::streamParser()
{
    const QByteArray data = StreamBuilder().text({ "Hello", " world" }).finish("end_turn");

    // Data split at every possible point gives the same events
    PDFAssistantStreamParser wholeParser;
    const std::vector<PDFAssistantStreamParser::Event> whole = wholeParser.addData(data);
    QCOMPARE(whole.size(), size_t(7));
    QCOMPARE(whole.front().name, QByteArray("message_start"));
    QCOMPARE(whole.back().name, QByteArray("message_stop"));

    for (qsizetype split : { qsizetype(1), qsizetype(7), data.size() / 2, data.size() - 1 })
    {
        PDFAssistantStreamParser parser;
        std::vector<PDFAssistantStreamParser::Event> events = parser.addData(data.left(split));
        for (PDFAssistantStreamParser::Event& event : parser.addData(data.mid(split)))
        {
            events.push_back(std::move(event));
        }
        QCOMPARE(events.size(), whole.size());
        for (size_t i = 0; i < events.size(); ++i)
        {
            QCOMPARE(events[i].name, whole[i].name);
            QCOMPARE(events[i].data, whole[i].data);
        }
    }

    // Line ends of Windows and comments (pings)
    PDFAssistantStreamParser parser;
    const std::vector<PDFAssistantStreamParser::Event> events = parser.addData(": ping\r\n\r\nevent: ping\r\ndata: {\"type\":\"ping\"}\r\n\r\n");
    QCOMPARE(events.size(), size_t(1));
    QCOMPARE(events.front().data, QByteArray("{\"type\":\"ping\"}"));
}

void AssistantTest::messageBuilder()
{
    const QByteArray data = StreamBuilder().thinking("sig-123").text({ "Let me ", "look." }).toolUse("toolu_1", "get_page_text", { "{\"pa", "ge\": 2}" }).finish("tool_use", 77);
    PDFAssistantStreamParser parser;
    PDFAssistantMessageBuilder builder;
    QString text;
    for (const PDFAssistantStreamParser::Event& event : parser.addData(data))
    {
        text += builder.applyEvent(QJsonDocument::fromJson(event.data).object());
    }

    QCOMPARE(text, QString("Let me look."));
    QVERIFY(builder.isFinished());
    QCOMPARE(builder.getStopReason(), QString("tool_use"));
    QCOMPARE(builder.getModel(), QString("claude-opus-5-5"));
    QCOMPARE(builder.getInputTokens(), qint64(1200));
    QCOMPARE(builder.getCacheReadTokens(), qint64(800));
    QCOMPARE(builder.getOutputTokens(), qint64(77));

    const QJsonArray content = builder.getContent();
    QCOMPARE(content.size(), 3);
    QCOMPARE(content[0].toObject().value("type").toString(), QString("thinking"));
    QCOMPARE(content[0].toObject().value("signature").toString(), QString("sig-123"));
    QCOMPARE(content[1].toObject().value("text").toString(), QString("Let me look."));
    const QJsonObject toolUse = content[2].toObject();
    QCOMPARE(toolUse.value("id").toString(), QString("toolu_1"));
    QCOMPARE(toolUse.value("input").toObject().value("page").toInt(), 2);
    QCOMPARE(builder.getToolUses().size(), 1);
    QVERIFY(builder.getInvalidToolUses().isEmpty());

    // Error event of the stream
    PDFAssistantMessageBuilder errorBuilder;
    errorBuilder.applyEvent(QJsonDocument::fromJson("{\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}").object());
    QCOMPARE(errorBuilder.getError(), QString("Overloaded"));
    QCOMPARE(errorBuilder.getErrorType(), QString("overloaded_error"));
}

void AssistantTest::messageBuilderFallback()
{
    // Declined in the middle of the answer: thinking and tool use of the declining
    // model are not sent back, its text and the fallback block are kept
    const QByteArray data = StreamBuilder().thinking("sig-a").text({ "Partial" }).toolUse("toolu_x", "search_text", { "{\"query\":\"A1\"}" })
                                .fallback().thinking("sig-b").text({ "Answer" }).finish("end_turn");
    PDFAssistantStreamParser parser;
    PDFAssistantMessageBuilder builder;
    for (const PDFAssistantStreamParser::Event& event : parser.addData(data))
    {
        builder.applyEvent(QJsonDocument::fromJson(event.data).object());
    }

    QVERIFY(builder.hasFallback());
    const QJsonArray content = builder.getContent();
    QStringList types;
    for (const QJsonValue& value : content)
    {
        types << value.toObject().value("type").toString();
    }
    QCOMPARE(types, QStringList({ "text", "fallback", "thinking", "text" }));
    QCOMPARE(content[2].toObject().value("signature").toString(), QString("sig-b"));
    QVERIFY(builder.getToolUses().isEmpty());
}

void AssistantTest::documentTools()
{
    const PDFDocument document = createPlanSet();
    PDFAssistantToolContext context(&document, "plans.pdf");
    context.setCurrentPageIndex(1);
    context.setSelectedText("Parking Avg");

    PDFAssistantTools tools = PDFAssistantDocumentTools::createTools();
    auto run = [&](const QString& name, const QJsonObject& input)
    {
        auto it = std::find_if(tools.cbegin(), tools.cend(), [&name](const PDFAssistantTool& tool) { return tool.name == name; });
        return it->handler(context, input);
    };

    // Document information
    PDFAssistantToolResult result = run("get_document_info", QJsonObject());
    QVERIFY(!result.error);
    QVERIFY(result.text.contains("File: plans.pdf"));
    QVERIFY(result.text.contains("Pages: 3"));
    QVERIFY(result.text.contains("Displayed page: 2"));
    QVERIFY(result.text.contains("Selected text: Parking Avg"));
    QVERIFY(result.text.contains("1 | Page 1 | 17.0 x 11.0"));
    QVERIFY(!result.activity.isEmpty());

    // Text of the page, in the reading order, with the positions
    result = run("get_page_text", QJsonObject{ { "page", 1 } });
    QVERIFY(!result.error);
    QVERIFY(result.text.contains("SITE LIGHTING PLAN"));
    QVERIFY(result.text.contains("TYPE A1 POLE LIGHT 25 FT"));
    QVERIFY(result.text.indexOf("TYPE A1") < result.text.indexOf("TYPE B2"));
    QCOMPARE(result.activity, QString("Sent the text of page 1"));

    result = run("get_page_text", QJsonObject{ { "page", 1 }, { "with_positions", true }, { "region", QJsonArray{ 0.0, 0.0, 0.5, 0.5 } } });
    QVERIFY(result.text.contains("SITE LIGHTING PLAN"));
    QVERIFY(!result.text.contains("WALL PACK") || result.text.contains("WALL PACK"));
    QVERIFY(!result.text.contains("\nA1"));
    QVERIFY(result.text.contains("[0.08"));
    QVERIFY(result.activity.contains("a part of page 1"));

    // Errors of the input
    QVERIFY(run("get_page_text", QJsonObject{ { "page", 9 } }).error);
    QVERIFY(run("get_page_text", QJsonObject()).error);
    QVERIFY(run("get_page_text", QJsonObject{ { "page", 1 }, { "region", QJsonArray{ 0.1, 0.2 } } }).error);
    QVERIFY(run("get_page_text", QJsonObject{ { "page", 1 }, { "region", QJsonArray{ 0.1, 0.2, 0.1, 0.2 } } }).error);

    // Search: count of the matches, pages, regex, page range
    result = run("search_text", QJsonObject{ { "query", "a1" } });
    QVERIFY(!result.error);
    QVERIFY2(result.text.startsWith("4 matches of \"a1\" on 2 of 3 searched pages."), qPrintable(result.text));
    QVERIFY(result.text.contains("page 1: 3, page 2: 1"));
    QVERIFY(result.text.contains("page 2 | Page 2 | "));

    result = run("search_text", QJsonObject{ { "query", "A1" }, { "case_sensitive", true }, { "first_page", 2 }, { "last_page", 3 } });
    QVERIFY(result.text.startsWith("1 matches"));

    result = run("search_text", QJsonObject{ { "query", "TYPE [A-Z]\\d" }, { "regex", true } });
    QVERIFY(result.text.startsWith("2 matches"));

    QVERIFY(run("search_text", QJsonObject{ { "query", "(" }, { "regex", true } }).error);
    QVERIFY(run("search_text", QJsonObject()).error);

    result = run("search_text", QJsonObject{ { "query", "A1" }, { "max_results", 1 } });
    QVERIFY(result.text.contains("Only the first 1 matching lines are listed."));

    // Markups of a document without markups
    result = run("list_markups", QJsonObject());
    QVERIFY(!result.error);
    QVERIFY(result.text.startsWith("0 markups."));
    result = run("get_takeoff_summary", QJsonObject());
    QVERIFY(!result.error);
    QVERIFY(result.text.contains("(no markups)"));
}

void AssistantTest::regionOfRotatedPage()
{
    // Page rotated by 90 degrees: the text at the bottom left corner of the page
    // is displayed at the top left corner
    QList<QByteArray> pages;
    pages << "BT /F1 10 Tf 20 20 Td (CORNER) Tj ET\n";
    const PDFDocument document = readPdf(createPdf(pages, QSizeF(600, 400), 90));
    PDFAssistantToolContext context(&document, QString());

    QCOMPARE(context.getDisplayedPageSize(0), QSizeF(400, 600));
    const QRectF view = context.toView(0, QRectF(20, 20, 40, 10));
    QVERIFY(view.left() < 0.1);
    QVERIFY(view.top() < 0.1);

    const QPolygonF page = context.toPage(0, view);
    QVERIFY(qAbs(page.boundingRect().left() - 20) < 0.01);
    QVERIFY(qAbs(page.boundingRect().bottom() - 30) < 0.01);

    std::vector<QRectF> rects;
    QStringList lines = PDFAssistantDocumentTools::getLines(context.getTextLayout(0), context.toPage(0, QRectF(0, 0, 0.3, 0.3)), &rects);
    QCOMPARE(lines, QStringList({ "CORNER" }));
    lines = PDFAssistantDocumentTools::getLines(context.getTextLayout(0), context.toPage(0, QRectF(0.5, 0.5, 0.5, 0.5)), &rects);
    QVERIFY(lines.isEmpty());
}

void AssistantTest::pageImage()
{
    const PDFDocument document = createPlanSet();
    PDFAssistantToolContext context(&document, QString());
    PDFAssistantTools tools = PDFAssistantDocumentTools::createTools();
    auto viewPage = std::find_if(tools.cbegin(), tools.cend(), [](const PDFAssistantTool& tool) { return tool.name == "view_page"; });

    PDFAssistantToolResult result = viewPage->handler(context, QJsonObject{ { "page", 1 } });
    QVERIFY(!result.error);
    QVERIFY(!result.image.isNull());
    const QSize size = result.image.size();
    QVERIFY(qMax(size.width(), size.height()) <= PDFAssistantDocumentTools::MAXIMAL_IMAGE_LONG_EDGE);
    QVERIFY(((size.width() + 27) / 28) * ((size.height() + 27) / 28) <= PDFAssistantDocumentTools::MAXIMAL_IMAGE_TILES);
    QVERIFY(qAbs(double(size.width()) / size.height() - 1224.0 / 792.0) < 0.01);
    QVERIFY(size.width() > 2000);

    // The image is not blank, the title is drawn in the top left part
    QImage gray = result.image.convertToFormat(QImage::Format_Grayscale8);
    int darkPixels = 0;
    for (int y = 0; y < gray.height() / 4; ++y)
    {
        for (int x = 0; x < gray.width() / 2; ++x)
        {
            darkPixels += qGray(gray.pixel(x, y)) < 128 ? 1 : 0;
        }
    }
    QVERIFY(darkPixels > 500);

    // Zoomed region has a higher resolution
    PDFAssistantToolResult zoomed = viewPage->handler(context, QJsonObject{ { "page", 1 }, { "region", QJsonArray{ 0.0, 0.0, 0.25, 0.25 } } });
    QVERIFY(!zoomed.error);
    QVERIFY(zoomed.text.contains("pixels per inch"));
    QVERIFY(zoomed.activity.contains("a part of page 1"));

    // Images can be turned off
    context.setPageImagesAllowed(false);
    QVERIFY(viewPage->handler(context, QJsonObject{ { "page", 1 } }).error);
}

void AssistantTest::conversationWithTools()
{
    MockClaudeApi api;
    api.addResponse(StreamBuilder().thinking("sig-keep").text({ "Reading" }).toolUse("toolu_1", "get_page_text", { "{\"page\":", " 1}" }).finish("tool_use"));
    api.addResponse(StreamBuilder().text({ "Types: **A1**", " and B2 on [page 1](page:1)." }).finish("end_turn", 30));

    const PDFDocument document = createPlanSet();
    PDFAssistantClient client(nullptr);
    client.setSettings(createSettings(api.getUrl()));
    client.setTools(PDFAssistantDocumentTools::createTools());
    client.setContext(std::make_shared<PDFAssistantToolContext>(&document, "plans.pdf"));

    QString text;
    QStringList activities;
    int finishedCount = 0;
    QString error;
    connect(&client, &PDFAssistantClient::textReceived, this, [&text](const QString& chunk) { text += chunk; });
    connect(&client, &PDFAssistantClient::toolActivity, this, [&activities](const QString& activity, bool) { activities << activity; });
    connect(&client, &PDFAssistantClient::finished, this, [&finishedCount]() { ++finishedCount; });
    connect(&client, &PDFAssistantClient::errorOccurred, this, [&error](const QString& message) { error = message; });

    client.sendMessage("Which fixture types are there?", "[Application state: document plans.pdf is open, 3 pages.]");
    QVERIFY(client.isBusy());
    QTRY_COMPARE_WITH_TIMEOUT(finishedCount, 1, 10000);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!client.isBusy());

    QCOMPARE(text, QString("ReadingTypes: **A1** and B2 on [page 1](page:1)."));
    QCOMPARE(activities, QStringList({ "Sent the text of page 1" }));

    // Requests: headers, the context note before the question, the tool results
    QCOMPARE(api.requests.size(), size_t(2));
    const MockClaudeApi::Request& first = api.requests[0];
    QVERIFY(first.head.startsWith("POST /v1/messages "));
    QCOMPARE(first.header("x-api-key"), QByteArray("sk-ant-test-key"));
    QCOMPARE(first.header("anthropic-version"), QByteArray(PDFAssistantClient::API_VERSION));
    QCOMPARE(first.header("anthropic-beta"), QByteArray(PDFAssistantClient::FALLBACK_BETA));
    const QJsonArray firstMessages = first.body.value("messages").toArray();
    QCOMPARE(firstMessages.size(), 1);
    const QJsonArray question = firstMessages[0].toObject().value("content").toArray();
    QCOMPARE(question.size(), 2);
    QVERIFY(question[0].toObject().value("text").toString().startsWith("[Application state"));
    QCOMPARE(question[1].toObject().value("text").toString(), QString("Which fixture types are there?"));

    const QJsonArray secondMessages = api.requests[1].body.value("messages").toArray();
    QCOMPARE(secondMessages.size(), 3);
    const QJsonArray assistantContent = secondMessages[1].toObject().value("content").toArray();
    QCOMPARE(assistantContent[0].toObject().value("type").toString(), QString("thinking"));
    QCOMPARE(assistantContent[0].toObject().value("signature").toString(), QString("sig-keep"));
    QCOMPARE(assistantContent[2].toObject().value("input").toObject().value("page").toInt(), 1);
    const QJsonObject toolResult = secondMessages[2].toObject().value("content").toArray().first().toObject();
    QCOMPARE(toolResult.value("type").toString(), QString("tool_result"));
    QCOMPARE(toolResult.value("tool_use_id").toString(), QString("toolu_1"));
    QVERIFY(!toolResult.contains("is_error"));
    QVERIFY(toolResult.value("content").toArray().last().toObject().value("text").toString().contains("TYPE B2 WALL PACK"));

    // Conversation holds the whole exchange, usage of both requests
    QCOMPARE(client.getMessages().size(), 4);
    QCOMPARE(client.getUsage().requests, 2);
    QCOMPARE(client.getUsage().inputTokens, qint64(2400));
    QCOMPARE(client.getUsage().outputTokens, qint64(80));
    QVERIFY(client.getUsage().getCost("claude-opus-5-5") > 0.0);

    // Next question continues the conversation
    api.addResponse(StreamBuilder().text({ "Two." }).finish("end_turn"));
    client.sendMessage("How many?", QString());
    QTRY_COMPARE_WITH_TIMEOUT(finishedCount, 2, 10000);
    QCOMPARE(api.requests.back().body.value("messages").toArray().size(), 5);

    client.clear();
    QVERIFY(client.getMessages().isEmpty());
    QCOMPARE(client.getUsage().requests, 0);
}

void AssistantTest::invalidToolInput()
{
    // Unknown tool and an input, which is not JSON, are answered by errors to the model
    MockClaudeApi api;
    api.addResponse(StreamBuilder().toolUse("toolu_a", "no_such_tool", { "{}" }).toolUse("toolu_b", "get_page_text", { "{\"page\": 1" }).finish("tool_use"));
    api.addResponse(StreamBuilder().text({ "Sorry." }).finish("end_turn"));

    const PDFDocument document = createPlanSet();
    PDFAssistantClient client(nullptr);
    client.setSettings(createSettings(api.getUrl()));
    client.setTools(PDFAssistantDocumentTools::createTools());
    client.setContext(std::make_shared<PDFAssistantToolContext>(&document, QString()));

    QSignalSpy finished(&client, &PDFAssistantClient::finished);
    client.sendMessage("Test", QString());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);

    QCOMPARE(api.requests.size(), size_t(2));
    const QJsonArray results = api.requests[1].body.value("messages").toArray().last().toObject().value("content").toArray();
    QCOMPARE(results.size(), 2);
    for (const QJsonValue& value : results)
    {
        QVERIFY(value.toObject().value("is_error").toBool());
    }
    QStringList ids;
    for (const QJsonValue& value : results)
    {
        ids << value.toObject().value("tool_use_id").toString();
    }
    ids.sort();
    QCOMPARE(ids, QStringList({ "toolu_a", "toolu_b" }));
}

void AssistantTest::httpErrors()
{
    MockClaudeApi api;
    api.addResponse("{\"type\":\"error\",\"error\":{\"type\":\"authentication_error\",\"message\":\"invalid x-api-key\"}}", 401);

    PDFAssistantClient client(nullptr);
    client.setSettings(createSettings(api.getUrl()));

    QString error;
    connect(&client, &PDFAssistantClient::errorOccurred, this, [&error](const QString& message) { error = message; });
    client.sendMessage("Hello", QString());
    QTRY_VERIFY_WITH_TIMEOUT(!error.isEmpty(), 10000);
    QVERIFY(error.contains("API key was not accepted"));
    QVERIFY(error.contains("invalid x-api-key"));
    QVERIFY(!client.isBusy());

    // The unanswered question is not kept, the next request is valid
    QVERIFY(client.getMessages().isEmpty());
    QCOMPARE(api.requests.size(), size_t(1));

    QVERIFY(PDFAssistantClient::getErrorMessage(429, QByteArray()).contains("limit"));
    QVERIFY(PDFAssistantClient::getErrorMessage(400, "{\"error\":{\"message\":\"bad\"}}").contains("bad"));

    // Not set up: nothing is sent
    PDFAssistantClient offClient(nullptr);
    PDFAssistantSettings settings = createSettings(api.getUrl());
    settings.contentConsent = false;
    offClient.setSettings(settings);
    QString offError;
    connect(&offClient, &PDFAssistantClient::errorOccurred, this, [&offError](const QString& message) { offError = message; });
    offClient.sendMessage("Hello", QString());
    QVERIFY(!offError.isEmpty());
    QCOMPARE(api.requests.size(), size_t(1));
}

void AssistantTest::retryOverloaded()
{
    MockClaudeApi api;
    api.addResponse("{\"type\":\"error\",\"error\":{\"type\":\"overloaded_error\",\"message\":\"Overloaded\"}}", 529);
    api.addResponse(StreamBuilder().text({ "Done" }).finish("end_turn"));

    PDFAssistantClient client(nullptr);
    client.setSettings(createSettings(api.getUrl()));
    QSignalSpy finished(&client, &PDFAssistantClient::finished);
    QSignalSpy errors(&client, &PDFAssistantClient::errorOccurred);
    client.sendMessage("Hello", QString());
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(errors.count(), 0);
    QCOMPARE(api.requests.size(), size_t(2));
    QCOMPARE(client.getMessages().size(), 2);
}

void AssistantTest::refusal()
{
    MockClaudeApi api;
    api.addResponse(StreamBuilder().text({ "I" }).finish("refusal"));

    PDFAssistantClient client(nullptr);
    client.setSettings(createSettings(api.getUrl()));
    QString error;
    connect(&client, &PDFAssistantClient::errorOccurred, this, [&error](const QString& message) { error = message; });
    client.sendMessage("Hello", QString());
    QTRY_VERIFY_WITH_TIMEOUT(!error.isEmpty(), 10000);
    QVERIFY(error.contains("declined"));
    QVERIFY(client.getMessages().isEmpty());
}

void AssistantTest::stopRequest()
{
    // Server, which never answers
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    PDFAssistantClient client(nullptr);
    client.setSettings(createSettings(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())));
    QSignalSpy finished(&client, &PDFAssistantClient::finished);
    client.sendMessage("Hello", QString());
    QVERIFY(client.isBusy());
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections() || server.isListening(), 1000);
    client.stop();
    QVERIFY(!client.isBusy());
    QCOMPARE(finished.count(), 1);
    QVERIFY(client.getMessages().isEmpty());
}

void AssistantTest::widgetSetupAndChat()
{
    MockClaudeApi api;
    PDFDocumentPointer document(new PDFDocument(createPlanSet()));

    pdfviewer::PDFAssistantWidget widget(nullptr, nullptr);
    widget.setDocument(PDFModifiedDocument(document, nullptr), "C:/Projects/Secret Client/plans.pdf");

    // Not set up: the setup page is shown, Turn On needs the key and the consent
    PDFAssistantSettings settings;
    settings.baseUrl = api.getUrl();
    widget.setSettings(settings);
    QStackedWidget* stack = widget.findChild<QStackedWidget*>();
    QCOMPARE(stack->currentWidget()->objectName(), QString("assistantSetupPage"));
    QPushButton* enableButton = widget.findChild<QPushButton*>("assistantEnableButton");
    QLineEdit* keyEdit = widget.findChild<QLineEdit*>("assistantApiKeyEdit");
    QCheckBox* consentCheck = widget.findChild<QCheckBox*>("assistantConsentCheck");
    QVERIFY(enableButton && keyEdit && consentCheck);
    QCOMPARE(keyEdit->echoMode(), QLineEdit::Password);
    QVERIFY(!enableButton->isEnabled());
    keyEdit->setText("sk-ant-widget");
    QVERIFY(!enableButton->isEnabled());
    consentCheck->setChecked(true);
    QVERIFY(enableButton->isEnabled());
    enableButton->click();
    QCOMPARE(stack->currentWidget()->objectName(), QString("assistantChatPage"));
    QVERIFY(widget.getSettings().isReady());

    // Saved into the settings of the application (redirected into the temporary directory)
    PDFAssistantSettings saved = PDFAssistantSettings::load();
    QCOMPARE(saved.apiKey, QString("sk-ant-widget"));
    QVERIFY(saved.contentConsent);

    // Question, the use of a tool and the answer are shown
    api.addResponse(StreamBuilder().toolUse("toolu_1", "search_text", { "{\"query\":\"A1\"}" }).finish("tool_use"));
    api.addResponse(StreamBuilder().text({ "There are **4** tags A1." }).finish("end_turn"));
    QSignalSpy finished(widget.getClient(), &PDFAssistantClient::finished);
    widget.ask("How many A1?");
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);

    const QString transcript = widget.getTranscript();
    QVERIFY2(transcript.contains("**You:** How many A1?"), qPrintable(transcript));
    // The texts of the document are shown as they are, without formatting
    QVERIFY2(widget.findChild<QTextBrowser*>("assistantTranscript")->toPlainText().contains("Searched 3 pages for \"A1\""), qPrintable(transcript));
    QVERIFY(transcript.contains("There are **4** tags A1."));
    QVERIFY(transcript.indexOf("Searched") < transcript.indexOf("There are"));

    // Only the file name is sent, not the folders
    const QString note = api.requests.front().body.value("messages").toArray().first().toObject().value("content").toArray().first().toObject().value("text").toString();
    QVERIFY(note.contains("plans.pdf"));
    QVERIFY(!note.contains("Secret Client"));

    // Tools of the plugins are offered, the tool to show a page is added
    widget.setToolsProvider([]()
    {
        PDFAssistantTool tool;
        tool.name = "plugin_tool";
        tool.description = "Test";
        tool.inputSchema = QJsonObject{ { "type", "object" } };
        tool.handler = [](PDFAssistantToolContext&, const QJsonObject&) { PDFAssistantToolResult result; result.text = "ok"; return result; };
        return PDFAssistantTools{ tool };
    });
    api.addResponse(StreamBuilder().text({ "Hi" }).finish("end_turn"));
    widget.ask("Hello");
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 10000);
    QStringList toolNames;
    for (const QJsonValue& value : api.requests.back().body.value("tools").toArray())
    {
        toolNames << value.toObject().value("name").toString();
    }
    QVERIFY(toolNames.contains("plugin_tool"));
    QVERIFY(toolNames.contains("show_on_page"));

    // Errors are shown in the conversation
    api.addResponse("{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"message\":\"too long\"}}", 400);
    QSignalSpy errors(widget.getClient(), &PDFAssistantClient::errorOccurred);
    widget.ask("Third");
    QTRY_COMPARE_WITH_TIMEOUT(errors.count(), 1, 10000);
    QVERIFY(widget.getTranscript().contains("too long"));

    // New chat clears the conversation
    widget.findChild<QPushButton*>("assistantNewChatButton")->click();
    QVERIFY(widget.getTranscript().isEmpty());
    QVERIFY(widget.getClient()->getMessages().isEmpty());

    // Turn off removes the key
    widget.findChild<QPushButton*>("assistantSettingsButton")->click();
    QCOMPARE(stack->currentWidget()->objectName(), QString("assistantSetupPage"));
    QCOMPARE(keyEdit->text(), QString("sk-ant-widget"));
    widget.findChild<QPushButton*>("assistantTurnOffButton")->click();
    QVERIFY(!widget.getSettings().isReady());
    QVERIFY(PDFAssistantSettings::load().apiKey.isEmpty());
    QVERIFY(!PDFAssistantSettings::load().enabled);
}

void AssistantTest::widgetSettingsAreShared()
{
    // Each document in the tabs has its own panel, the settings belong to all of them
    pdfviewer::PDFAssistantWidget first(nullptr, nullptr);
    pdfviewer::PDFAssistantWidget second(nullptr, nullptr);
    first.setSettings(PDFAssistantSettings());
    second.setSettings(PDFAssistantSettings());

    first.findChild<QLineEdit*>("assistantApiKeyEdit")->setText("sk-ant-shared");
    first.findChild<QCheckBox*>("assistantConsentCheck")->setChecked(true);
    first.findChild<QPushButton*>("assistantEnableButton")->click();
    QVERIFY(first.getSettings().isReady());
    QVERIFY(second.getSettings().isReady());
    QCOMPARE(second.getSettings().apiKey, QString("sk-ant-shared"));
    QCOMPARE(second.findChild<QStackedWidget*>()->currentWidget()->objectName(), QString("assistantChatPage"));

    // Turned off in one panel: the key is not used by the other one any more
    second.findChild<QPushButton*>("assistantSettingsButton")->click();
    second.findChild<QPushButton*>("assistantTurnOffButton")->click();
    QVERIFY(!second.getSettings().isReady());
    QVERIFY(!first.getSettings().isReady());
    QVERIFY(first.getSettings().apiKey.isEmpty());
    QVERIFY(first.findChild<QLineEdit*>("assistantApiKeyEdit")->text().isEmpty());
    QCOMPARE(first.findChild<QStackedWidget*>()->currentWidget()->objectName(), QString("assistantSetupPage"));
}

void AssistantTest::widgetLinks()
{
    PDFDocumentPointer document(new PDFDocument(createPlanSet()));
    PDFCMSManager cms(nullptr);
    PDFProgress progress(nullptr);
    PDFWidget pdfWidget(&cms, RendererEngine::QPainter, nullptr);
    pdfWidget.resize(800, 800);
    pdfWidget.getDrawWidget()->getWidget()->resize(800, 800);
    pdfWidget.getDrawWidgetProxy()->setProgress(&progress);
    pdfWidget.getDrawWidgetProxy()->setPageLayout(PageLayout::SinglePage);
    pdfWidget.setDocument(PDFModifiedDocument(document, nullptr), {});

    pdfviewer::PDFAssistantWidget widget(pdfWidget.getDrawWidgetProxy(), nullptr);
    widget.setDocument(PDFModifiedDocument(document, nullptr), "plans.pdf");

    QVERIFY(!widget.openLink(QUrl("page:9")));
    QVERIFY(!widget.openLink(QUrl("https://example.com")));

    QVERIFY(widget.openLink(QUrl("page:3")));
    QTRY_COMPARE(pdfWidget.getDrawWidget()->getCurrentPages().front(), PDFInteger(2));

    const PDFReal pageZoom = pdfWidget.getDrawWidgetProxy()->getZoom();
    QVERIFY(widget.openLink(QUrl("page:2?region=0.4,0.4,0.6,0.5")));
    QTRY_COMPARE(pdfWidget.getDrawWidget()->getCurrentPages().front(), PDFInteger(1));

    // The region is zoomed in and placed to the center of the view (a place
    // in the middle of the page, the view does not scroll out of the page)
    QVERIFY(pdfWidget.getDrawWidgetProxy()->getZoom() > pageZoom * 1.5);
    QPointF centerPoint;
    QCOMPARE(pdfWidget.getDrawWidgetProxy()->getPageUnderPoint(QPoint(400, 400), &centerPoint), PDFInteger(1));
    const QRectF mediaBox = document->getCatalog()->getPage(1)->getMediaBox();
    QVERIFY(qAbs(centerPoint.x() - (mediaBox.left() + 0.5 * mediaBox.width())) < 0.01 * mediaBox.width());
    QVERIFY(qAbs(centerPoint.y() - (mediaBox.bottom() - 0.45 * mediaBox.height())) < 0.01 * mediaBox.height());

    // The tool shows the page too
    PDFAssistantTool tool = widget.createShowOnPageTool();
    QVERIFY(tool.mainThread);
    PDFAssistantToolContext context(document.data(), QString());
    PDFAssistantToolResult result = tool.handler(context, QJsonObject{ { "page", 1 } });
    QVERIFY(!result.error);
    QCOMPARE(result.activity, QString("Showed page 1"));
    QTRY_COMPARE(pdfWidget.getDrawWidget()->getCurrentPages().front(), PDFInteger(0));
    QVERIFY(tool.handler(context, QJsonObject{ { "page", 7 } }).error);

    pdfWidget.setDocument(PDFModifiedDocument(), {});
}

QTEST_MAIN(AssistantTest)

#include "tst_assistanttest.moc"
