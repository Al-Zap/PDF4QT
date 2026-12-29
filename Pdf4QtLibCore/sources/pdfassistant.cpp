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
#include "pdfcms.h"
#include "pdfconstants.h"
#include "pdfcolorspaces.h"
#include "pdffont.h"
#include "pdfmarkupslist.h"
#include "pdfoptionalcontent.h"
#include "pdfpainter.h"
#include "pdfrenderer.h"
#include "pdftextlayoutgenerator.h"

#include <QBuffer>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QUrl>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <dpapi.h>
#endif

#include <algorithm>
#include <cmath>

namespace pdf
{

/// Helpers of the assistant, which are not a part of its interface
class PDFAssistantHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAssistantHelper)

public:
    PDFAssistantHelper() = delete;

    static QJsonObject createSchema(const QJsonObject& properties, const QStringList& required = QStringList())
    {
        QJsonObject schema;
        schema["type"] = "object";
        schema["properties"] = properties;
        if (!required.isEmpty())
        {
            schema["required"] = QJsonArray::fromStringList(required);
        }
        schema["additionalProperties"] = false;
        return schema;
    }

    static QJsonObject createProperty(const QString& type, const QString& description)
    {
        QJsonObject property;
        property["type"] = type;
        property["description"] = description;
        return property;
    }

    static QString limitText(QString text, bool* truncated = nullptr)
    {
        if (text.size() > PDFAssistantDocumentTools::MAXIMAL_TEXT_LENGTH)
        {
            text.truncate(PDFAssistantDocumentTools::MAXIMAL_TEXT_LENGTH);
            text += QLatin1String("\n[... truncated, ask for a smaller region or fewer pages ...]");
            if (truncated)
            {
                *truncated = true;
            }
        }
        return text;
    }

    static QString formatPages(PDFInteger count)
    {
        return count == 1 ? tr("1 page") : tr("%1 pages").arg(count);
    }

    static QString formatInches(PDFReal points)
    {
        return QString::number(points / 72.0, 'f', 1);
    }

    /// Text of the line (spaces inserted into the gaps between the characters)
    static QString getLineText(const PDFTextLine& line)
    {
        QString text;
        const TextCharacters& characters = line.getCharacters();
        text.reserve(int(characters.size()) + 8);
        for (size_t i = 0; i < characters.size(); ++i)
        {
            const TextCharacter& character = characters[i];
            if (i > 0 && !character.character.isSpace())
            {
                const TextCharacter& previous = characters[i - 1];
                if (!previous.character.isSpace() && QLineF(previous.position, character.position).length() > previous.advance * 1.2)
                {
                    text += QChar(' ');
                }
            }
            text += character.character;
        }
        return PDFTextFlow::expandLigatures(text.simplified());
    }

    static QByteArray toPng(const QImage& image)
    {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        return data;
    }

    static PDFAssistantToolResult getDocumentInfo(PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult getPageText(PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult searchText(PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult viewPage(PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult listMarkups(PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult getTakeoffSummary(PDFAssistantToolContext& context, const QJsonObject& input);

    static std::vector<int>& getRetryDelays()
    {
        static std::vector<int> delays = { 1000, 3000, 8000 };
        return delays;
    }
};

bool PDFAssistantSettings::isReady() const
{
    return enabled && contentConsent && !apiKey.trimmed().isEmpty() && !model.isEmpty();
}

PDFAssistantSettings PDFAssistantSettings::load()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    return load(settings);
}

PDFAssistantSettings PDFAssistantSettings::load(QSettings& settings)
{
    PDFAssistantSettings result;
    settings.beginGroup("Assistant");
    result.enabled = settings.value("enabled", result.enabled).toBool();
    result.contentConsent = settings.value("contentConsent", result.contentConsent).toBool();
    result.allowPageImages = settings.value("allowPageImages", result.allowPageImages).toBool();
    result.apiKey = unprotectKey(settings.value("apiKey").toString());
    result.model = settings.value("model", result.model).toString();
    result.effort = settings.value("effort", result.effort).toString();
    result.baseUrl = settings.value("baseUrl", result.baseUrl).toString();
    settings.endGroup();

    if (!findModel(result.model))
    {
        result.model = getModels().front().id;
    }

    return result;
}

void PDFAssistantSettings::save() const
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    save(settings);
}

void PDFAssistantSettings::save(QSettings& settings) const
{
    settings.beginGroup("Assistant");
    settings.setValue("enabled", enabled);
    settings.setValue("contentConsent", contentConsent);
    settings.setValue("allowPageImages", allowPageImages);
    settings.setValue("apiKey", protectKey(apiKey.trimmed()));
    settings.setValue("model", model);
    settings.setValue("effort", effort);
    if (baseUrl != PDFAssistantSettings().baseUrl)
    {
        settings.setValue("baseUrl", baseUrl);
    }
    else
    {
        settings.remove("baseUrl");
    }
    settings.endGroup();
}

std::vector<PDFAssistantModel> PDFAssistantSettings::getModels()
{
    std::vector<PDFAssistantModel> models;
    models.push_back({ QStringLiteral("claude-opus-5-5"), QStringLiteral("Claude Opus 5.5"), 4.0, 20.0, 0.20, true });
    models.push_back({ QStringLiteral("claude-sonnet-5-5"), QStringLiteral("Claude Sonnet 5.5"), 2.0, 10.0, 0.10, true });
    models.push_back({ QStringLiteral("claude-haiku-5-5"), QStringLiteral("Claude Haiku 5.5"), 0.10, 0.50, 0.01, false });
    return models;
}

const PDFAssistantModel* PDFAssistantSettings::findModel(const QString& id)
{
    static const std::vector<PDFAssistantModel> models = getModels();
    auto it = std::find_if(models.cbegin(), models.cend(), [&id](const PDFAssistantModel& model) { return model.id == id; });
    return it != models.cend() ? &*it : nullptr;
}

QString PDFAssistantSettings::protectKey(const QString& key)
{
    if (key.isEmpty())
    {
        return QString();
    }

#ifdef Q_OS_WIN
    QByteArray data = key.toUtf8();
    DATA_BLOB input = { DWORD(data.size()), reinterpret_cast<BYTE*>(data.data()) };
    DATA_BLOB output = { 0, nullptr };
    if (CryptProtectData(&input, L"PDF4QT Assistant", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
    {
        QByteArray protectedData(reinterpret_cast<const char*>(output.pbData), int(output.cbData));
        LocalFree(output.pbData);
        return QStringLiteral("dpapi:") + QString::fromLatin1(protectedData.toBase64());
    }
#endif

    return QStringLiteral("plain:") + key;
}

QString PDFAssistantSettings::unprotectKey(const QString& storedKey)
{
    if (storedKey.startsWith(QLatin1String("plain:")))
    {
        return storedKey.mid(6);
    }

#ifdef Q_OS_WIN
    if (storedKey.startsWith(QLatin1String("dpapi:")))
    {
        QByteArray data = QByteArray::fromBase64(storedKey.mid(6).toLatin1());
        DATA_BLOB input = { DWORD(data.size()), reinterpret_cast<BYTE*>(data.data()) };
        DATA_BLOB output = { 0, nullptr };
        if (CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output))
        {
            QString key = QString::fromUtf8(reinterpret_cast<const char*>(output.pbData), int(output.cbData));
            LocalFree(output.pbData);
            return key;
        }
    }
#endif

    return QString();
}

PDFAssistantToolContext::PDFAssistantToolContext(const PDFDocument* document, const QString& fileName) :
    m_document(document ? std::make_unique<PDFDocument>(*document) : nullptr),
    m_fileName(fileName),
    m_fontCache(std::make_unique<PDFFontCache>(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT)),
    m_iccProfileCache(std::make_unique<PDFICCProfileCache>())
{
    if (m_document)
    {
        m_optionalContentActivity = std::make_unique<PDFOptionalContentActivity>(m_document.get(), OCUsage::View, nullptr);
        PDFModifiedDocument modifiedDocument(m_document.get(), m_optionalContentActivity.get());
        m_fontCache->setDocument(modifiedDocument);
        m_iccProfileCache->setDocument(modifiedDocument);
    }
}

PDFAssistantToolContext::~PDFAssistantToolContext() = default;

PDFInteger PDFAssistantToolContext::getPageCount() const
{
    return m_document ? PDFInteger(m_document->getCatalog()->getPageCount()) : 0;
}

QString PDFAssistantToolContext::getSheetName(PDFInteger pageIndex) const
{
    if (m_sheetNames.isEmpty() && m_document)
    {
        m_sheetNames = PDFMarkupsList::getSheetNames(m_document.get());
    }

    if (pageIndex >= 0 && pageIndex < m_sheetNames.size())
    {
        return m_sheetNames[pageIndex];
    }

    return PDFAssistantHelper::tr("Page %1").arg(pageIndex + 1);
}

const PDFTextLayout& PDFAssistantToolContext::getTextLayout(PDFInteger pageIndex)
{
    auto it = m_textLayouts.find(pageIndex);
    if (it != m_textLayouts.end())
    {
        m_textLayoutOrder.erase(std::remove(m_textLayoutOrder.begin(), m_textLayoutOrder.end(), pageIndex), m_textLayoutOrder.end());
        m_textLayoutOrder.push_back(pageIndex);
        return it->second;
    }

    PDFTextLayout layout;
    const PDFPage* page = (m_document && pageIndex >= 0 && pageIndex < getPageCount()) ? m_document->getCatalog()->getPage(pageIndex) : nullptr;
    if (page)
    {
        PDFCMSGeneric cms;
        PDFMeshQualitySettings meshQualitySettings;
        PDFTextLayoutGenerator generator(PDFRenderer::IgnoreOptionalContent, page, m_document.get(), m_fontCache.get(), m_iccProfileCache.get(), &cms,
                                         m_optionalContentActivity.get(), QTransform(), meshQualitySettings);
        generator.processContents();
        layout = generator.createTextLayout();
    }

    while (m_textLayoutOrder.size() >= MAXIMAL_CACHED_LAYOUTS)
    {
        m_textLayouts.erase(m_textLayoutOrder.front());
        m_textLayoutOrder.erase(m_textLayoutOrder.begin());
    }

    m_textLayoutOrder.push_back(pageIndex);
    return m_textLayouts.emplace(pageIndex, std::move(layout)).first->second;
}

QTransform PDFAssistantToolContext::getPageToViewMatrix(PDFInteger pageIndex) const
{
    const PDFPage* page = (m_document && pageIndex >= 0 && pageIndex < getPageCount()) ? m_document->getCatalog()->getPage(pageIndex) : nullptr;
    if (!page)
    {
        return QTransform();
    }

    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    const PageRotation rotation = page->getPageRotation();
    const QRectF rotatedBox = PDFPage::getRotatedBox(cropBox, rotation);
    return PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, QRectF(0.0, 0.0, 1.0, 1.0), rotation);
}

QRectF PDFAssistantToolContext::toView(PDFInteger pageIndex, const QRectF& pageRect) const
{
    return getPageToViewMatrix(pageIndex).mapRect(pageRect);
}

QPolygonF PDFAssistantToolContext::toPage(PDFInteger pageIndex, const QRectF& viewRect) const
{
    return getPageToViewMatrix(pageIndex).inverted().map(QPolygonF(viewRect));
}

QSizeF PDFAssistantToolContext::getDisplayedPageSize(PDFInteger pageIndex) const
{
    const PDFPage* page = (m_document && pageIndex >= 0 && pageIndex < getPageCount()) ? m_document->getCatalog()->getPage(pageIndex) : nullptr;
    if (!page)
    {
        return QSizeF();
    }

    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    return PDFPage::getRotatedBox(cropBox, page->getPageRotation()).size() * page->getUserUnit();
}

QImage PDFAssistantToolContext::renderPage(PDFInteger pageIndex, const QRectF& viewRegion, int maximalLongEdge, int maximalTiles, QString* errorMessage)
{
    const PDFPage* page = (m_document && pageIndex >= 0 && pageIndex < getPageCount()) ? m_document->getCatalog()->getPage(pageIndex) : nullptr;
    const QRectF region = viewRegion.normalized().intersected(QRectF(0.0, 0.0, 1.0, 1.0));
    if (!page || region.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = PDFAssistantHelper::tr("The page or the region is not valid.");
        }
        return QImage();
    }

    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    const PageRotation rotation = page->getPageRotation();
    const QRectF rotatedBox = PDFPage::getRotatedBox(cropBox, rotation);

    // Size of the region in points, the image has the largest size within the limits
    const QSizeF regionSize(rotatedBox.width() * region.width(), rotatedBox.height() * region.height());
    PDFReal scale = std::min(PDFReal(maximalLongEdge) / std::max(regionSize.width(), regionSize.height()), 600.0 / 72.0);
    auto tiles = [&regionSize](PDFReal s)
    {
        return std::ceil(regionSize.width() * s / 28.0) * std::ceil(regionSize.height() * s / 28.0);
    };
    while (scale > 0.01 && tiles(scale) > maximalTiles)
    {
        scale *= 0.97;
    }

    const QSize imageSize(qMax(1, int(regionSize.width() * scale)), qMax(1, int(regionSize.height() * scale)));
    QImage image(imageSize, QImage::Format_RGB32);
    if (image.isNull())
    {
        if (errorMessage)
        {
            *errorMessage = PDFAssistantHelper::tr("Not enough memory to render the page.");
        }
        return QImage();
    }
    image.fill(Qt::white);

    // Whole page in the coordinates of the image, the image shows the region
    const QSizeF pageImageSize(rotatedBox.width() * scale, rotatedBox.height() * scale);
    const QRectF pageImageRect(-region.left() * pageImageSize.width(), -region.top() * pageImageSize.height(), pageImageSize.width(), pageImageSize.height());
    const QTransform matrix = PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, pageImageRect, rotation);

    PDFCMSGeneric cms;
    PDFMeshQualitySettings meshQualitySettings;
    const PDFRenderer::Features features = PDFRenderer::getDefaultFeatures();

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    {
        PDFFontCacheShrinkGuard guard(m_fontCache.get(), this);
        PDFPainter processor(&painter, features, matrix, page, m_document.get(), m_fontCache.get(), m_iccProfileCache.get(), &cms, m_optionalContentActivity.get(), meshQualitySettings);
        processor.processContents();
    }
    painter.end();

    return image;
}

