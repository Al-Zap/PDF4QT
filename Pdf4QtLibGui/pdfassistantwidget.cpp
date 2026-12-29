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

#include "pdfassistantwidget.h"
#include "pdfsafemarkdown.h"
#include "pdfaction.h"
#include "pdfdocument.h"
#include "pdfdrawspacecontroller.h"
#include "pdfdrawwidget.h"
#include "pdfrenderer.h"
#include "pdfwidgettool.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace pdfviewer
{

PDFAssistantWidget::PDFAssistantWidget(pdf::PDFDrawWidgetProxy* proxy, QWidget* parent) :
    BaseClass(parent),
    m_proxy(proxy),
    m_client(new pdf::PDFAssistantClient(this)),
    m_settings(pdf::PDFAssistantSettings::load()),
    m_renderTimer(new QTimer(this))
{
    setObjectName("PDFAssistantWidget");

    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(60);
    connect(m_renderTimer, &QTimer::timeout, this, &PDFAssistantWidget::render);

    m_stack = new QStackedWidget(this);
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(m_stack);

    createSetupPage();
    createChatPage();

    connect(m_client, &pdf::PDFAssistantClient::assistantMessageStarted, this, &PDFAssistantWidget::onAssistantMessageStarted);
    connect(m_client, &pdf::PDFAssistantClient::textReceived, this, &PDFAssistantWidget::onTextReceived);
    connect(m_client, &pdf::PDFAssistantClient::toolActivity, this, &PDFAssistantWidget::onToolActivity);
    connect(m_client, &pdf::PDFAssistantClient::finished, this, &PDFAssistantWidget::onFinished);
    connect(m_client, &pdf::PDFAssistantClient::errorOccurred, this, &PDFAssistantWidget::onErrorOccurred);
    connect(m_client, &pdf::PDFAssistantClient::usageChanged, this, &PDFAssistantWidget::onUsageChanged);
    connect(m_client, &pdf::PDFAssistantClient::busyChanged, this, &PDFAssistantWidget::updateUi);

    m_client->setSettings(m_settings);
    m_stack->setCurrentWidget(m_settings.isReady() ? m_chatPage : m_setupPage);
    updateUi();
}

PDFAssistantWidget::~PDFAssistantWidget() = default;

QSize PDFAssistantWidget::sizeHint() const
{
    // Panel beside the page, the drawing keeps most of the window
    return QSize(fontMetrics().averageCharWidth() * 55, 600);
}

void PDFAssistantWidget::createSetupPage()
{
    m_setupPage = new QWidget(m_stack);
    m_setupPage->setObjectName("assistantSetupPage");
    QVBoxLayout* layout = new QVBoxLayout(m_setupPage);

    QLabel* introLabel = new QLabel(m_setupPage);
    introLabel->setObjectName("assistantIntroLabel");
    introLabel->setWordWrap(true);
    introLabel->setTextFormat(Qt::RichText);
    introLabel->setOpenExternalLinks(true);
    introLabel->setText(tr("<p><b>AI Assistant (Claude by Anthropic)</b></p>"
                           "<p>Ask questions about the open document: summaries, sheet lists, fixture types and counts, "
                           "notes, values of the photometric plans and lighting code checks. The assistant reads the document, "
                           "it does not change it.</p>"
                           "<p>It needs your own API key of the Claude API. Create it in the Claude Console at "
                           "<a href=\"https://console.anthropic.com/settings/keys\">console.anthropic.com</a> "
                           "(Settings &gt; API Keys). The usage is billed to your Anthropic account.</p>"
                           "<p><b>Privacy:</b> when you ask a question, the question and the parts of the document, which the assistant "
                           "reads (text and images of pages, markups), are sent to Anthropic over an encrypted connection. Nothing is sent, "
                           "until you ask. Don't use the assistant for documents, which must not leave your computer.</p>"));
    layout->addWidget(introLabel);

    QFormLayout* formLayout = new QFormLayout();
    m_keyEdit = new QLineEdit(m_setupPage);
    m_keyEdit->setObjectName("assistantApiKeyEdit");
    m_keyEdit->setEchoMode(QLineEdit::Password);
    m_keyEdit->setPlaceholderText(tr("sk-ant-..."));
    m_keyEdit->setClearButtonEnabled(true);
    formLayout->addRow(tr("API key:"), m_keyEdit);

    m_modelCombo = new QComboBox(m_setupPage);
    m_modelCombo->setObjectName("assistantModelCombo");
    for (const pdf::PDFAssistantModel& model : pdf::PDFAssistantSettings::getModels())
    {
        m_modelCombo->addItem(tr("%1 ($%2 / $%3 per million tokens)").arg(model.name).arg(model.inputPrice).arg(model.outputPrice), model.id);
    }
    m_modelCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_modelCombo->setMinimumContentsLength(16);
    m_modelCombo->setToolTip(tr("Opus is the most capable model, Sonnet is faster and cheaper, Haiku is the fastest and the cheapest."));
    formLayout->addRow(tr("Model:"), m_modelCombo);

    m_effortCombo = new QComboBox(m_setupPage);
    m_effortCombo->setObjectName("assistantEffortCombo");
    m_effortCombo->addItem(tr("Low (fast, cheap)"), QStringLiteral("low"));
    m_effortCombo->addItem(tr("Medium"), QStringLiteral("medium"));
    m_effortCombo->addItem(tr("High (thorough)"), QStringLiteral("high"));
    formLayout->addRow(tr("Effort:"), m_effortCombo);
    layout->addLayout(formLayout);

    m_pageImagesCheck = new QCheckBox(tr("Look at page images (drawings, scans)"), m_setupPage);
    m_pageImagesCheck->setToolTip(tr("The assistant can look at images of the pages. It reads drawings and scans, but uses more tokens."));
    m_pageImagesCheck->setObjectName("assistantPageImagesCheck");
    layout->addWidget(m_pageImagesCheck);

    m_consentCheck = new QCheckBox(tr("I agree to send document content to Anthropic"), m_setupPage);
    m_consentCheck->setToolTip(tr("My questions and the parts of the document read by the assistant are sent to Anthropic, when I ask."));
    m_consentCheck->setObjectName("assistantConsentCheck");
    layout->addWidget(m_consentCheck);

    QHBoxLayout* buttonsLayout = new QHBoxLayout();
    m_enableButton = new QPushButton(tr("Turn On"), m_setupPage);
    m_enableButton->setObjectName("assistantEnableButton");
    m_turnOffButton = new QPushButton(tr("Turn Off"), m_setupPage);
    m_turnOffButton->setToolTip(tr("Turn the assistant off and remove the API key from this computer"));
    m_turnOffButton->setObjectName("assistantTurnOffButton");
    m_cancelSetupButton = new QPushButton(tr("Cancel"), m_setupPage);
    m_cancelSetupButton->setObjectName("assistantCancelSetupButton");
    buttonsLayout->addWidget(m_enableButton);
    buttonsLayout->addWidget(m_turnOffButton);
    buttonsLayout->addStretch(1);
    buttonsLayout->addWidget(m_cancelSetupButton);
    layout->addLayout(buttonsLayout);
    layout->addStretch(1);

    connect(m_keyEdit, &QLineEdit::textChanged, this, &PDFAssistantWidget::updateUi);
    connect(m_consentCheck, &QCheckBox::toggled, this, &PDFAssistantWidget::updateUi);
    connect(m_enableButton, &QPushButton::clicked, this, &PDFAssistantWidget::onEnableClicked);
    connect(m_turnOffButton, &QPushButton::clicked, this, &PDFAssistantWidget::onTurnOffClicked);
    connect(m_cancelSetupButton, &QPushButton::clicked, this, [this]() { m_stack->setCurrentWidget(m_chatPage); updateUi(); });

    m_stack->addWidget(m_setupPage);
}

void PDFAssistantWidget::createChatPage()
{
    m_chatPage = new QWidget(m_stack);
    m_chatPage->setObjectName("assistantChatPage");
    QVBoxLayout* layout = new QVBoxLayout(m_chatPage);
    layout->setContentsMargins(0, 0, 0, 0);

    m_privacyLabel = new QLabel(m_chatPage);
    m_privacyLabel->setObjectName("assistantPrivacyLabel");
    m_privacyLabel->setWordWrap(true);
    m_privacyLabel->setText(tr("Questions and the parts of the document, which Claude reads, are sent to Anthropic. Each one is listed below."));
    m_privacyLabel->setStyleSheet(QStringLiteral("QLabel { padding: 4px; border: 1px solid palette(mid); border-radius: 3px; }"));
    layout->addWidget(m_privacyLabel);

    m_transcript = new QTextBrowser(m_chatPage);
    m_transcript->setObjectName("assistantTranscript");
    m_transcript->setOpenLinks(false);
    m_transcript->setOpenExternalLinks(false);
    m_transcript->setPlaceholderText(tr("Ask anything about the open document."));
    connect(m_transcript, &QTextBrowser::anchorClicked, this, &PDFAssistantWidget::onAnchorClicked);
    layout->addWidget(m_transcript, 1);

    QHBoxLayout* quickLayout = new QHBoxLayout();
    m_summarizeButton = new QPushButton(tr("Summarize"), m_chatPage);
    m_summarizeButton->setObjectName("assistantSummarizeButton");
    m_summarizeButton->setToolTip(tr("Summarize the document"));
    m_sheetsButton = new QPushButton(tr("Fixtures"), m_chatPage);
    m_sheetsButton->setObjectName("assistantFixturesButton");
    m_sheetsButton->setToolTip(tr("List the fixture types of the luminaire schedule and where they are used"));
    m_codeCheckButton = new QPushButton(tr("Code Check"), m_chatPage);
    m_codeCheckButton->setObjectName("assistantCodeCheckButton");
    m_codeCheckButton->setToolTip(tr("Check the calculation summary of the photometric plan against the targets stated on the plan"));
    quickLayout->addWidget(m_summarizeButton);
    quickLayout->addWidget(m_sheetsButton);
    quickLayout->addWidget(m_codeCheckButton);
    quickLayout->addStretch(1);
    layout->addLayout(quickLayout);

    connect(m_summarizeButton, &QPushButton::clicked, this, [this]()
    {
        ask(tr("Summarize this document: what it is, the project, the sheets and the most important notes."));
    });
    connect(m_sheetsButton, &QPushButton::clicked, this, [this]()
    {
        ask(tr("List the fixture types of the luminaire schedule (type, description, mounting, lamp/lumens) and on which sheets each type is used. "
               "Include the count of markers, if the fixtures were counted."));
    });
    connect(m_codeCheckButton, &QPushButton::clicked, this, [this]()
    {
        ask(tr("Find the calculation summary (statistics) of the photometric plan and check every area against the targets stated on the plans. "
               "If no targets are stated, ask me for them."));
    });

    m_input = new QPlainTextEdit(m_chatPage);
    m_input->setObjectName("assistantInput");
    m_input->setPlaceholderText(tr("Ask Claude about the document (Enter sends, Shift+Enter a new line)"));
    m_input->setMaximumHeight(fontMetrics().lineSpacing() * 5 + 12);
    m_input->installEventFilter(this);
    layout->addWidget(m_input);

    QHBoxLayout* buttonsLayout = new QHBoxLayout();
    m_sendButton = new QPushButton(tr("Send"), m_chatPage);
    m_sendButton->setObjectName("assistantSendButton");
    m_newChatButton = new QPushButton(tr("New Chat"), m_chatPage);
    m_newChatButton->setObjectName("assistantNewChatButton");
    m_settingsButton = new QPushButton(tr("Settings"), m_chatPage);
    m_settingsButton->setObjectName("assistantSettingsButton");
    m_statusLabel = new QLabel(m_chatPage);
    m_statusLabel->setObjectName("assistantStatusLabel");
    buttonsLayout->addWidget(m_sendButton);
    buttonsLayout->addWidget(m_newChatButton);
    buttonsLayout->addWidget(m_settingsButton);
    buttonsLayout->addStretch(1);
    layout->addLayout(buttonsLayout);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_statusLabel);

    connect(m_sendButton, &QPushButton::clicked, this, &PDFAssistantWidget::onSendClicked);
    connect(m_newChatButton, &QPushButton::clicked, this, &PDFAssistantWidget::onNewChatClicked);
    connect(m_settingsButton, &QPushButton::clicked, this, &PDFAssistantWidget::showSetup);

    m_stack->addWidget(m_chatPage);
}

