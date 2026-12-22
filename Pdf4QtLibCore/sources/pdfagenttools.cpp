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


#include "pdfagenttools.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfmarkupslist.h"
#include "pdfrenderer.h"
#include "pdfutils.h"
#include "pdfxlsxwriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>

#include "pdfdbgheap.h"

namespace pdf
{

/// Implementation of the tools changing the markups
class PDFAgentDocumentToolsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdf::PDFAgentDocumentToolsHelper)

public:
    PDFAgentDocumentToolsHelper() = delete;

    static QStringList getMarkupKinds()
    {
        return { QStringLiteral("cloud"), QStringLiteral("rectangle"), QStringLiteral("ellipse"), QStringLiteral("polygon"),
                 QStringLiteral("polyline"), QStringLiteral("line"), QStringLiteral("arrow"), QStringLiteral("text_box"),
                 QStringLiteral("note"), QStringLiteral("highlight") };
    }

    static QStringList getStatusNames()
    {
        return { QStringLiteral("open"), QStringLiteral("accepted"), QStringLiteral("rejected"), QStringLiteral("cancelled"), QStringLiteral("done") };
    }

    static PDFAssistantToolResult addMarkup(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult removeMarkups(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult setMarkupStatus(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input);
    static PDFAssistantToolResult exportTakeoff(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input);

    static PDFInteger getPageIndex(const PDFDocument* document, const QJsonObject& input, QString* errorMessage)
    {
        const PDFInteger pageCount = document ? PDFInteger(document->getCatalog()->getPageCount()) : 0;
        const QJsonValue value = input.value("page");
        const PDFInteger page = value.isDouble() ? PDFInteger(value.toDouble()) : value.toString().toLongLong();
        if (page < 1 || page > pageCount)
        {
            *errorMessage = tr("The page must be a number from 1 to %1.").arg(pageCount);
            return -1;
        }
        return page - 1;
    }
};

QTransform PDFAgentDocumentTools::getViewToPageMatrix(const PDFDocument* document, PDFInteger pageIndex)
{
    const PDFPage* page = (document && pageIndex >= 0 && pageIndex < PDFInteger(document->getCatalog()->getPageCount())) ? document->getCatalog()->getPage(pageIndex) : nullptr;
    if (!page)
    {
        return QTransform();
    }

    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    const PageRotation rotation = page->getPageRotation();
    const QRectF rotatedBox = PDFPage::getRotatedBox(cropBox, rotation);
    return PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, QRectF(0.0, 0.0, 1.0, 1.0), rotation).inverted();
}

QColor PDFAgentDocumentTools::getColor(const QJsonObject& input, const QString& key, const QColor& defaultColor)
{
    const QString text = input.value(key).toString().trimmed();
    if (text.isEmpty())
    {
        return defaultColor;
    }

    QColor color = QColor::fromString(text);
    return color.isValid() ? color : defaultColor;
}

std::vector<PDFObjectReference> PDFAgentDocumentTools::getMarkups(const PDFDocument* document, const QJsonObject& input, QString* errorMessage)
{
    std::vector<PDFObjectReference> result;

    QJsonArray ids = input.value("ids").toArray();
    if (ids.isEmpty() && input.contains("id"))
    {
        ids.append(input.value("id"));
    }

    if (ids.isEmpty())
    {
        *errorMessage = PDFAgentDocumentToolsHelper::tr("Give the ids of the markups (the id column of list_markups).");
        return result;
    }

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    QStringList unknownIds;
    for (const QJsonValue& value : ids)
    {
        const PDFInteger objectNumber = value.isDouble() ? PDFInteger(value.toDouble()) : value.toString().toLongLong();
        auto it = std::find_if(items.cbegin(), items.cend(), [objectNumber](const PDFMarkupsListItem& item) { return item.annotation.objectNumber == objectNumber; });
        if (it == items.cend())
        {
            unknownIds << (value.isDouble() ? QString::number(objectNumber) : value.toString());
            continue;
        }

        if (std::find(result.cbegin(), result.cend(), it->annotation) == result.cend())
        {
            result.push_back(it->annotation);
        }
    }

    if (!unknownIds.isEmpty())
    {
        *errorMessage = PDFAgentDocumentToolsHelper::tr("No markup has the id %1. Use list_markups to get the ids.").arg(unknownIds.join(QStringLiteral(", ")));
        result.clear();
    }

    return result;
}