PDFAssistantToolResult PDFAssistantToolResult::createError(const QString& message)
{
    PDFAssistantToolResult result;
    result.text = message;
    result.error = true;
    return result;
}

QJsonObject PDFAssistantTool::toJson() const
{
    QJsonObject object;
    object["name"] = name;
    object["description"] = description;
    object["input_schema"] = inputSchema;
    object["eager_input_streaming"] = true;
    return object;
}

PDFAssistantTools PDFAssistantDocumentTools::createTools()
{
    using Helper = PDFAssistantHelper;

    PDFAssistantTools tools;

    {
        PDFAssistantTool tool;
        tool.name = QStringLiteral("get_document_info");
        tool.description = QStringLiteral("Returns the file name, the document properties, the page count, the page currently displayed, the text selected by the user, "
                                          "and for every page its sheet name (page label or bookmark) and its size in inches. Use it first to find the sheets of a plan set.");
        tool.inputSchema = Helper::createSchema(QJsonObject());
        tool.handler = &Helper::getDocumentInfo;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["page"] = getPageSchema(QStringLiteral("1-based page number"));
        properties["region"] = getRegionSchema(QStringLiteral("Optional part of the page, the whole page when omitted"));
        properties["with_positions"] = Helper::createProperty(QStringLiteral("boolean"), QStringLiteral("Add the region of every line [left, top, right, bottom]"));

        PDFAssistantTool tool;
        tool.name = QStringLiteral("get_page_text");
        tool.description = QStringLiteral("Returns the text of a page (or of a region of it) line by line in the reading order. "
                                          "Scanned pages and drawings converted to lines have no text, look at them with view_page.");
        tool.inputSchema = Helper::createSchema(properties, { QStringLiteral("page") });
        tool.handler = &Helper::getPageText;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["query"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("Text to find (or a regular expression, when regex is true)"));
        properties["regex"] = Helper::createProperty(QStringLiteral("boolean"), QStringLiteral("The query is a regular expression (Perl syntax)"));
        properties["case_sensitive"] = Helper::createProperty(QStringLiteral("boolean"), QStringLiteral("Match the case of the letters (default false)"));
        properties["first_page"] = getPageSchema(QStringLiteral("First page searched (default 1)"));
        properties["last_page"] = getPageSchema(QStringLiteral("Last page searched (default the last page)"));
        properties["max_results"] = Helper::createProperty(QStringLiteral("integer"), QStringLiteral("Maximal count of the returned lines (default 100, at most 500)"));

        PDFAssistantTool tool;
        tool.name = QStringLiteral("search_text");
        tool.description = QStringLiteral("Finds text on the pages. Returns the matching lines with the page, the sheet name, the region of the line and the total count of the matches. "
                                          "Use it to find fixture tags, notes, sheet references or values on the sheets.");
        tool.inputSchema = Helper::createSchema(properties, { QStringLiteral("query") });
        tool.handler = &Helper::searchText;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["page"] = getPageSchema(QStringLiteral("1-based page number"));
        properties["region"] = getRegionSchema(QStringLiteral("Optional part of the page to zoom in, the whole page when omitted. "
                                                              "Large sheets need a zoom to read small text: a quarter of an ARCH D sheet is readable."));

        PDFAssistantTool tool;
        tool.name = QStringLiteral("view_page");
        tool.description = QStringLiteral("Returns an image of a page or of a region of it (the drawing as it is printed, markups are not drawn). "
                                          "Use it for drawings, symbols, scanned pages and to check the layout. The pixel (x, y) of the image is the point "
                                          "(left + x / width * (right - left), top + y / height * (bottom - top)) of the page.");
        tool.inputSchema = Helper::createSchema(properties, { QStringLiteral("page") });
        tool.handler = &Helper::viewPage;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["page"] = getPageSchema(QStringLiteral("Optional page, all pages when omitted"));
        properties["kind"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("Optional kind: Count, Length, Area, Cloud, Note, Text Box, Arrow, Line, Shape, Stamp, Highlight, Ink"));
        properties["text"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("Optional text, which the subject or the comment must contain"));

        PDFAssistantTool tool;
        tool.name = QStringLiteral("list_markups");
        tool.description = QStringLiteral("Lists the markups of the document (comments, clouds, count markers of the fixture count with their fixture type, "
                                          "length and area measurements with values and scale, stamps) with their id, page, sheet, status, author and region. "
                                          "Count markers placed by the fixture count are the takeoff of the user.");
        tool.inputSchema = Helper::createSchema(properties);
        tool.handler = &Helper::listMarkups;
        tools.push_back(std::move(tool));
    }

    {
        PDFAssistantTool tool;
        tool.name = QStringLiteral("get_takeoff_summary");
        tool.description = QStringLiteral("Returns the takeoff summary of the markups: counts per fixture type or subject, total lengths and areas per subject and unit, "
                                          "and the counts of the review status. The same table as the Markups List of the application.");
        tool.inputSchema = Helper::createSchema(QJsonObject());
        tool.handler = &Helper::getTakeoffSummary;
        tools.push_back(std::move(tool));
    }

    return tools;
}

