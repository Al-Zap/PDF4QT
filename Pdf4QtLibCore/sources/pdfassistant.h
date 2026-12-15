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

#ifndef PDFASSISTANT_H
#define PDFASSISTANT_H

#include "pdfglobal.h"
#include "pdfdocument.h"
#include "pdftextlayout.h"

#include <QObject>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QPolygonF>
#include <QTransform>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <vector>

class QSettings;
class QNetworkAccessManager;
class QNetworkReply;
class QThread;
class QTimer;

namespace pdf
{
class PDFFontCache;
class PDFICCProfileCache;
class PDFOptionalContentActivity;

/// Model of the Claude API offered by the assistant. Prices are in US dollars
/// per million tokens, they are used only for the estimate of the cost shown
/// to the user (the bill of the Anthropic account is the real cost).
struct PDF4QTLIBCORESHARED_EXPORT PDFAssistantModel
{
    QString id;
    QString name;
    double inputPrice = 0.0;
    double outputPrice = 0.0;
    double cacheReadPrice = 0.0;

    /// True, if the model accepts the server side fallback of declined requests
    bool serverFallback = false;
};

/// Settings of the AI assistant. The assistant is off until the user enters
/// an API key of the Claude API and agrees, that the content of the document
/// is sent to Anthropic, when a question is asked.
struct PDF4QTLIBCORESHARED_EXPORT PDFAssistantSettings
{
    bool enabled = false;

    /// The user agreed, that the text and the images of the pages, which the
    /// assistant reads, are sent to Anthropic
    bool contentConsent = false;

    /// The assistant can look at the images of the pages (drawings without text)
    bool allowPageImages = true;

    QString apiKey;
    QString model = QStringLiteral("claude-opus-5-5");

    /// Effort of the model (low, medium, high)
    QString effort = QStringLiteral("medium");

    /// Address of the API (changed by the tests only)
    QString baseUrl = QStringLiteral("https://api.anthropic.com");

    /// Maximal count of the requests in a single answer (each use of the tools
    /// means one more request)
    int maxToolRounds = 30;

    /// Returns true, if the assistant can be used (enabled, key, consent)
    bool isReady() const;

    /// Loads the settings from the application settings (group Assistant)
    static PDFAssistantSettings load();
    static PDFAssistantSettings load(QSettings& settings);

    /// Saves the settings into the application settings (group Assistant). The key is
    /// encrypted for the current user of Windows (DPAPI), on the other systems it is
    /// stored in the settings file of the user.
    void save() const;
    void save(QSettings& settings) const;

    /// Returns the models offered in the settings, the default model first
    static std::vector<PDFAssistantModel> getModels();

    /// Returns the model with the given id, or nullptr
    static const PDFAssistantModel* findModel(const QString& id);

    /// Returns the key in the form stored in the settings
    static QString protectKey(const QString& key);

    /// Returns the key from the form stored in the settings
    static QString unprotectKey(const QString& storedKey);
};

/// Data used by the tools of the assistant. It holds its own copy of the document
/// (the document of the application can change while a tool runs in the worker
/// thread) and its own caches. Coordinates given to the model and received from
/// it are fractions of the displayed page: (0, 0) is the top left corner of the
/// page as it is displayed (crop box, page rotation), (1, 1) the bottom right one.
class PDF4QTLIBCORESHARED_EXPORT PDFAssistantToolContext
{
public:
    explicit PDFAssistantToolContext(const PDFDocument* document, const QString& fileName);
    ~PDFAssistantToolContext();

    PDFAssistantToolContext(const PDFAssistantToolContext&) = delete;
    PDFAssistantToolContext& operator=(const PDFAssistantToolContext&) = delete;

    const PDFDocument* getDocument() const { return m_document.get(); }
    const QString& getFileName() const { return m_fileName; }
    PDFInteger getPageCount() const;

    /// Name of the sheet of the page (page label, bookmark, or "Page N")
    QString getSheetName(PDFInteger pageIndex) const;

    /// Text layout of the page (page coordinate system). Layouts of the recently
    /// used pages are cached.
    const PDFTextLayout& getTextLayout(PDFInteger pageIndex);

    /// Returns the matrix from the page coordinate system to the fractions
    /// of the displayed page
    QTransform getPageToViewMatrix(PDFInteger pageIndex) const;

    /// Converts the rectangle of the page coordinate system to the fractions of the displayed page
    QRectF toView(PDFInteger pageIndex, const QRectF& pageRect) const;

    /// Converts the rectangle of the fractions of the displayed page to the page coordinate system
    QPolygonF toPage(PDFInteger pageIndex, const QRectF& viewRect) const;