PDFAssistantTools PDFAgentDocumentTools::createTools(const PDFAgentEditor& editor)
{
    using Helper = PDFAgentDocumentToolsHelper;
    PDFAssistantTools tools;

    {
        QJsonObject properties;
        properties["page"] = PDFAssistantDocumentTools::getPageSchema(QStringLiteral("1-based page number"));
        QJsonObject kind = PDFAssistantDocumentTools::createProperty(QStringLiteral("string"),
                                                                     QStringLiteral("cloud (revision cloud around the region or the points), rectangle, ellipse, polygon (points), "
                                                                                    "polyline (points), line and arrow (two points, the arrow points to the second one), "
                                                                                    "text_box (text written on the sheet in the region), note (sticky note at the top left corner of the region), "
                                                                                    "highlight (region)"));
        kind["enum"] = QJsonArray::fromStringList(Helper::getMarkupKinds());
        properties["kind"] = kind;
        properties["region"] = PDFAssistantDocumentTools::getRegionSchema(QStringLiteral("Region of a cloud, rectangle, ellipse, text box, note or highlight"));
        properties["points"] = PDFAssistantDocumentTools::getPointsSchema(QStringLiteral("Points of a cloud, polygon, polyline, line or arrow, [x, y] fractions of the displayed page"));
        properties["comment"] = PDFAssistantDocumentTools::createProperty(QStringLiteral("string"), QStringLiteral("Comment of the markup (the text of a text box or a note)"));
        properties["subject"] = PDFAssistantDocumentTools::createProperty(QStringLiteral("string"), QStringLiteral("Subject, which is the label of the markup in the takeoff summary"));
        properties["color"] = PDFAssistantDocumentTools::createProperty(QStringLiteral("string"), QStringLiteral("Color, #RRGGBB or a name (red, blue, ...), red by default"));
        properties["width"] = PDFAssistantDocumentTools::createProperty(QStringLiteral("number"), QStringLiteral("Width of the line in points, 1.5 by default"));

        PDFAssistantTool tool;
        tool.name = QStringLiteral("add_markup");
        tool.description = QStringLiteral("Adds a markup to a page of the document in the editor (one step of the undo history). Returns the id of the markup.");
        tool.inputSchema = PDFAssistantDocumentTools::createSchema(properties, { QStringLiteral("page"), QStringLiteral("kind") });
        tool.mainThread = true;
        tool.handler = [editor](PDFAssistantToolContext& context, const QJsonObject& input) { return Helper::addMarkup(editor, context, input); };
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject ids;
        ids["type"] = "array";
        ids["items"] = QJsonObject({ { "type", "integer" } });
        ids["description"] = QStringLiteral("Ids of the markups (the id column of list_markups)");

        QJsonObject properties;
        properties["ids"] = ids;

        PDFAssistantTool tool;
        tool.name = QStringLiteral("remove_markups");
        tool.description = QStringLiteral("Removes markups (with their comments and replies) from the document in the editor, in one step of the undo history.");
        tool.inputSchema = PDFAssistantDocumentTools::createSchema(properties, { QStringLiteral("ids") });
        tool.mainThread = true;
        tool.handler = [editor](PDFAssistantToolContext& context, const QJsonObject& input) { return Helper::removeMarkups(editor, context, input); };
        tools.push_back(std::move(tool));

        QJsonObject status = PDFAssistantDocumentTools::createProperty(QStringLiteral("string"), QStringLiteral("Review status"));
        status["enum"] = QJsonArray::fromStringList(Helper::getStatusNames());
        properties["status"] = status;

        PDFAssistantTool statusTool;
        statusTool.name = QStringLiteral("set_markup_status");
        statusTool.description = QStringLiteral("Sets the review status of markups (the Status column of the Markups List).");
        statusTool.inputSchema = PDFAssistantDocumentTools::createSchema(properties, { QStringLiteral("ids"), QStringLiteral("status") });
        statusTool.mainThread = true;
        statusTool.handler = [editor](PDFAssistantToolContext& context, const QJsonObject& input) { return Helper::setMarkupStatus(editor, context, input); };
        tools.push_back(std::move(statusTool));
    }

    {
        QJsonObject properties;
        properties["path"] = PDFAssistantDocumentTools::createProperty(QStringLiteral("string"), QStringLiteral("Full path of the written file; its extension .xlsx, .csv or .pdf chooses the format"));
        properties["overwrite"] = PDFAssistantDocumentTools::createProperty(QStringLiteral("boolean"), QStringLiteral("Replace an existing file (default false)"));

        PDFAssistantTool tool;
        tool.name = QStringLiteral("export_takeoff");
        tool.description = QStringLiteral("Writes the takeoff of the document: an Excel workbook (summary with formulas and all markups), "
                                          "a CSV file of the markups, or a PDF report.");
        tool.inputSchema = PDFAssistantDocumentTools::createSchema(properties, { QStringLiteral("path") });
        tool.handler = [editor](PDFAssistantToolContext& context, const QJsonObject& input) { return Helper::exportTakeoff(editor, context, input); };
        tool.mainThread = true; // The user can be asked
        tool.writesFiles = true;
        tools.push_back(std::move(tool));
    }

    return tools;
}