PDFInteger PDFAssistantDocumentTools::getPageIndex(const PDFAssistantToolContext& context, const QJsonObject& input, QString* errorMessage, const QString& key)
{
    const QJsonValue value = input.value(key);
    const int page = value.isString() ? value.toString().toInt() : value.toInt(0);
    if (page < 1 || page > context.getPageCount())
    {
        if (errorMessage)
        {
            *errorMessage = PDFAssistantHelper::tr("Page %1 doesn't exist, the document has %2 pages.").arg(value.isUndefined() ? QStringLiteral("?") : value.toVariant().toString()).arg(context.getPageCount());
        }
        return -1;
    }

    return page - 1;
}

bool PDFAssistantDocumentTools::getRegion(const QJsonObject& input, QRectF* region, QString* errorMessage, const QString& key)
{
    *region = QRectF(0.0, 0.0, 1.0, 1.0);

    const QJsonValue value = input.value(key);
    if (value.isUndefined() || value.isNull())
    {
        return true;
    }

    const QJsonArray array = value.toArray();
    if (array.size() != 4)
    {
        if (errorMessage)
        {
            *errorMessage = PDFAssistantHelper::tr("The region must be an array [left, top, right, bottom] of fractions of the page from 0 to 1.");
        }
        return false;
    }

    const PDFReal left = qBound(0.0, array[0].toDouble(), 1.0);
    const PDFReal top = qBound(0.0, array[1].toDouble(), 1.0);
    const PDFReal right = qBound(0.0, array[2].toDouble(), 1.0);
    const PDFReal bottom = qBound(0.0, array[3].toDouble(), 1.0);
    const QRectF rect = QRectF(QPointF(left, top), QPointF(right, bottom)).normalized();
    if (rect.width() < 1e-4 || rect.height() < 1e-4)
    {
        if (errorMessage)
        {
            *errorMessage = PDFAssistantHelper::tr("The region is empty.");
        }
        return false;
    }

    *region = rect;
    return true;
}

bool PDFAssistantDocumentTools::getPoints(const QJsonObject& input, std::vector<QPointF>* points, int minimalCount, QString* errorMessage, const QString& key)
{
    points->clear();

    const QJsonArray array = input.value(key).toArray();
    for (const QJsonValue& value : array)
    {
        const QJsonArray pointArray = value.toArray();
        if (pointArray.size() != 2 || !pointArray[0].isDouble() || !pointArray[1].isDouble())
        {
            if (errorMessage)
            {
                *errorMessage = PDFAssistantHelper::tr("Each point must be an array [x, y] of fractions of the page from 0 to 1.");
            }
            points->clear();
            return false;
        }

        points->emplace_back(qBound(0.0, pointArray[0].toDouble(), 1.0), qBound(0.0, pointArray[1].toDouble(), 1.0));
    }

    if (int(points->size()) < minimalCount)
    {
        if (errorMessage)
        {
            *errorMessage = PDFAssistantHelper::tr("At least %1 points are needed.").arg(minimalCount);
        }
        points->clear();
        return false;
    }

    return true;
}

QJsonObject PDFAssistantDocumentTools::getPointsSchema(const QString& description)
{
    QJsonObject point;
    point["type"] = "array";
    point["items"] = QJsonObject({ { "type", "number" } });
    point["minItems"] = 2;
    point["maxItems"] = 2;

    QJsonObject schema;
    schema["type"] = "array";
    schema["items"] = point;
    schema["description"] = description;
    return schema;
}

QJsonObject PDFAssistantDocumentTools::createSchema(const QJsonObject& properties, const QStringList& required)
{
    return PDFAssistantHelper::createSchema(properties, required);
}

QJsonObject PDFAssistantDocumentTools::createProperty(const QString& type, const QString& description)
{
    return PDFAssistantHelper::createProperty(type, description);
}

QJsonObject PDFAssistantDocumentTools::getPageSchema(const QString& description)
{
    return PDFAssistantHelper::createProperty(QStringLiteral("integer"), description);
}

QJsonObject PDFAssistantDocumentTools::getRegionSchema(const QString& description)
{
    QJsonObject property;
    property["type"] = "array";
    property["description"] = description + QStringLiteral(". Array [left, top, right, bottom] of fractions of the displayed page, (0, 0) is the top left corner.");
    QJsonObject items;
    items["type"] = "number";
    property["items"] = items;
    property["minItems"] = 4;
    property["maxItems"] = 4;
    return property;
}

QString PDFAssistantDocumentTools::formatRegion(const QRectF& region)
{
    return QStringLiteral("[%1, %2, %3, %4]").arg(region.left(), 0, 'f', 3).arg(region.top(), 0, 'f', 3).arg(region.right(), 0, 'f', 3).arg(region.bottom(), 0, 'f', 3);
}

QString PDFAssistantDocumentTools::formatPage(const PDFAssistantToolContext& context, PDFInteger pageIndex)
{
    const QString sheet = context.getSheetName(pageIndex);
    const QString page = PDFAssistantHelper::tr("page %1").arg(pageIndex + 1);
    if (sheet.isEmpty() || sheet.compare(page, Qt::CaseInsensitive) == 0)
    {
        return page;
    }
    return QStringLiteral("%1 (%2)").arg(page, sheet);
}

QStringList PDFAssistantDocumentTools::getLines(const PDFTextLayout& layout, const QPolygonF& pageRegion, std::vector<QRectF>* lineRects)
{
    QStringList lines;
    const bool wholePage = pageRegion.isEmpty();
    for (const PDFTextBlock& block : layout.getTextBlocks())
    {
        for (const PDFTextLine& line : block.getLines())
        {
            const QRectF rect = line.getBoundingBox().boundingRect();
            if (!wholePage && !pageRegion.containsPoint(rect.center(), Qt::OddEvenFill))
            {
                continue;
            }

            const QString text = PDFAssistantHelper::getLineText(line);
            if (text.isEmpty())
            {
                continue;
            }

            lines << text;
            if (lineRects)
            {
                lineRects->push_back(rect);
            }
        }
    }
    return lines;
}