void PDFAssistantWidget::setDocument(const pdf::PDFModifiedDocument& document, const QString& fileName)
{
    m_document = document.getDocument();
    m_fileName = fileName;
    m_documentChanged = true;

    if (document.hasReset() && !document.hasPreserveUndoRedo())
    {
        // Another document: the conversation was about the previous one
        if (!m_entries.empty())
        {
            m_client->clear();
            m_entries.clear();
            render();
        }
    }

    updateUi();
}

void PDFAssistantWidget::setSettings(const pdf::PDFAssistantSettings& settings)
{
    m_settings = settings;
    m_client->setSettings(m_settings);
    m_stack->setCurrentWidget(m_settings.isReady() ? m_chatPage : m_setupPage);
    updateUi();
}

void PDFAssistantWidget::showSetup()
{
    m_keyEdit->setText(m_settings.apiKey);
    m_modelCombo->setCurrentIndex(qMax(0, m_modelCombo->findData(m_settings.model)));
    m_effortCombo->setCurrentIndex(qMax(0, m_effortCombo->findData(m_settings.effort)));
    m_pageImagesCheck->setChecked(m_settings.allowPageImages);
    m_consentCheck->setChecked(m_settings.contentConsent);
    m_stack->setCurrentWidget(m_setupPage);
    updateUi();
}