PDFAssistantToolResult PDFAgentDocumentToolsHelper::addMarkup(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(context);

    const PDFDocument* document = editor.getDocument ? editor.getDocument() : nullptr;
    if (!document)
    {
        return PDFAssistantToolResult::createError(tr("No document is open."));
    }

    QString errorMessage;
    const PDFInteger pageIndex = getPageIndex(document, input, &errorMessage);
    if (pageIndex < 0)
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    const QString kind = input.value("kind").toString().trimmed().toLower();
    if (!getMarkupKinds().contains(kind))
    {
        return PDFAssistantToolResult::createError(tr("Unknown kind of the markup '%1', use one of: %2.").arg(kind, getMarkupKinds().join(QStringLiteral(", "))));
    }

    const bool usesPoints = kind == QLatin1String("polygon") || kind == QLatin1String("polyline") || kind == QLatin1String("line") || kind == QLatin1String("arrow") ||
                            (kind == QLatin1String("cloud") && input.contains("points"));
    const QTransform viewToPage = PDFAgentDocumentTools::getViewToPageMatrix(document, pageIndex);

    QPolygonF pagePolygon;
    QRectF pageRect;
    if (usesPoints)
    {
        const int minimalCount = (kind == QLatin1String("polygon") || kind == QLatin1String("cloud")) ? 3 : 2;
        std::vector<QPointF> points;
        if (!PDFAssistantDocumentTools::getPoints(input, &points, minimalCount, &errorMessage))
        {
            return PDFAssistantToolResult::createError(errorMessage);
        }

        if ((kind == QLatin1String("line") || kind == QLatin1String("arrow")) && points.size() != 2)
        {
            return PDFAssistantToolResult::createError(tr("A line or an arrow needs exactly 2 points."));
        }

        for (const QPointF& point : points)
        {
            pagePolygon << viewToPage.map(point);
        }
        pageRect = pagePolygon.boundingRect();
    }
    else
    {
        if (!input.contains("region"))
        {
            return PDFAssistantToolResult::createError(tr("The region of the markup is missing."));
        }

        QRectF region;
        if (!PDFAssistantDocumentTools::getRegion(input, &region, &errorMessage))
        {
            return PDFAssistantToolResult::createError(errorMessage);
        }

        pagePolygon = viewToPage.map(QPolygonF(region));
        if (pagePolygon.isClosed())
        {
            pagePolygon.removeLast();
        }
        pageRect = pagePolygon.boundingRect();
    }

    const QColor color = PDFAgentDocumentTools::getColor(input, QStringLiteral("color"), kind == QLatin1String("highlight") ? QColor(Qt::yellow) : QColor(Qt::red));
    const PDFReal width = qBound(0.1, input.value("width").toDouble(1.5), 72.0);
    const QString comment = input.value("comment").toString();
    const QString subject = input.value("subject").toString();
    const QString author = PDFAuthorSettings::getAuthorName();

    PDFDocumentModifier modifier(document);
    PDFDocumentBuilder* builder = modifier.getBuilder();
    const PDFObjectReference page = document->getCatalog()->getPage(pageIndex)->getPageReference();

    PDFObjectReference annotation;
    if (kind == QLatin1String("cloud") || kind == QLatin1String("polygon"))
    {
        QPolygonF polygon = pagePolygon;
        if (!polygon.isClosed())
        {
            polygon << polygon.front();
        }
        annotation = builder->createAnnotationPolygon(page, polygon, width, QColor(), color, author, subject, comment);
        if (kind == QLatin1String("cloud"))
        {
            builder->setAnnotationCloudyBorder(annotation, 1.0);
        }
    }
    else if (kind == QLatin1String("rectangle"))
    {
        annotation = builder->createAnnotationSquare(page, pageRect, width, QColor(), color, author, subject, comment);
    }
    else if (kind == QLatin1String("ellipse"))
    {
        annotation = builder->createAnnotationCircle(page, pageRect, width, QColor(), color, author, subject, comment);
    }
    else if (kind == QLatin1String("polyline"))
    {
        annotation = builder->createAnnotationPolyline(page, pagePolygon, width, QColor(), color, author, subject, comment, AnnotationLineEnding::None, AnnotationLineEnding::None);
    }
    else if (kind == QLatin1String("line") || kind == QLatin1String("arrow"))
    {
        const AnnotationLineEnding endLineEnding = kind == QLatin1String("arrow") ? AnnotationLineEnding::ClosedArrow : AnnotationLineEnding::None;
        annotation = builder->createAnnotationLine(page, QRectF(), pagePolygon.front(), pagePolygon.back(), width, color, color, author, subject, comment, AnnotationLineEnding::None, endLineEnding);
    }
    else if (kind == QLatin1String("text_box"))
    {
        if (comment.trimmed().isEmpty())
        {
            return PDFAssistantToolResult::createError(tr("The text of the text box (comment) is missing."));
        }
        annotation = builder->createAnnotationFreeText(page, pageRect, author, subject, comment, TextAlignment(Qt::AlignLeft | Qt::AlignTop));
    }
    else if (kind == QLatin1String("note"))
    {
        // Sticky note at the top left corner of the region, as it is displayed
        QRectF region;
        PDFAssistantDocumentTools::getRegion(input, &region, nullptr);
        const QPointF topLeft = viewToPage.map(region.topLeft());
        annotation = builder->createAnnotationText(page, QRectF(topLeft.x(), topLeft.y() - 24.0, 24.0, 24.0), TextAnnotationIcon::Comment, author, subject, comment, false);
    }
    else if (kind == QLatin1String("highlight"))
    {
        annotation = builder->createAnnotationHighlight(page, pageRect, color, author, subject, comment);
    }

    if (!annotation.isValid())
    {
        return PDFAssistantToolResult::createError(tr("The markup can't be created."));
    }

    builder->setAnnotationColor(annotation, color);
    builder->updateAnnotationAppearanceStreams(annotation);
    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return PDFAssistantToolResult::createError(tr("The markup can't be created."));
    }
    editor.applyModification(modifier);

    PDFAssistantToolResult result;
    result.text = tr("Added the %1 markup with id %2 on page %3.").arg(kind).arg(annotation.objectNumber).arg(pageIndex + 1);
    result.activity = tr("Added a %1 on page %2").arg(QString(kind).replace('_', ' ')).arg(pageIndex + 1);
    return result;
}