PDFAssistantToolResult PDFAssistantHelper::getDocumentInfo(PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(input);

    const PDFDocument* document = context.getDocument();
    if (!document)
    {
        return PDFAssistantToolResult::createError(tr("No document is open."));
    }

    QStringList lines;
    lines << QStringLiteral("File: %1").arg(context.getFileName().isEmpty() ? tr("(not saved)") : context.getFileName());
    const PDFDocumentInfo* info = document->getInfo();
    auto addInfo = [&lines](const QString& name, const QString& value)
    {
        if (!value.trimmed().isEmpty())
        {
            lines << QStringLiteral("%1: %2").arg(name, value.trimmed());
        }
    };
    addInfo(QStringLiteral("Title"), info->title);
    addInfo(QStringLiteral("Author"), info->author);
    addInfo(QStringLiteral("Subject"), info->subject);
    addInfo(QStringLiteral("Keywords"), info->keywords);
    addInfo(QStringLiteral("Creator"), info->creator);
    if (info->creationDate.isValid())
    {
        lines << QStringLiteral("Created: %1").arg(info->creationDate.toString(Qt::ISODate));
    }
    if (info->modifiedDate.isValid())
    {
        lines << QStringLiteral("Modified: %1").arg(info->modifiedDate.toString(Qt::ISODate));
    }

    const PDFInteger pageCount = context.getPageCount();
    lines << QStringLiteral("Pages: %1").arg(pageCount);
    if (context.getCurrentPageIndex() >= 0)
    {
        lines << QStringLiteral("Displayed page: %1").arg(context.getCurrentPageIndex() + 1);
    }
    if (!context.getSelectedText().isEmpty())
    {
        lines << QStringLiteral("Selected text: %1").arg(context.getSelectedText().left(4000));
    }

    lines << QString() << QStringLiteral("Page | Sheet | Size (in)");
    constexpr PDFInteger maximalListedPages = 1000;
    for (PDFInteger pageIndex = 0; pageIndex < std::min(pageCount, maximalListedPages); ++pageIndex)
    {
        const QSizeF size = context.getDisplayedPageSize(pageIndex);
        lines << QStringLiteral("%1 | %2 | %3 x %4").arg(pageIndex + 1).arg(context.getSheetName(pageIndex), formatInches(size.width()), formatInches(size.height()));
    }
    if (pageCount > maximalListedPages)
    {
        lines << QStringLiteral("... %1 more pages").arg(pageCount - maximalListedPages);
    }

    PDFAssistantToolResult result;
    result.text = limitText(lines.join('\n'));
    result.activity = tr("Sent the document properties and the sheet names");
    return result;
}

PDFAssistantToolResult PDFAssistantHelper::getPageText(PDFAssistantToolContext& context, const QJsonObject& input)
{
    QString errorMessage;
    const PDFInteger pageIndex = PDFAssistantDocumentTools::getPageIndex(context, input, &errorMessage);
    QRectF region;
    if (pageIndex < 0 || !PDFAssistantDocumentTools::getRegion(input, &region, &errorMessage))
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    const bool wholePage = region == QRectF(0.0, 0.0, 1.0, 1.0);
    const bool withPositions = input.value("with_positions").toBool(false);
    const PDFTextLayout& layout = context.getTextLayout(pageIndex);
    std::vector<QRectF> rects;
    const QStringList lines = PDFAssistantDocumentTools::getLines(layout, wholePage ? QPolygonF() : context.toPage(pageIndex, region), &rects);

    QStringList outputLines;
    outputLines << QStringLiteral("Page %1, sheet %2%3").arg(pageIndex + 1).arg(context.getSheetName(pageIndex), wholePage ? QString() : QStringLiteral(", region ") + PDFAssistantDocumentTools::formatRegion(region));
    if (lines.isEmpty())
    {
        outputLines << tr("(no text - the page may be scanned or the text may be drawn as lines, use view_page)");
    }
    for (int i = 0; i < lines.size(); ++i)
    {
        if (withPositions)
        {
            outputLines << PDFAssistantDocumentTools::formatRegion(context.toView(pageIndex, rects[i])) + QStringLiteral(" ") + lines[i];
        }
        else
        {
            outputLines << lines[i];
        }
    }

    PDFAssistantToolResult result;
    result.text = limitText(outputLines.join('\n'));
    result.activity = wholePage ? tr("Sent the text of %1").arg(PDFAssistantDocumentTools::formatPage(context, pageIndex))
                                : tr("Sent the text of a part of %1").arg(PDFAssistantDocumentTools::formatPage(context, pageIndex));
    return result;
}

PDFAssistantToolResult PDFAssistantHelper::searchText(PDFAssistantToolContext& context, const QJsonObject& input)
{
    const QString query = input.value("query").toString();
    if (query.isEmpty())
    {
        return PDFAssistantToolResult::createError(tr("The query is empty."));
    }

    const bool caseSensitive = input.value("case_sensitive").toBool(false);
    QRegularExpression expression;
    if (input.value("regex").toBool(false))
    {
        expression = QRegularExpression(query, caseSensitive ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption);
        if (!expression.isValid())
        {
            return PDFAssistantToolResult::createError(tr("Invalid regular expression: %1").arg(expression.errorString()));
        }
    }

    const PDFInteger pageCount = context.getPageCount();
    PDFInteger firstPage = 0;
    PDFInteger lastPage = pageCount - 1;
    QString errorMessage;
    if (input.contains("first_page"))
    {
        firstPage = PDFAssistantDocumentTools::getPageIndex(context, input, &errorMessage, QStringLiteral("first_page"));
    }
    if (input.contains("last_page"))
    {
        lastPage = PDFAssistantDocumentTools::getPageIndex(context, input, &errorMessage, QStringLiteral("last_page"));
    }
    if (firstPage < 0 || lastPage < 0)
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }
    if (firstPage > lastPage)
    {
        std::swap(firstPage, lastPage);
    }

    const int maximalResults = qBound(1, input.value("max_results").toInt(100), 500);
    int matchCount = 0;
    int listedCount = 0;
    std::map<PDFInteger, int> pageCounts;
    QStringList outputLines;
    for (PDFInteger pageIndex = firstPage; pageIndex <= lastPage && !context.isCancelled(); ++pageIndex)
    {
        const PDFTextLayout& layout = context.getTextLayout(pageIndex);
        std::vector<QRectF> rects;
        const QStringList lines = PDFAssistantDocumentTools::getLines(layout, QPolygonF(), &rects);
        for (int i = 0; i < lines.size(); ++i)
        {
            int count = 0;
            if (expression.isValid() && !expression.pattern().isEmpty())
            {
                QRegularExpressionMatchIterator iterator = expression.globalMatch(lines[i]);
                while (iterator.hasNext())
                {
                    iterator.next();
                    ++count;
                }
            }
            else
            {
                count = int(lines[i].count(query, caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive));
            }

            if (count == 0)
            {
                continue;
            }

            matchCount += count;
            pageCounts[pageIndex] += count;
            if (listedCount < maximalResults)
            {
                ++listedCount;
                outputLines << QStringLiteral("page %1 | %2 | %3 | %4").arg(pageIndex + 1).arg(context.getSheetName(pageIndex),
                                                                              PDFAssistantDocumentTools::formatRegion(context.toView(pageIndex, rects[i])), lines[i]);
            }
        }
    }

    QStringList header;
    header << QStringLiteral("%1 matches of \"%2\" on %3 of %4 searched pages.").arg(matchCount).arg(query).arg(pageCounts.size()).arg(lastPage - firstPage + 1);
    if (!pageCounts.empty())
    {
        QStringList counts;
        for (const auto& item : pageCounts)
        {
            counts << QStringLiteral("page %1: %2").arg(item.first + 1).arg(item.second);
        }
        header << QStringLiteral("Matches per page: ") + counts.join(QStringLiteral(", "));
    }
    if (listedCount < matchCount)
    {
        header << QStringLiteral("Only the first %1 matching lines are listed.").arg(listedCount);
    }
    header << QStringLiteral("page | sheet | region | line");

    PDFAssistantToolResult result;
    result.text = limitText((header + outputLines).join('\n'));
    result.activity = tr("Searched %1 for \"%2\" and sent %3 matching lines").arg(formatPages(lastPage - firstPage + 1), query).arg(listedCount);
    return result;
}