    /// Size of the displayed page in points (crop box with the rotation applied)
    QSizeF getDisplayedPageSize(PDFInteger pageIndex) const;

    /// Renders the region of the displayed page (fractions) into an image, whose
    /// longer side is at most \p maximalLongEdge pixels and whose count of the
    /// visual tokens (28 x 28 pixel tiles) is at most \p maximalTiles
    QImage renderPage(PDFInteger pageIndex, const QRectF& viewRegion, int maximalLongEdge, int maximalTiles, QString* errorMessage);

    /// Page displayed in the application (-1, if not known)
    PDFInteger getCurrentPageIndex() const { return m_currentPageIndex; }
    void setCurrentPageIndex(PDFInteger currentPageIndex) { m_currentPageIndex = currentPageIndex; }

    /// Text selected in the application
    const QString& getSelectedText() const { return m_selectedText; }
    void setSelectedText(const QString& selectedText) { m_selectedText = selectedText; }

    bool isPageImagesAllowed() const { return m_pageImagesAllowed; }
    void setPageImagesAllowed(bool pageImagesAllowed) { m_pageImagesAllowed = pageImagesAllowed; }

    bool isCancelled() const { return m_cancelled.load(); }
    void setCancelled(bool cancelled) { m_cancelled.store(cancelled); }

private:
    static constexpr size_t MAXIMAL_CACHED_LAYOUTS = 24;

    std::unique_ptr<PDFDocument> m_document;
    QString m_fileName;
    std::unique_ptr<PDFFontCache> m_fontCache;
    std::unique_ptr<PDFICCProfileCache> m_iccProfileCache;
    std::unique_ptr<PDFOptionalContentActivity> m_optionalContentActivity;
    std::map<PDFInteger, PDFTextLayout> m_textLayouts;
    std::vector<PDFInteger> m_textLayoutOrder;
    mutable QStringList m_sheetNames;
    PDFInteger m_currentPageIndex = -1;
    QString m_selectedText;
    bool m_pageImagesAllowed = true;
    std::atomic<bool> m_cancelled = false;
};

/// Result of a tool of the assistant
struct PDF4QTLIBCORESHARED_EXPORT PDFAssistantToolResult
{
    /// Text returned to the model
    QString text;

    /// Image returned to the model (optional)
    QImage image;

    /// The tool failed, the text is the error message
    bool error = false;

    /// Description of what the tool did, shown to the user in the conversation
    /// ("Sent the text of page 3 (E1.1)")
    QString activity;

    static PDFAssistantToolResult createError(const QString& message);
};

/// Tool, which the model can use. The handler runs in a worker thread, unless
/// \p mainThread is set (tools working with the user interface).
struct PDF4QTLIBCORESHARED_EXPORT PDFAssistantTool
{
    using Handler = std::function<PDFAssistantToolResult(PDFAssistantToolContext& context, const QJsonObject& input)>;

    /// Handler of a tool, which finishes later (for example opening of a document).
    /// It is called in the main thread, the result is given to \p finished (exactly once).
    using AsyncHandler = std::function<void(PDFAssistantToolContext& context, const QJsonObject& input, std::function<void(PDFAssistantToolResult)> finished)>;

    QString name;
    QString description;
    QJsonObject inputSchema;
    bool mainThread = false;
    Handler handler;

    /// Used instead of \p handler, when it is set (tools of the agent connection only)
    AsyncHandler asyncHandler;

    /// The tool needs an open document (tools opening or listing the documents don't)
    bool needsDocument = true;

    /// The tool writes files (the agent connection does not mark it as read only)
    bool writesFiles = false;

    /// Returns the definition of the tool for the request of the Messages API
    QJsonObject toJson() const;
};

using PDFAssistantTools = std::vector<PDFAssistantTool>;

/// Standard tools of the assistant over the document (read only) and the helpers
/// used by the tools of the plugins
class PDF4QTLIBCORESHARED_EXPORT PDFAssistantDocumentTools
{
public:
    PDFAssistantDocumentTools() = delete;

    /// Returns the standard tools: document information, page text, text search,
    /// page image, markups list, takeoff summary
    static PDFAssistantTools createTools();

    /// Reads the 1-based page number of the input and returns the page index,
    /// or -1 with the error message
    static PDFInteger getPageIndex(const PDFAssistantToolContext& context, const QJsonObject& input, QString* errorMessage, const QString& key = QStringLiteral("page"));