PDFAssistantToolResult PDFAgentDocumentToolsHelper::removeMarkups(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(context);

    const PDFDocument* document = editor.getDocument ? editor.getDocument() : nullptr;
    if (!document)
    {
        return PDFAssistantToolResult::createError(tr("No document is open."));
    }

    QString errorMessage;
    const std::vector<PDFObjectReference> annotations = PDFAgentDocumentTools::getMarkups(document, input, &errorMessage);
    if (annotations.empty())
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    PDFDocumentModifier modifier(document);
    for (const PDFObjectReference annotation : annotations)
    {
        auto it = std::find_if(items.cbegin(), items.cend(), [annotation](const PDFMarkupsListItem& item) { return item.annotation == annotation; });
        const PDFPage* page = document->getCatalog()->getPage(it->pageIndex);
        if (page)
        {
            modifier.getBuilder()->removeAnnotation(page->getPageReference(), annotation);
        }
    }

    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return PDFAssistantToolResult::createError(tr("The markups can't be removed."));
    }
    editor.applyModification(modifier);

    PDFAssistantToolResult result;
    result.text = tr("Removed %1 markups.").arg(annotations.size());
    result.activity = result.text;
    return result;
}

PDFAssistantToolResult PDFAgentDocumentToolsHelper::setMarkupStatus(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(context);

    const PDFDocument* document = editor.getDocument ? editor.getDocument() : nullptr;
    if (!document)
    {
        return PDFAssistantToolResult::createError(tr("No document is open."));
    }

    const int statusIndex = getStatusNames().indexOf(input.value("status").toString().trimmed().toLower());
    if (statusIndex < 0)
    {
        return PDFAssistantToolResult::createError(tr("Unknown status, use one of: %1.").arg(getStatusNames().join(QStringLiteral(", "))));
    }

    QString errorMessage;
    const std::vector<PDFObjectReference> annotations = PDFAgentDocumentTools::getMarkups(document, input, &errorMessage);
    if (annotations.empty())
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    const PDFMarkupStatus status = static_cast<PDFMarkupStatus>(statusIndex);
    const QString author = PDFAuthorSettings::getAuthorName();
    PDFDocumentModifier modifier(document);
    for (const PDFObjectReference annotation : annotations)
    {
        PDFMarkupsList::setStatus(modifier.getBuilder(), annotation, status, author);
    }

    modifier.markAnnotationsChanged();
    if (!modifier.finalize())
    {
        return PDFAssistantToolResult::createError(tr("The status can't be set."));
    }
    editor.applyModification(modifier);

    PDFAssistantToolResult result;
    result.text = tr("Status of %1 markups set to %2.").arg(annotations.size()).arg(PDFMarkupsList::getStatusName(status));
    result.activity = result.text;
    return result;
}