PDFAssistantToolResult PDFAssistantHelper::viewPage(PDFAssistantToolContext& context, const QJsonObject& input)
{
    if (!context.isPageImagesAllowed())
    {
        return PDFAssistantToolResult::createError(tr("Images of the pages are turned off in the assistant settings. Use the text tools."));
    }

    QString errorMessage;
    const PDFInteger pageIndex = PDFAssistantDocumentTools::getPageIndex(context, input, &errorMessage);
    QRectF region;
    if (pageIndex < 0 || !PDFAssistantDocumentTools::getRegion(input, &region, &errorMessage))
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    QImage image = context.renderPage(pageIndex, region, PDFAssistantDocumentTools::MAXIMAL_IMAGE_LONG_EDGE, PDFAssistantDocumentTools::MAXIMAL_IMAGE_TILES, &errorMessage);
    if (image.isNull())
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    const bool wholePage = region == QRectF(0.0, 0.0, 1.0, 1.0);
    const QSizeF size = context.getDisplayedPageSize(pageIndex);
    const PDFReal ppi = image.width() / std::max(size.width() * region.width() / 72.0, 0.001);

    PDFAssistantToolResult result;
    result.image = image;
    result.text = QStringLiteral("Image of page %1 (sheet %2), region %3, %4 x %5 pixels, %6 pixels per inch of the paper.")
                      .arg(pageIndex + 1).arg(context.getSheetName(pageIndex), PDFAssistantDocumentTools::formatRegion(region))
                      .arg(image.width()).arg(image.height()).arg(qRound(ppi));
    result.activity = wholePage ? tr("Sent an image of %1").arg(PDFAssistantDocumentTools::formatPage(context, pageIndex))
                                : tr("Sent an image of a part of %1").arg(PDFAssistantDocumentTools::formatPage(context, pageIndex));
    return result;
}

PDFAssistantToolResult PDFAssistantHelper::listMarkups(PDFAssistantToolContext& context, const QJsonObject& input)
{
    const PDFDocument* document = context.getDocument();
    if (!document)
    {
        return PDFAssistantToolResult::createError(tr("No document is open."));
    }

    QString errorMessage;
    PDFInteger pageIndex = -1;
    if (input.contains("page"))
    {
        pageIndex = PDFAssistantDocumentTools::getPageIndex(context, input, &errorMessage);
        if (pageIndex < 0)
        {
            return PDFAssistantToolResult::createError(errorMessage);
        }
    }

    const QString kind = input.value("kind").toString().trimmed();
    const QString text = input.value("text").toString().trimmed();

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    QStringList outputLines;
    int count = 0;
    constexpr int maximalListed = 1000;
    for (const PDFMarkupsListItem& item : items)
    {
        if (pageIndex >= 0 && item.pageIndex != pageIndex)
        {
            continue;
        }

        const QString kindName = PDFMarkupsList::getKindName(item.kind);
        if (!kind.isEmpty() && kindName.compare(kind, Qt::CaseInsensitive) != 0)
        {
            continue;
        }

        if (!text.isEmpty() && !item.subject.contains(text, Qt::CaseInsensitive) && !item.contents.contains(text, Qt::CaseInsensitive))
        {
            continue;
        }

        ++count;
        if (count > maximalListed)
        {
            continue;
        }

        QStringList cells;
        cells << QString::number(item.annotation.objectNumber) << QString::number(item.pageIndex + 1) << item.sheet << kindName << item.subject << QString(item.contents).replace('\n', ' ').replace('\r', ' ').left(300)
              << PDFMarkupsList::getMeasurementText(item) << item.scale << PDFMarkupsList::getStatusName(item.status) << item.author
              << PDFAssistantDocumentTools::formatRegion(context.toView(item.pageIndex, item.rectangle));
        if (item.replyCount > 0)
        {
            cells << item.replies.join(QStringLiteral(" / ")).left(500);
        }
        else
        {
            cells << QString();
        }
        outputLines << cells.join(QStringLiteral(" | "));
    }

    QStringList header;
    header << QStringLiteral("%1 markups.").arg(count);
    if (count > maximalListed)
    {
        header << QStringLiteral("Only the first %1 are listed, filter by page, kind or text.").arg(maximalListed);
    }
    header << QStringLiteral("id | page | sheet | kind | subject (fixture type) | comment | measurement | scale | status | author | region | replies");

    PDFAssistantToolResult result;
    result.text = limitText((header + outputLines).join('\n'));
    result.activity = tr("Sent the list of %1 markups").arg(count);
    return result;
}

PDFAssistantToolResult PDFAssistantHelper::getTakeoffSummary(PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(input);

    const PDFDocument* document = context.getDocument();
    if (!document)
    {
        return PDFAssistantToolResult::createError(tr("No document is open."));
    }

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    const std::vector<QStringList> table = PDFMarkupsList::createSummaryTable(PDFMarkupsList::summarize(items));
    QStringList lines;
    for (const QStringList& row : table)
    {
        lines << row.join(QStringLiteral(" | "));
    }
    if (table.size() <= 1)
    {
        lines << tr("(no markups)");
    }

    PDFAssistantToolResult result;
    result.text = limitText(lines.join('\n'));
    result.activity = tr("Sent the takeoff summary of the markups");
    return result;
}

std::vector<PDFAssistantStreamParser::Event> PDFAssistantStreamParser::addData(const QByteArray& data)
{
    std::vector<Event> events;
    m_buffer.append(data);
    m_buffer.replace("\r\n", "\n");

    qsizetype end = m_buffer.indexOf("\n\n");
    while (end >= 0)
    {
        const QByteArray eventText = m_buffer.left(end);
        m_buffer.remove(0, end + 2);

        Event event;
        for (const QByteArray& line : eventText.split('\n'))
        {
            if (line.startsWith("event:"))
            {
                event.name = line.mid(6).trimmed();
            }
            else if (line.startsWith("data:"))
            {
                if (!event.data.isEmpty())
                {
                    event.data += '\n';
                }
                event.data += line.mid(5).trimmed();
            }
        }

        if (!event.name.isEmpty() || !event.data.isEmpty())
        {
            events.push_back(std::move(event));
        }

        end = m_buffer.indexOf("\n\n");
    }

    return events;
}

QString PDFAssistantMessageBuilder::applyEvent(const QJsonObject& event)
{
    const QString type = event.value("type").toString();
    if (type == QLatin1String("message_start"))
    {
        const QJsonObject message = event.value("message").toObject();
        m_model = message.value("model").toString();
        const QJsonObject usage = message.value("usage").toObject();
        m_inputTokens = usage.value("input_tokens").toInteger();
        m_cacheReadTokens = usage.value("cache_read_input_tokens").toInteger();
        m_cacheWriteTokens = usage.value("cache_creation_input_tokens").toInteger();
        m_outputTokens = usage.value("output_tokens").toInteger();
        const QJsonArray content = message.value("content").toArray();
        for (int i = 0; i < content.size(); ++i)
        {
            m_blocks[i].block = content[i].toObject();
        }
    }
    else if (type == QLatin1String("content_block_start"))
    {
        Block block;
        block.block = event.value("content_block").toObject();
        if (block.block.value("type").toString() == QLatin1String("tool_use"))
        {
            // Input is streamed as a JSON text
            block.block["input"] = QJsonObject();
        }
        m_blocks[event.value("index").toInt()] = std::move(block);
    }
    else if (type == QLatin1String("content_block_delta"))
    {
        Block& block = m_blocks[event.value("index").toInt()];
        const QJsonObject delta = event.value("delta").toObject();
        const QString deltaType = delta.value("type").toString();
        if (deltaType == QLatin1String("text_delta"))
        {
            const QString text = delta.value("text").toString();
            block.block["text"] = block.block.value("text").toString() + text;
            return text;
        }
        else if (deltaType == QLatin1String("thinking_delta"))
        {
            block.block["thinking"] = block.block.value("thinking").toString() + delta.value("thinking").toString();
        }
        else if (deltaType == QLatin1String("signature_delta"))
        {
            block.block["signature"] = block.block.value("signature").toString() + delta.value("signature").toString();
        }
        else if (deltaType == QLatin1String("input_json_delta"))
        {
            block.partialJson += delta.value("partial_json").toString();
        }
        else if (deltaType == QLatin1String("citations_delta"))
        {
            QJsonArray citations = block.block.value("citations").toArray();
            citations.append(delta.value("citation"));
            block.block["citations"] = citations;
        }
    }
    else if (type == QLatin1String("content_block_stop"))
    {
        Block& block = m_blocks[event.value("index").toInt()];
        if (block.block.value("type").toString() == QLatin1String("tool_use"))
        {
            QJsonParseError error;
            const QString json = block.partialJson.trimmed().isEmpty() ? QStringLiteral("{}") : block.partialJson;
            const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8(), &error);
            if (error.error == QJsonParseError::NoError && document.isObject())
            {
                block.block["input"] = document.object();
            }
            else
            {
                block.invalidInput = true;
            }
        }
    }
    else if (type == QLatin1String("message_delta"))
    {
        const QJsonObject delta = event.value("delta").toObject();
        if (delta.contains("stop_reason") && !delta.value("stop_reason").isNull())
        {
            m_stopReason = delta.value("stop_reason").toString();
        }
        const QJsonObject usage = event.value("usage").toObject();
        if (usage.contains("output_tokens"))
        {
            m_outputTokens = usage.value("output_tokens").toInteger();
        }
        if (usage.contains("input_tokens") && usage.value("input_tokens").toInteger() > 0)
        {
            m_inputTokens = usage.value("input_tokens").toInteger();
        }
    }
    else if (type == QLatin1String("message_stop"))
    {
        m_finished = true;
    }
    else if (type == QLatin1String("error"))
    {
        const QJsonObject error = event.value("error").toObject();
        m_errorType = error.value("type").toString();
        m_error = error.value("message").toString();
        if (m_error.isEmpty())
        {
            m_error = m_errorType;
        }
    }

    return QString();
}