void PDFAssistantWidget::onEnableClicked()
{
    m_settings.apiKey = m_keyEdit->text().trimmed();
    m_settings.model = m_modelCombo->currentData().toString();
    m_settings.effort = m_effortCombo->currentData().toString();
    m_settings.allowPageImages = m_pageImagesCheck->isChecked();
    m_settings.contentConsent = m_consentCheck->isChecked();
    m_settings.enabled = true;
    m_settings.save();
    m_client->setSettings(m_settings);

    if (m_settings.isReady())
    {
        m_stack->setCurrentWidget(m_chatPage);
        m_input->setFocus();
    }
    updateUi();
    applySettingsToOtherPanels();
}

void PDFAssistantWidget::onTurnOffClicked()
{
    m_client->stop();
    m_settings.enabled = false;
    m_settings.apiKey.clear();
    m_settings.contentConsent = false;
    m_settings.save();
    m_client->setSettings(m_settings);
    m_keyEdit->clear();
    m_consentCheck->setChecked(false);
    m_stack->setCurrentWidget(m_setupPage);
    updateUi();
    applySettingsToOtherPanels();
}

void PDFAssistantWidget::applySettingsToOtherPanels() const
{
    // Each document in the tabs has its own panel. The key must not stay in use by the
    // other documents, when the user turns the assistant off.
    for (QWidget* widget : QApplication::allWidgets())
    {
        PDFAssistantWidget* panel = qobject_cast<PDFAssistantWidget*>(widget);
        if (!panel || panel == this)
        {
            continue;
        }

        if (!m_settings.isReady())
        {
            panel->m_client->stop();
            panel->m_keyEdit->clear();
            panel->m_consentCheck->setChecked(false);
        }
        panel->setSettings(m_settings);
    }
}

