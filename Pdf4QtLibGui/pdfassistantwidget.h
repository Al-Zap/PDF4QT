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

#ifndef PDFASSISTANTWIDGET_H
#define PDFASSISTANTWIDGET_H

#include "pdfviewerglobal.h"
#include "pdfassistant.h"

#include <QWidget>

#include <functional>
#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTextBrowser;
class QTimer;

namespace pdf
{
class PDFDrawWidgetProxy;
class PDFModifiedDocument;
}

namespace pdfviewer
{

/// Panel of the AI assistant (Claude). The user asks questions about the open
/// document, the assistant reads the pages by its tools and answers. The panel
/// is off until the user enters the API key of the Claude API and agrees, that
/// the content of the document is sent to Anthropic. Every use of a tool is
/// shown in the conversation, so the user sees, what was sent.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFAssistantWidget : public QWidget
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFAssistantWidget(pdf::PDFDrawWidgetProxy* proxy, QWidget* parent);
    virtual ~PDFAssistantWidget() override;

    using ToolsProvider = std::function<pdf::PDFAssistantTools()>;

    void setDocument(const pdf::PDFModifiedDocument& document, const QString& fileName);

    /// Sets the function returning the tools of the plugins
    void setToolsProvider(ToolsProvider provider) { m_toolsProvider = std::move(provider); }

    /// Sets the settings (they are not saved) - used by the tests
    void setSettings(const pdf::PDFAssistantSettings& settings);
    const pdf::PDFAssistantSettings& getSettings() const { return m_settings; }

    /// Asks the question, as if the user typed it
    void ask(const QString& question);

    /// Returns the Markdown text of the conversation shown in the panel
    QString getTranscript() const;

    pdf::PDFAssistantClient* getClient() const { return m_client; }

    /// Opens the link of the conversation (page:3?region=l,t,r,b)
    bool openLink(const QUrl& url);

    virtual QSize sizeHint() const override;

    /// Returns the tool showing a place of the document in the application
    pdf::PDFAssistantTool createShowOnPageTool();

private:
    enum class EntryType
    {
        User,
        Assistant,
        Activity,
        Error,
        Information
    };

    struct Entry
    {
        EntryType type = EntryType::Information;
        QString text;
    };

    void createSetupPage();
    void createChatPage();
    void updateUi();
    void showSetup();
    void onEnableClicked();
    void onTurnOffClicked();

    /// Panels of the other open documents use the settings just saved by this panel
    void applySettingsToOtherPanels() const;
    void onSendClicked();
    void onNewChatClicked();
    void onAnchorClicked(const QUrl& url);
    void onAssistantMessageStarted();
    void onTextReceived(const QString& text);
    void onToolActivity(const QString& activity, bool error);
    void onFinished();
    void onErrorOccurred(const QString& message);
    void onUsageChanged();
    void addEntry(EntryType type, const QString& text);
    void scheduleRender();
    void render();
    void prepareContext();
    QString createContextNote() const;
    bool eventFilter(QObject* watched, QEvent* event) override;

    pdf::PDFDrawWidgetProxy* m_proxy;
    pdf::PDFAssistantClient* m_client;
    pdf::PDFAssistantSettings m_settings;
    ToolsProvider m_toolsProvider;
    const pdf::PDFDocument* m_document = nullptr;
    QString m_fileName;
    bool m_documentChanged = true;
    std::vector<Entry> m_entries;

    QStackedWidget* m_stack = nullptr;
    QWidget* m_setupPage = nullptr;
    QWidget* m_chatPage = nullptr;
    QLineEdit* m_keyEdit = nullptr;
    QComboBox* m_modelCombo = nullptr;
    QComboBox* m_effortCombo = nullptr;
    QCheckBox* m_pageImagesCheck = nullptr;
    QCheckBox* m_consentCheck = nullptr;
    QPushButton* m_enableButton = nullptr;
    QPushButton* m_turnOffButton = nullptr;
    QPushButton* m_cancelSetupButton = nullptr;
    QLabel* m_privacyLabel = nullptr;
    QTextBrowser* m_transcript = nullptr;
    QPlainTextEdit* m_input = nullptr;
    QPushButton* m_sendButton = nullptr;
    QPushButton* m_newChatButton = nullptr;
    QPushButton* m_settingsButton = nullptr;
    QPushButton* m_summarizeButton = nullptr;
    QPushButton* m_sheetsButton = nullptr;
    QPushButton* m_codeCheckButton = nullptr;
    QLabel* m_statusLabel = nullptr;
    QTimer* m_renderTimer = nullptr;
};

}   // namespace pdfviewer

#endif // PDFASSISTANTWIDGET_H