PDFAssistantToolResult PDFAgentDocumentToolsHelper::exportTakeoff(const PDFAgentEditor& editor, PDFAssistantToolContext& context, const QJsonObject& input)
{
    const QString path = input.value("path").toString().trimmed();
    const QFileInfo fileInfo(path);
    if (path.isEmpty() || fileInfo.isRelative())
    {
        return PDFAssistantToolResult::createError(tr("Give the full path of the file."));
    }

    const QString suffix = fileInfo.suffix().toLower();
    if (suffix != QLatin1String("xlsx") && suffix != QLatin1String("csv") && suffix != QLatin1String("pdf"))
    {
        return PDFAssistantToolResult::createError(tr("The extension of the file must be .xlsx, .csv or .pdf."));
    }

    // Must be the first, which touches the file
    if (editor.confirmFileAccess && !editor.confirmFileAccess(path))
    {
        return PDFAssistantToolResult::createError(tr("The user did not allow the file %1.").arg(QDir::toNativeSeparators(path)));
    }

    if (!fileInfo.absoluteDir().exists())
    {
        return PDFAssistantToolResult::createError(tr("The folder %1 doesn't exist.").arg(QDir::toNativeSeparators(fileInfo.absolutePath())));
    }

    if (fileInfo.exists() && !input.value("overwrite").toBool(false))
    {
        return PDFAssistantToolResult::createError(tr("The file %1 already exists. Use another name, or set overwrite to true.").arg(QDir::toNativeSeparators(path)));
    }

    if (fileInfo.exists() && editor.confirmOverwrite && !editor.confirmOverwrite(path))
    {
        return PDFAssistantToolResult::createError(tr("The user did not allow to replace the file %1. Use another name.").arg(QDir::toNativeSeparators(path)));
    }

    const QString title = context.getFileName().isEmpty() ? tr("Takeoff") : QFileInfo(context.getFileName()).completeBaseName();
    const PDFMarkupsListItems items = PDFMarkupsList::collect(context.getDocument());

    QString errorMessage;
    if (suffix == QLatin1String("xlsx"))
    {
        const PDFXlsxWorkbook workbook = PDFMarkupsList::createTakeoffWorkbook(items, title);
        if (!workbook.writeFile(path, false, &errorMessage))
        {
            return PDFAssistantToolResult::createError(errorMessage);
        }
    }
    else if (suffix == QLatin1String("csv"))
    {
        const QByteArray data = QByteArray("\xEF\xBB\xBF") + PDFMarkupsList::createCsv(PDFMarkupsList::createTable(items)).toUtf8();
        QSaveFile file(path);
        if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
        {
            return PDFAssistantToolResult::createError(tr("The file can't be written: %1").arg(file.errorString()));
        }
    }
    else if (!PDFMarkupsList::writePdfReport(path, title, items, &errorMessage))
    {
        return PDFAssistantToolResult::createError(errorMessage);
    }

    PDFAssistantToolResult result;
    result.text = tr("Wrote the takeoff of %1 markups to %2.").arg(items.size()).arg(QDir::toNativeSeparators(path));
    result.activity = tr("Exported the takeoff to %1").arg(fileInfo.fileName());
    return result;
}

}   // namespace pdf