void PDFAssistantWidget::updateUi()
{
    const bool busy = m_client->isBusy();
    const bool ready = m_settings.isReady();

    if (m_enableButton)
    {
        m_enableButton->setEnabled(!m_keyEdit->text().trimmed().isEmpty() && m_consentCheck->isChecked());
        m_turnOffButton->setEnabled(m_settings.enabled || !m_settings.apiKey.isEmpty());
        m_cancelSetupButton->setVisible(ready);
    }

    if (m_sendButton)
    {
        m_sendButton->setText(busy ? tr("Stop") : tr("Send"));
        m_sendButton->setEnabled(ready);
        m_input->setEnabled(ready);
        m_newChatButton->setEnabled(ready && (!m_entries.empty() || busy));
        const bool canAsk = ready && !busy;
        m_summarizeButton->setEnabled(canAsk && m_document);
        m_sheetsButton->setEnabled(canAsk && m_document);
        m_codeCheckButton->setEnabled(canAsk && m_document);
    }

    onUsageChanged();
}

bool PDFAssistantWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress)
    {
        QKeyEvent* keyEvent = static_cast<QKeyEvent*>(event);
        if ((keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) && !keyEvent->modifiers().testFlag(Qt::ShiftModifier))
        {
            if (!m_client->isBusy())
            {
                onSendClicked();
            }
            return true;
        }
    }

    return BaseClass::eventFilter(watched, event);
}