bool PDFAssistantMessageBuilder::hasFallback() const
{
    return std::any_of(m_blocks.cbegin(), m_blocks.cend(), [](const auto& item) { return item.second.block.value("type").toString() == QLatin1String("fallback"); });
}

QJsonArray PDFAssistantMessageBuilder::getContent() const
{
    int lastFallbackIndex = -1;
    for (const auto& item : m_blocks)
    {
        if (item.second.block.value("type").toString() == QLatin1String("fallback"))
        {
            lastFallbackIndex = item.first;
        }
    }

    QJsonArray content;
    for (const auto& item : m_blocks)
    {
        const QString type = item.second.block.value("type").toString();
        if (item.first < lastFallbackIndex && type != QLatin1String("text") && type != QLatin1String("fallback"))
        {
            // Produced by the model, which declined the request
            continue;
        }

        if (type == QLatin1String("text") && item.second.block.value("text").toString().isEmpty())
        {
            continue;
        }

        QJsonObject block = item.second.block;
        if (type == QLatin1String("text") && block.value("citations").isNull())
        {
            block.remove("citations");
        }
        content.append(block);
    }
    return content;
}

QJsonArray PDFAssistantMessageBuilder::getToolUses() const
{
    QJsonArray toolUses;
    const QStringList invalid = getInvalidToolUses();
    for (const QJsonValue& value : getContent())
    {
        const QJsonObject block = value.toObject();
        if (block.value("type").toString() == QLatin1String("tool_use") && !invalid.contains(block.value("id").toString()))
        {
            toolUses.append(block);
        }
    }
    return toolUses;
}

QStringList PDFAssistantMessageBuilder::getInvalidToolUses() const
{
    QStringList ids;
    for (const auto& item : m_blocks)
    {
        if (item.second.invalidInput)
        {
            ids << item.second.block.value("id").toString();
        }
    }
    return ids;
}

double PDFAssistantClient::Usage::getCost(const QString& model) const
{
    const PDFAssistantModel* modelInfo = PDFAssistantSettings::findModel(model);
    if (!modelInfo)
    {
        return 0.0;
    }

    return (inputTokens * modelInfo->inputPrice + cacheWriteTokens * modelInfo->inputPrice * 1.25 +
            cacheReadTokens * modelInfo->cacheReadPrice + outputTokens * modelInfo->outputPrice) / 1000000.0;
}

PDFAssistantClient::PDFAssistantClient(QObject* parent) :
    BaseClass(parent),
    m_networkAccessManager(new QNetworkAccessManager(this)),
    m_retryTimer(new QTimer(this)),
    m_toolsCancelled(std::make_shared<std::atomic<bool>>(false))
{
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, &PDFAssistantClient::startRequest);
}

PDFAssistantClient::~PDFAssistantClient()
{
    stop();
    if (m_toolThread)
    {
        m_toolThread->wait();
        delete m_toolThread;
        m_toolThread = nullptr;
    }
}

void PDFAssistantClient::setSettings(const PDFAssistantSettings& settings)
{
    m_settings = settings;
}

void PDFAssistantClient::setTools(PDFAssistantTools tools)
{
    m_tools = std::move(tools);
}

void PDFAssistantClient::setContext(std::shared_ptr<PDFAssistantToolContext> context)
{
    if (m_busy)
    {
        m_pendingContext = std::move(context);
        return;
    }

    m_context = std::move(context);
    m_pendingContext.reset();
}

void PDFAssistantClient::setRetryDelays(std::vector<int> delays)
{
    PDFAssistantHelper::getRetryDelays() = std::move(delays);
}

void PDFAssistantClient::sendMessage(const QString& text, const QString& contextNote)
{
    if (m_busy || text.trimmed().isEmpty())
    {
        return;
    }

    if (m_pendingContext)
    {
        m_context = std::move(m_pendingContext);
    }

    QJsonArray content;
    if (!contextNote.isEmpty())
    {
        QJsonObject note;
        note["type"] = "text";
        note["text"] = contextNote;
        content.append(note);
    }
    QJsonObject question;
    question["type"] = "text";
    question["text"] = text;
    content.append(question);

    QJsonObject message;
    message["role"] = "user";
    message["content"] = content;
    m_messages.append(message);

    ++m_turn;
    m_rounds = 0;
    m_retries = 0;
    m_toolsCancelled = std::make_shared<std::atomic<bool>>(false);
    if (m_context)
    {
        m_context->setCancelled(false);
        m_context->setPageImagesAllowed(m_settings.allowPageImages);
    }
    setBusy(true);
    startRequest();
}

void PDFAssistantClient::stop()
{
    if (!m_busy)
    {
        return;
    }

    abortTurn();
    Q_EMIT finished();
}

void PDFAssistantClient::abortTurn()
{

    m_retryTimer->stop();
    m_toolsCancelled->store(true);
    if (m_context)
    {
        m_context->setCancelled(true);
    }

    if (m_reply)
    {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }

    // The conversation must end by a complete exchange, otherwise the next request
    // is not valid. An unanswered question, or the use of tools without the
    // results, is removed.
    while (!m_messages.isEmpty())
    {
        const QJsonObject last = m_messages.last().toObject();
        const QJsonArray content = last.value("content").toArray();
        const bool isToolResults = !content.isEmpty() && content.first().toObject().value("type").toString() == QLatin1String("tool_result");
        const bool isToolUse = last.value("role").toString() == QLatin1String("assistant") &&
                               std::any_of(content.cbegin(), content.cend(), [](const QJsonValue& value) { return value.toObject().value("type").toString() == QLatin1String("tool_use"); });
        if (last.value("role").toString() == QLatin1String("user") || isToolResults || isToolUse)
        {
            m_messages.removeLast();
            if (last.value("role").toString() == QLatin1String("user") && !isToolResults)
            {
                break;
            }
            continue;
        }
        break;
    }

    m_builder.reset();
    m_toolCalls.reset();
    setBusy(false);
}

void PDFAssistantClient::clear()
{
    stop();
    m_messages = QJsonArray();
    m_usage = Usage();
    Q_EMIT usageChanged();
}

QJsonObject PDFAssistantClient::createRequest() const
{
    QJsonObject request;
    request["model"] = m_settings.model;
    request["max_tokens"] = MAXIMAL_OUTPUT_TOKENS;
    request["stream"] = true;

    QJsonObject systemBlock;
    systemBlock["type"] = "text";
    systemBlock["text"] = getSystemPrompt();
    request["system"] = QJsonArray({ systemBlock });

    QJsonArray tools;
    for (const PDFAssistantTool& tool : m_tools)
    {
        tools.append(tool.toJson());
    }
    if (!tools.isEmpty())
    {
        request["tools"] = tools;
    }

    // Automatic caching of the conversation (tools, system prompt and the messages)
    QJsonObject cacheControl;
    cacheControl["type"] = "ephemeral";
    request["cache_control"] = cacheControl;

    if (!m_settings.effort.isEmpty())
    {
        QJsonObject outputConfig;
        outputConfig["effort"] = m_settings.effort;
        request["output_config"] = outputConfig;
    }

    const PDFAssistantModel* model = PDFAssistantSettings::findModel(m_settings.model);
    if (model && model->serverFallback)
    {
        // A declined request is answered by the model recommended by Anthropic
        request["fallbacks"] = "default";
    }

    request["messages"] = m_messages;
    return request;
}