    /// Reads the region of the input (array [left, top, right, bottom] of fractions
    /// of the displayed page). Returns the whole page, if the region is not given.
    static bool getRegion(const QJsonObject& input, QRectF* region, QString* errorMessage, const QString& key = QStringLiteral("region"));

    /// Returns the JSON schema of a page number
    static QJsonObject getPageSchema(const QString& description);

    /// Returns the JSON schema of a region
    static QJsonObject getRegionSchema(const QString& description);

    /// Reads the points of the input (array of [x, y] fractions of the displayed page)
    /// \param input Input of the tool
    /// \param points Points (fractions of the displayed page)
    /// \param minimalCount Minimal count of the points
    /// \param errorMessage Error message, if the points are not valid
    /// \param key Key of the points in the input
    static bool getPoints(const QJsonObject& input, std::vector<QPointF>* points, int minimalCount, QString* errorMessage, const QString& key = QStringLiteral("points"));

    /// Returns the JSON schema of the points
    static QJsonObject getPointsSchema(const QString& description);

    /// Returns the JSON schema of an object with the properties
    static QJsonObject createSchema(const QJsonObject& properties, const QStringList& required = QStringList());

    /// Returns the JSON schema of a property of the type (string, number, integer, boolean)
    static QJsonObject createProperty(const QString& type, const QString& description);

    /// Formats the rectangle in the fractions of the displayed page "[0.120, 0.300, 0.250, 0.320]"
    static QString formatRegion(const QRectF& region);

    /// Formats the page for the activity ("page 3 (E1.1)")
    static QString formatPage(const PDFAssistantToolContext& context, PDFInteger pageIndex);

    /// Returns the text of the lines of the layout (reading order of the blocks),
    /// whose centers lie in the region of the page coordinate system
    static QStringList getLines(const PDFTextLayout& layout, const QPolygonF& pageRegion, std::vector<QRectF>* lineRects);

    /// Maximal length of the text returned by a tool (characters)
    static constexpr int MAXIMAL_TEXT_LENGTH = 60000;

    /// Limits of the images sent to the model (high resolution tier)
    static constexpr int MAXIMAL_IMAGE_LONG_EDGE = 2576;
    static constexpr int MAXIMAL_IMAGE_TILES = 4784;
};

/// Splits the stream of the server sent events into the events
class PDF4QTLIBCORESHARED_EXPORT PDFAssistantStreamParser
{
public:
    struct Event
    {
        QByteArray name;
        QByteArray data;
    };

    /// Adds the received data and returns the complete events
    std::vector<Event> addData(const QByteArray& data);

    void reset() { m_buffer.clear(); }

private:
    QByteArray m_buffer;
};

/// Builds the message of the assistant from the events of the stream
class PDF4QTLIBCORESHARED_EXPORT PDFAssistantMessageBuilder
{
public:
    /// Applies the event of the stream (JSON of the data line)
    /// \returns Text added to a text block (empty, if the event adds no text)
    QString applyEvent(const QJsonObject& event);

    /// Returns the content of the message, as it is sent back to the API in the
    /// next requests (thinking blocks unchanged, tool inputs parsed). Thinking and
    /// tool use blocks before the last fallback block are left out (the model,
    /// which declined, produced them).
    QJsonArray getContent() const;

    /// Returns the tool use blocks of the content, whose input is valid
    QJsonArray getToolUses() const;

    /// Returns the ids of the tool use blocks, whose input is not a valid JSON object
    QStringList getInvalidToolUses() const;

    const QString& getStopReason() const { return m_stopReason; }
    const QString& getModel() const { return m_model; }
    bool isFinished() const { return m_finished; }
    bool hasFallback() const;

    /// Error event of the stream (empty, if there was no error)
    const QString& getError() const { return m_error; }
    const QString& getErrorType() const { return m_errorType; }

    qint64 getInputTokens() const { return m_inputTokens; }
    qint64 getOutputTokens() const { return m_outputTokens; }
    qint64 getCacheReadTokens() const { return m_cacheReadTokens; }
    qint64 getCacheWriteTokens() const { return m_cacheWriteTokens; }

private:
    struct Block
    {
        QJsonObject block;
        QString partialJson;
        bool invalidInput = false;
    };

    std::map<int, Block> m_blocks;
    QString m_stopReason;
    QString m_model;
    QString m_error;
    QString m_errorType;
    bool m_finished = false;
    qint64 m_inputTokens = 0;
    qint64 m_outputTokens = 0;
    qint64 m_cacheReadTokens = 0;
    qint64 m_cacheWriteTokens = 0;
};

/// Conversation with Claude through the Messages API. Answers are streamed,
/// tools used by the model are run (in a worker thread) and their results sent
/// back, until the model gives the final answer.
class PDF4QTLIBCORESHARED_EXPORT PDFAssistantClient : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    explicit PDFAssistantClient(QObject* parent);
    virtual ~PDFAssistantClient() override;