void PDFAssistantWidget::onSendClicked()
{
    if (m_client->isBusy())
    {
        m_client->stop();
        addEntry(EntryType::Information, tr("Stopped."));
        return;
    }

    const QString question = m_input->toPlainText().trimmed();
    if (question.isEmpty())
    {
        return;
    }

    m_input->clear();
    ask(question);
}

void PDFAssistantWidget::ask(const QString& question)
{
    if (!m_settings.isReady() || m_client->isBusy() || question.trimmed().isEmpty())
    {
        return;
    }

    prepareContext();
    addEntry(EntryType::User, question.trimmed());
    m_client->sendMessage(question.trimmed(), createContextNote());
    updateUi();
}

void PDFAssistantWidget::prepareContext()
{
    if (m_documentChanged || !m_client->getContext())
    {
        // The tools work with their own copy of the document
        m_client->setContext(m_document ? std::make_shared<pdf::PDFAssistantToolContext>(m_document, QFileInfo(m_fileName).fileName()) : nullptr);
        m_documentChanged = false;
    }

    if (const std::shared_ptr<pdf::PDFAssistantToolContext>& context = m_client->getContext())
    {
        pdf::PDFInteger currentPage = -1;
        QString selectedText;
        if (m_proxy && m_proxy->getWidget())
        {
            std::vector<pdf::PDFInteger> pages = m_proxy->getWidget()->getDrawWidget()->getCurrentPages();
            if (!pages.empty())
            {
                currentPage = pages.front();
            }

            if (pdf::PDFToolManager* toolManager = m_proxy->getWidget()->getToolManager())
            {
                if (pdf::PDFSelectTextTool* selectTextTool = toolManager->getSelectTextTool())
                {
                    selectedText = selectTextTool->getSelectedText();
                }
            }
        }
        context->setCurrentPageIndex(currentPage);
        context->setSelectedText(selectedText.left(8000));
    }

    pdf::PDFAssistantTools tools = pdf::PDFAssistantDocumentTools::createTools();
    tools.push_back(createShowOnPageTool());
    if (m_toolsProvider)
    {
        pdf::PDFAssistantTools pluginTools = m_toolsProvider();
        for (pdf::PDFAssistantTool& tool : pluginTools)
        {
            const bool exists = std::any_of(tools.cbegin(), tools.cend(), [&tool](const pdf::PDFAssistantTool& existing) { return existing.name == tool.name; });
            if (!exists)
            {
                tools.push_back(std::move(tool));
            }
        }
    }
    m_client->setTools(std::move(tools));
}