QString PDFAssistantClient::getSystemPrompt()
{
    return QStringLiteral(
        "You are the assistant built into PDF4QT Editor, a PDF editor used mainly for site lighting design: lighting plans, photometric plans "
        "with calculation point grids, luminaire schedules, fixture counts and takeoffs, lighting code checks and plan review. "
        "It is also used for ordinary PDF documents (specifications, cut sheets, forms, letters).\n\n"
        "You can read the document open in the application with the tools. The user sees which tools you use. "
        "Read before you answer: never guess counts, values or sheet contents. Prefer the text tools; use view_page for drawings, "
        "symbols, scanned pages and tables whose text is drawn as lines. Zoom into a region of large sheets to read small text.\n\n"
        "Pages are numbered from 1. Positions on a page are fractions of the displayed page: a region is [left, top, right, bottom] "
        "from 0 to 1, (0, 0) is the top left corner.\n\n"
        "Counting fixtures: count markers placed by the user with the fixture count tool are the takeoff (list_markups, get_takeoff_summary, "
        "get_fixture_counts). If you count symbols or tags yourself from the text or the images, say that it is your estimate and that "
        "Find Similar on the Lighting tab makes an exact count with markers. "
        "Lighting code checks: read the statistics tables or the calculation points, then compare them with the targets by check_lighting_code "
        "when it is available, and state the targets you used. Ask for the targets when the user did not give them and the plan does not state them.\n\n"
        "You cannot change the document. When the user wants a change, tell them which command of the application does it "
        "(for example the fixture count, Find Similar, Code Check, Calibrate, clouds and stamps on the Markup tab).\n\n"
        "Links: write a link to a page as [text](page:3), to a place on a page as [text](page:3?region=0.10,0.20,0.30,0.40). "
        "The user can click them to go there. Use show_on_page when the user asks you to show or go to something.\n\n"
        "Answer briefly and concretely, in the language of the user. Use short Markdown: lists and small tables. "
        "Mention the page or sheet of every fact you report.");
}

QString PDFAssistantClient::getErrorMessage(int statusCode, const QByteArray& body)
{
    QString apiMessage;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error == QJsonParseError::NoError && document.isObject())
    {
        apiMessage = document.object().value("error").toObject().value("message").toString();
    }

    QString message;
    switch (statusCode)
    {
        case 401:
            message = PDFAssistantHelper::tr("The API key was not accepted. Check the key in the settings of the assistant.");
            break;
        case 403:
            message = PDFAssistantHelper::tr("The API key has no permission for this request.");
            break;
        case 404:
            message = PDFAssistantHelper::tr("The model was not found. Choose another model in the settings of the assistant.");
            break;
        case 413:
            message = PDFAssistantHelper::tr("The request is too large. Start a new conversation.");
            break;
        case 429:
            message = PDFAssistantHelper::tr("The rate limit or the spending limit of the Anthropic account was reached. Try it again later.");
            break;
        case 529:
            message = PDFAssistantHelper::tr("The Claude API is overloaded. Try it again later.");
            break;
        default:
            if (statusCode >= 500)
            {
                message = PDFAssistantHelper::tr("The Claude API is not available (error %1). Try it again later.").arg(statusCode);
            }
            else
            {
                message = PDFAssistantHelper::tr("The request failed (error %1).").arg(statusCode);
            }
            break;
    }

    if (!apiMessage.isEmpty())
    {
        message += QStringLiteral(" (") + apiMessage + QStringLiteral(")");
    }

    return message;
}

void PDFAssistantClient::startRequest()
{
    if (!m_busy)
    {
        return;
    }

    if (!m_settings.isReady())
    {
        finishTurn(PDFAssistantHelper::tr("The assistant is not set up. Enter the API key in the settings of the assistant."));
        return;
    }

    QUrl url(m_settings.baseUrl);
    url.setPath(url.path().endsWith('/') ? url.path() + QStringLiteral("v1/messages") : url.path() + QStringLiteral("/v1/messages"));

    QNetworkRequest request(url);
    // A redirected request would send the key and the content of the document to another server
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QByteArrayLiteral("application/json"));
    request.setRawHeader("x-api-key", m_settings.apiKey.trimmed().toUtf8());
    request.setRawHeader("anthropic-version", API_VERSION);
    request.setRawHeader("accept", "text/event-stream");
    const PDFAssistantModel* model = PDFAssistantSettings::findModel(m_settings.model);
    if (model && model->serverFallback)
    {
        request.setRawHeader("anthropic-beta", FALLBACK_BETA);
    }
    request.setTransferTimeout(10 * 60 * 1000);

    m_parser.reset();
    m_builder = std::make_unique<PDFAssistantMessageBuilder>();
    m_receivedData = false;

    const QByteArray body = QJsonDocument(createRequest()).toJson(QJsonDocument::Compact);
    m_reply = m_networkAccessManager->post(request, body);
    connect(m_reply, &QNetworkReply::readyRead, this, &PDFAssistantClient::onReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &PDFAssistantClient::onReplyFinished);
}

void PDFAssistantClient::onReadyRead()
{
    if (!m_reply)
    {
        return;
    }

    const int statusCode = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (statusCode != 200)
    {
        // Error body is read, when the reply is finished
        return;
    }

    const QByteArray data = m_reply->readAll();
    if (!data.isEmpty())
    {
        if (!m_receivedData)
        {
            m_receivedData = true;
            Q_EMIT assistantMessageStarted();
        }
        processEvents(data);
    }
}