    struct PDF4QTLIBCORESHARED_EXPORT Usage
    {
        qint64 inputTokens = 0;
        qint64 outputTokens = 0;
        qint64 cacheReadTokens = 0;
        qint64 cacheWriteTokens = 0;
        int requests = 0;

        /// Estimated cost in US dollars
        double getCost(const QString& model) const;
    };

    const PDFAssistantSettings& getSettings() const { return m_settings; }
    void setSettings(const PDFAssistantSettings& settings);

    void setTools(PDFAssistantTools tools);
    const PDFAssistantTools& getTools() const { return m_tools; }

    /// Sets the context of the tools (document). If the client is busy, the
    /// context is used from the next question.
    void setContext(std::shared_ptr<PDFAssistantToolContext> context);
    const std::shared_ptr<PDFAssistantToolContext>& getContext() const { return m_context; }

    /// Sends the question of the user
    /// \param text Text of the question
    /// \param contextNote Note about the state of the application (open document,
    ///        current page, selected text), it is sent before the question
    void sendMessage(const QString& text, const QString& contextNote);

    /// Stops the answer (the request and the tools)
    void stop();

    /// Starts a new conversation
    void clear();

    bool isBusy() const { return m_busy; }

    /// Messages of the conversation in the form of the Messages API
    const QJsonArray& getMessages() const { return m_messages; }

    const Usage& getUsage() const { return m_usage; }

    /// Creates the body of the request for the current conversation
    QJsonObject createRequest() const;

    /// Returns the system prompt of the assistant
    static QString getSystemPrompt();

    /// Returns the text of the error for the HTTP status code and the body of the response
    static QString getErrorMessage(int statusCode, const QByteArray& body);

    /// Version of the API sent in the anthropic-version header
    static constexpr const char* API_VERSION = "2026-10-21";

    /// Beta of the server side fallback of declined requests
    static constexpr const char* FALLBACK_BETA = "server-side-fallback-2026-07-01";

    /// Maximal count of the output tokens of a single response
    static constexpr int MAXIMAL_OUTPUT_TOKENS = 32000;

    /// Delays of the retries of failed requests (milliseconds)
    static void setRetryDelays(std::vector<int> delays);

signals:
    /// A new answer of the assistant starts (also after the tools were used)
    void assistantMessageStarted();

    /// Text of the answer received from the stream
    void textReceived(const QString& text);

    /// A tool was used, \p activity describes, what was sent to Anthropic
    void toolActivity(const QString& activity, bool error);

    /// The answer is finished
    void finished();

    /// The answer failed
    void errorOccurred(const QString& message);

    void busyChanged(bool busy);
    void usageChanged();

private:
    struct ToolCall
    {
        QString id;
        QString name;
        QJsonObject input;
        PDFAssistantToolResult result;
        bool done = false;
    };

    void startRequest();
    void onReadyRead();
    void onReplyFinished();
    void processEvents(const QByteArray& data);
    void finishMessage();
    void runTools(const QJsonArray& toolUses, const QStringList& invalidToolUses);
    void onToolsFinished();
    void finishTurn(const QString& error);
    void abortTurn();
    void setBusy(bool busy);
    bool retryRequest(int statusCode, const QByteArray& retryAfter);
    const PDFAssistantTool* findTool(const QString& name) const;
    static QJsonObject createToolResult(const ToolCall& call);

    PDFAssistantSettings m_settings;
    PDFAssistantTools m_tools;
    std::shared_ptr<PDFAssistantToolContext> m_context;
    std::shared_ptr<PDFAssistantToolContext> m_pendingContext;
    QNetworkAccessManager* m_networkAccessManager;
    QPointer<QNetworkReply> m_reply;
    QThread* m_toolThread = nullptr;
    QTimer* m_retryTimer;
    QJsonArray m_messages;
    PDFAssistantStreamParser m_parser;
    std::unique_ptr<PDFAssistantMessageBuilder> m_builder;
    std::shared_ptr<std::vector<ToolCall>> m_toolCalls;
    std::shared_ptr<std::atomic<bool>> m_toolsCancelled;
    Usage m_usage;
    int m_rounds = 0;
    int m_retries = 0;
    bool m_receivedData = false;
    bool m_busy = false;
    int m_turn = 0;
};

}   // namespace pdf

#endif // PDFASSISTANT_H