QString PDFAssistantWidget::createContextNote() const
{
    const std::shared_ptr<pdf::PDFAssistantToolContext>& context = m_client->getContext();
    if (!context || !context->getDocument())
    {
        return QStringLiteral("[Application state: no document is open.]");
    }

    QStringList lines;
    lines << QStringLiteral("[Application state: document %1 is open, %2 pages.").arg(context->getFileName().isEmpty() ? QStringLiteral("(not saved)") : context->getFileName()).arg(context->getPageCount());
    if (context->getCurrentPageIndex() >= 0)
    {
        lines << QStringLiteral("The user is looking at page %1 (%2).").arg(context->getCurrentPageIndex() + 1).arg(context->getSheetName(context->getCurrentPageIndex()));
    }
    if (!context->getSelectedText().isEmpty())
    {
        lines << QStringLiteral("Text selected by the user: \"%1\"").arg(context->getSelectedText().left(4000));
    }
    lines.last() += QStringLiteral("]");
    return lines.join(' ');
}

pdf::PDFAssistantTool PDFAssistantWidget::createShowOnPageTool()
{
    QJsonObject properties;
    properties["page"] = pdf::PDFAssistantDocumentTools::getPageSchema(QStringLiteral("1-based page number"));
    properties["region"] = pdf::PDFAssistantDocumentTools::getRegionSchema(QStringLiteral("Optional place to zoom to, the whole page when omitted"));

    QJsonObject schema;
    schema["type"] = "object";
    schema["properties"] = properties;
    schema["required"] = QJsonArray({ QStringLiteral("page") });
    schema["additionalProperties"] = false;

    pdf::PDFAssistantTool tool;
    tool.name = QStringLiteral("show_on_page");
    tool.description = QStringLiteral("Shows a page, or zooms to a place on a page, in the window of the application. Nothing is sent.");
    tool.inputSchema = schema;
    tool.mainThread = true;

    QPointer<PDFAssistantWidget> widget(this);
    tool.handler = [widget](pdf::PDFAssistantToolContext& context, const QJsonObject& input) -> pdf::PDFAssistantToolResult
    {
        QString errorMessage;
        const pdf::PDFInteger pageIndex = pdf::PDFAssistantDocumentTools::getPageIndex(context, input, &errorMessage);
        QRectF region;
        if (pageIndex < 0 || !pdf::PDFAssistantDocumentTools::getRegion(input, &region, &errorMessage))
        {
            return pdf::PDFAssistantToolResult::createError(errorMessage);
        }

        QUrl url;
        url.setScheme(QStringLiteral("page"));
        url.setPath(QString::number(pageIndex + 1));
        if (region != QRectF(0.0, 0.0, 1.0, 1.0))
        {
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("region"), QStringLiteral("%1,%2,%3,%4").arg(region.left()).arg(region.top()).arg(region.right()).arg(region.bottom()));
            url.setQuery(query);
        }

        if (!widget || !widget->openLink(url))
        {
            return pdf::PDFAssistantToolResult::createError(QStringLiteral("The page can't be shown."));
        }

        pdf::PDFAssistantToolResult result;
        result.text = QStringLiteral("Page %1 is shown to the user.").arg(pageIndex + 1);
        result.activity = PDFAssistantWidget::tr("Showed %1").arg(pdf::PDFAssistantDocumentTools::formatPage(context, pageIndex));
        return result;
    };

    return tool;
}