void PDFAssistantClient::processEvents(const QByteArray& data)
{
    for (const PDFAssistantStreamParser::Event& event : m_parser.addData(data))
    {
        if (event.data.isEmpty() || !m_builder)
        {
            continue;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(event.data, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject())
        {
            continue;
        }

        const QString text = m_builder->applyEvent(document.object());
        if (!text.isEmpty())
        {
            Q_EMIT textReceived(text);
        }
    }
}

void PDFAssistantClient::onReplyFinished()
{
    QNetworkReply* reply = m_reply;
    if (!reply)
    {
        return;
    }
    m_reply = nullptr;
    reply->deleteLater();

    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray retryAfter = reply->rawHeader("retry-after");
    if (statusCode == 200)
    {
        const QByteArray rest = reply->readAll();
        if (!rest.isEmpty())
        {
            processEvents(rest);
        }
        processEvents("\n\n");
    }

    if (!m_builder)
    {
        return;
    }

    if (statusCode != 200)
    {
        const QByteArray body = reply->readAll();
        if (retryRequest(statusCode, retryAfter))
        {
            return;
        }

        if (statusCode == 0)
        {
            finishTurn(PDFAssistantHelper::tr("The Claude API can't be reached: %1").arg(reply->errorString()));
        }
        else
        {
            finishTurn(getErrorMessage(statusCode, body));
        }
        return;
    }

    if (!m_builder->getError().isEmpty())
    {
        const QString errorType = m_builder->getErrorType();
        if ((errorType == QLatin1String("overloaded_error") || errorType == QLatin1String("api_error")) && m_builder->getContent().isEmpty() && retryRequest(529, QByteArray()))
        {
            return;
        }
        finishTurn(PDFAssistantHelper::tr("The answer failed: %1").arg(m_builder->getError()));
        return;
    }

    if (!m_builder->isFinished())
    {
        if (reply->error() != QNetworkReply::NoError)
        {
            finishTurn(PDFAssistantHelper::tr("The connection was interrupted: %1").arg(reply->errorString()));
        }
        else
        {
            finishTurn(PDFAssistantHelper::tr("The answer is incomplete, the connection was closed."));
        }
        return;
    }

    finishMessage();
}

bool PDFAssistantClient::retryRequest(int statusCode, const QByteArray& retryAfter)
{
    const bool retryable = statusCode == 0 || statusCode == 408 || statusCode == 409 || statusCode == 429 || statusCode >= 500;
    const std::vector<int>& delays = PDFAssistantHelper::getRetryDelays();
    if (!retryable || m_retries >= int(delays.size()))
    {
        return false;
    }

    int delay = delays[m_retries];
    bool ok = false;
    const int retryAfterSeconds = retryAfter.trimmed().toInt(&ok);
    if (ok && retryAfterSeconds >= 0 && retryAfterSeconds <= 60)
    {
        delay = std::max(delay, retryAfterSeconds * 1000);
    }

    ++m_retries;
    m_builder.reset();
    m_retryTimer->start(delay);
    return true;
}

void PDFAssistantClient::finishMessage()
{
    std::unique_ptr<PDFAssistantMessageBuilder> builder = std::move(m_builder);

    m_usage.inputTokens += builder->getInputTokens();
    m_usage.outputTokens += builder->getOutputTokens();
    m_usage.cacheReadTokens += builder->getCacheReadTokens();
    m_usage.cacheWriteTokens += builder->getCacheWriteTokens();
    m_usage.requests += 1;
    Q_EMIT usageChanged();

    const QString stopReason = builder->getStopReason();
    const QJsonArray content = builder->getContent();

    if (stopReason == QLatin1String("refusal"))
    {
        // Partial output of a declined answer is not kept in the conversation
        finishTurn(PDFAssistantHelper::tr("Claude declined to answer this request."));
        return;
    }

    if (!content.isEmpty())
    {
        QJsonObject message;
        message["role"] = "assistant";
        message["content"] = content;
        m_messages.append(message);
    }

    const QJsonArray toolUses = builder->getToolUses();
    const QStringList invalidToolUses = builder->getInvalidToolUses();
    if (stopReason == QLatin1String("tool_use") && (!toolUses.isEmpty() || !invalidToolUses.isEmpty()))
    {
        if (++m_rounds >= m_settings.maxToolRounds)
        {
            // Results of the tools must follow the use of the tools, the use is removed
            m_messages.removeLast();
            finishTurn(PDFAssistantHelper::tr("The answer needed too many steps and was stopped. Ask a narrower question."));
            return;
        }

        runTools(toolUses, invalidToolUses);
        return;
    }

    if (stopReason == QLatin1String("max_tokens"))
    {
        if (!toolUses.isEmpty() || !invalidToolUses.isEmpty())
        {
            m_messages.removeLast();
        }
        finishTurn(PDFAssistantHelper::tr("The answer was too long and was cut off."));
        return;
    }

    if (content.isEmpty())
    {
        // The conversation must alternate, an empty answer is replaced by a short text
        QJsonObject block;
        block["type"] = "text";
        block["text"] = QStringLiteral("(no answer)");
        QJsonObject message;
        message["role"] = "assistant";
        message["content"] = QJsonArray({ block });
        m_messages.append(message);
    }

    finishTurn(QString());
}

const PDFAssistantTool* PDFAssistantClient::findTool(const QString& name) const
{
    auto it = std::find_if(m_tools.cbegin(), m_tools.cend(), [&name](const PDFAssistantTool& tool) { return tool.name == name; });
    return it != m_tools.cend() ? &*it : nullptr;
}

void PDFAssistantClient::runTools(const QJsonArray& toolUses, const QStringList& invalidToolUses)
{
    m_toolCalls = std::make_shared<std::vector<ToolCall>>();
    for (const QString& id : invalidToolUses)
    {
        ToolCall call;
        call.id = id;
        call.result = PDFAssistantToolResult::createError(QStringLiteral("INVALID_JSON: the input of the tool is not a valid JSON object. Use the tool again with a valid input."));
        call.done = true;
        m_toolCalls->push_back(std::move(call));
    }

    for (const QJsonValue& value : toolUses)
    {
        const QJsonObject block = value.toObject();
        ToolCall call;
        call.id = block.value("id").toString();
        call.name = block.value("name").toString();
        call.input = block.value("input").toObject();

        const PDFAssistantTool* tool = findTool(call.name);
        if (!tool || !tool->handler)
        {
            call.result = PDFAssistantToolResult::createError(QStringLiteral("Unknown tool %1.").arg(call.name));
            call.done = true;
        }
        else if (!m_context || !m_context->getDocument())
        {
            call.result = PDFAssistantToolResult::createError(QStringLiteral("No document is open in the application."));
            call.done = true;
        }
        else if (tool->mainThread)
        {
            call.result = tool->handler(*m_context, call.input);
            call.done = true;
        }
        m_toolCalls->push_back(std::move(call));
    }

    const bool allDone = std::all_of(m_toolCalls->cbegin(), m_toolCalls->cend(), [](const ToolCall& call) { return call.done; });
    if (allDone)
    {
        onToolsFinished();
        return;
    }

    if (m_toolThread)
    {
        m_toolThread->wait();
        delete m_toolThread;
        m_toolThread = nullptr;
    }

    // Tools reading the document run in the worker thread, the context is used
    // only by this thread, until it finishes
    std::shared_ptr<std::vector<ToolCall>> toolCalls = m_toolCalls;
    std::shared_ptr<PDFAssistantToolContext> context = m_context;
    std::shared_ptr<std::atomic<bool>> cancelled = m_toolsCancelled;
    PDFAssistantTools tools = m_tools;
    m_toolThread = QThread::create([toolCalls, context, cancelled, tools]()
    {
        for (ToolCall& call : *toolCalls)
        {
            if (call.done)
            {
                continue;
            }

            if (cancelled->load())
            {
                call.result = PDFAssistantToolResult::createError(QStringLiteral("Cancelled."));
                call.done = true;
                continue;
            }

            auto it = std::find_if(tools.cbegin(), tools.cend(), [&call](const PDFAssistantTool& tool) { return tool.name == call.name; });
            try
            {
                call.result = it->handler(*context, call.input);
            }
            catch (const PDFException& exception)
            {
                call.result = PDFAssistantToolResult::createError(QStringLiteral("The tool failed: %1").arg(exception.getMessage()));
            }
            catch (const std::exception& exception)
            {
                call.result = PDFAssistantToolResult::createError(QStringLiteral("The tool failed: %1").arg(QString::fromLocal8Bit(exception.what())));
            }
            call.done = true;
        }
    });

    const int turn = m_turn;
    connect(m_toolThread, &QThread::finished, this, [this, turn, cancelled]()
    {
        if (turn == m_turn && !cancelled->load() && m_busy)
        {
            onToolsFinished();
        }
    }, Qt::QueuedConnection);
    m_toolThread->start();
}

QJsonObject PDFAssistantClient::createToolResult(const ToolCall& call)
{
    QJsonObject result;
    result["type"] = "tool_result";
    result["tool_use_id"] = call.id;

    QJsonArray content;
    if (!call.result.image.isNull())
    {
        QJsonObject source;
        source["type"] = "base64";
        source["media_type"] = "image/png";
        source["data"] = QString::fromLatin1(PDFAssistantHelper::toPng(call.result.image).toBase64());
        QJsonObject image;
        image["type"] = "image";
        image["source"] = source;
        content.append(image);
    }

    QJsonObject text;
    text["type"] = "text";
    text["text"] = call.result.text.isEmpty() ? QStringLiteral("(empty)") : call.result.text;
    content.append(text);

    result["content"] = content;
    if (call.result.error)
    {
        result["is_error"] = true;
    }
    return result;
}

void PDFAssistantClient::onToolsFinished()
{
    if (!m_toolCalls)
    {
        return;
    }

    std::shared_ptr<std::vector<ToolCall>> toolCalls = std::move(m_toolCalls);

    QJsonArray content;
    for (const ToolCall& call : *toolCalls)
    {
        if (!call.result.activity.isEmpty())
        {
            Q_EMIT toolActivity(call.result.activity, false);
        }
        else if (call.result.error)
        {
            Q_EMIT toolActivity(PDFAssistantHelper::tr("A tool failed: %1").arg(call.result.text.left(200)), true);
        }
        content.append(createToolResult(call));
    }

    QJsonObject message;
    message["role"] = "user";
    message["content"] = content;
    m_messages.append(message);

    m_retries = 0;
    startRequest();
}

void PDFAssistantClient::finishTurn(const QString& error)
{
    if (!error.isEmpty())
    {
        // The conversation must stay valid for the next question
        abortTurn();
        Q_EMIT errorOccurred(error);
        return;
    }

    m_builder.reset();
    setBusy(false);
    Q_EMIT finished();
}

void PDFAssistantClient::setBusy(bool busy)
{
    if (m_busy != busy)
    {
        m_busy = busy;
        if (!busy && m_pendingContext)
        {
            m_context = std::move(m_pendingContext);
        }
        Q_EMIT busyChanged(busy);
    }
}

}   // namespace pdf