bool PDFAssistantWidget::openLink(const QUrl& url)
{
    if (url.scheme() != QLatin1String("page") || !m_proxy || !m_document)
    {
        return false;
    }

    bool ok = false;
    const pdf::PDFInteger pageIndex = url.path().toLongLong(&ok) - 1;
    const pdf::PDFCatalog* catalog = m_document->getCatalog();
    if (!ok || pageIndex < 0 || pageIndex >= pdf::PDFInteger(catalog->getPageCount()))
    {
        return false;
    }

    const QStringList region = QUrlQuery(url).queryItemValue(QStringLiteral("region")).split(',', Qt::SkipEmptyParts);
    if (region.size() == 4)
    {
        QJsonObject input;
        input["region"] = QJsonArray({ region[0].toDouble(), region[1].toDouble(), region[2].toDouble(), region[3].toDouble() });
        QRectF viewRegion;
        if (pdf::PDFAssistantDocumentTools::getRegion(input, &viewRegion, nullptr))
        {
            // Some space around the place, so the user sees, where it is on the sheet
            const QPointF center = viewRegion.center();
            const qreal width = qMax(viewRegion.width() + 0.04, 0.2);
            const qreal height = qMax(viewRegion.height() + 0.04, 0.2);
            viewRegion = QRectF(center.x() - width * 0.5, center.y() - height * 0.5, width, height);
            viewRegion = viewRegion.intersected(QRectF(0.0, 0.0, 1.0, 1.0));
            const pdf::PDFPage* page = catalog->getPage(pageIndex);
            const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
            const pdf::PageRotation rotation = page->getPageRotation();
            const QRectF rotatedBox = pdf::PDFPage::getRotatedBox(cropBox, rotation);
            const QTransform matrix = pdf::PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, QRectF(0.0, 0.0, 1.0, 1.0), rotation);
            const QRectF pageRect = matrix.inverted().mapRect(viewRegion);
            m_proxy->goToDestination(pdf::PDFDestination::createFitR(page->getPageReference(), pageRect.left(), pageRect.bottom(), pageRect.right(), pageRect.top()));
            return true;
        }
    }

    m_proxy->goToPage(pageIndex);
    return true;
}

void PDFAssistantWidget::onAnchorClicked(const QUrl& url)
{
    if (url.scheme() == QLatin1String("page"))
    {
        openLink(url);
    }
    else if (url.scheme() == QLatin1String("https") || url.scheme() == QLatin1String("http"))
    {
        // The address is written by the model, which has read the document
        QMessageBox messageBox(QMessageBox::Question, tr("Open Link"), tr("Open this address in the browser?\n\n%1").arg(url.toDisplayString(QUrl::FullyEncoded)),
                               QMessageBox::Yes | QMessageBox::No, this);
        messageBox.setTextFormat(Qt::PlainText);
        messageBox.setDefaultButton(QMessageBox::No);
        if (messageBox.exec() == QMessageBox::Yes)
        {
            QDesktopServices::openUrl(url);
        }
    }
}

void PDFAssistantWidget::onNewChatClicked()
{
    m_client->clear();
    m_entries.clear();
    render();
    updateUi();
}

void PDFAssistantWidget::onAssistantMessageStarted()
{
    if (m_entries.empty() || m_entries.back().type != EntryType::Assistant)
    {
        addEntry(EntryType::Assistant, QString());
    }
}

void PDFAssistantWidget::onTextReceived(const QString& text)
{
    if (m_entries.empty() || m_entries.back().type != EntryType::Assistant)
    {
        addEntry(EntryType::Assistant, QString());
    }

    m_entries.back().text += text;
    scheduleRender();
}

void PDFAssistantWidget::onToolActivity(const QString& activity, bool error)
{
    // Empty answer before the use of the tools is not shown
    if (!m_entries.empty() && m_entries.back().type == EntryType::Assistant && m_entries.back().text.trimmed().isEmpty())
    {
        m_entries.pop_back();
    }

    addEntry(error ? EntryType::Error : EntryType::Activity, activity);
}

void PDFAssistantWidget::onFinished()
{
    if (!m_entries.empty() && m_entries.back().type == EntryType::Assistant && m_entries.back().text.trimmed().isEmpty())
    {
        m_entries.pop_back();
    }

    render();
    updateUi();
}

void PDFAssistantWidget::onErrorOccurred(const QString& message)
{
    if (!m_entries.empty() && m_entries.back().type == EntryType::Assistant && m_entries.back().text.trimmed().isEmpty())
    {
        m_entries.pop_back();
    }

    addEntry(EntryType::Error, message);
    updateUi();
}

void PDFAssistantWidget::onUsageChanged()
{
    if (!m_statusLabel)
    {
        return;
    }

    const pdf::PDFAssistantModel* model = pdf::PDFAssistantSettings::findModel(m_settings.model);
    const QString modelName = model ? model->name : m_settings.model;
    if (!m_settings.isReady())
    {
        m_statusLabel->setText(tr("Off"));
        return;
    }

    const pdf::PDFAssistantClient::Usage& usage = m_client->getUsage();
    if (m_client->isBusy())
    {
        m_statusLabel->setText(tr("%1 is working...").arg(modelName));
    }
    else if (usage.requests == 0)
    {
        m_statusLabel->setText(modelName);
    }
    else
    {
        const qint64 inputTokens = usage.inputTokens + usage.cacheReadTokens + usage.cacheWriteTokens;
        m_statusLabel->setText(tr("%1 | %2k in, %3k out | about $%4 this chat").arg(modelName)
                                   .arg(inputTokens / 1000.0, 0, 'f', 1).arg(usage.outputTokens / 1000.0, 0, 'f', 1)
                                   .arg(usage.getCost(m_settings.model), 0, 'f', 2));
    }
    m_statusLabel->setToolTip(tr("Estimate of the cost from the list prices. The bill of your Anthropic account is the real cost."));
}

void PDFAssistantWidget::addEntry(EntryType type, const QString& text)
{
    Entry entry;
    entry.type = type;
    entry.text = text;
    m_entries.push_back(std::move(entry));
    render();
}

void PDFAssistantWidget::scheduleRender()
{
    if (!m_renderTimer->isActive())
    {
        m_renderTimer->start();
    }
}

QString PDFAssistantWidget::getTranscript() const
{
    QStringList parts;
    bool assistantHeaderShown = false;
    for (const Entry& entry : m_entries)
    {
        switch (entry.type)
        {
            case EntryType::User:
                parts << tr("**You:** %1").arg(entry.text);
                assistantHeaderShown = false;
                break;
            case EntryType::Assistant:
                if (!entry.text.trimmed().isEmpty())
                {
                    // One header for the whole answer, also when the answer continues after the tools
                    parts << (assistantHeaderShown ? entry.text : tr("**Claude:**") + QStringLiteral("\n\n") + entry.text);
                    assistantHeaderShown = true;
                }
                break;
            case EntryType::Activity:
                parts << QStringLiteral("*%1 %2*").arg(QChar(0x2192), PDFSafeMarkdown::escape(entry.text));
                break;
            case EntryType::Error:
                parts << QStringLiteral("**%1 %2**").arg(QChar(0x26A0), PDFSafeMarkdown::escape(entry.text));
                break;
            case EntryType::Information:
                parts << QStringLiteral("*%1*").arg(PDFSafeMarkdown::escape(entry.text));
                break;
        }
    }

    if (m_client->isBusy() && (m_entries.empty() || m_entries.back().type != EntryType::Assistant || m_entries.back().text.trimmed().isEmpty()))
    {
        parts << tr("*Claude is thinking...*");
    }

    return parts.join(QStringLiteral("\n\n"));
}

void PDFAssistantWidget::render()
{
    m_renderTimer->stop();

    QScrollBar* scrollBar = m_transcript->verticalScrollBar();
    const bool atBottom = scrollBar->value() >= scrollBar->maximum() - 4;
    PDFSafeMarkdown::setMarkdown(m_transcript->document(), getTranscript());
    if (atBottom)
    {
        scrollBar->setValue(scrollBar->maximum());
    }
}

}   // namespace pdfviewer
