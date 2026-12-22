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


#include "pdfmarkuplegend.h"
#include "pdfmarkupcolumns.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdfpagestamper.h"
#include "pdfannotation.h"
#include "pdfannotationmanipulator.h"
#include "pdfutils.h"

#include <QJsonArray>
#include <QCoreApplication>
#include <QSet>

#include <cmath>

namespace pdf
{

/// Helper functions of the markup legend
class PDFMarkupLegendHelper
{
public:
    PDFMarkupLegendHelper() = delete;

    /// Padding of the cells relative to the font size
    static constexpr PDFReal PADDING = 0.45;

    /// Height of the rows relative to the font size
    static constexpr PDFReal ROW_HEIGHT = 1.6;

    /// Width of the symbol column relative to the font size
    static constexpr PDFReal SYMBOL_WIDTH = 3.0;

    /// Cap height of Helvetica relative to the font size
    static constexpr PDFReal CAP_HEIGHT = 0.718;

    /// Formats the number for the content stream
    static QByteArray number(PDFReal value);

    /// Appends the color operator
    static void appendColor(QByteArray& stream, const QColor& color, const char* op);

    /// Returns the text of the cell, which can be written by the standard fonts
    static QString getCellText(const QString& text);

    /// Returns the widths of the text columns
    static std::vector<PDFReal> getColumnWidths(const PDFMarkupLegendTable& table, PDFReal fontSize);

    /// Returns the width of the symbol column (or zero, if no row has a symbol)
    static PDFReal getSymbolColumnWidth(const PDFMarkupLegendTable& table, PDFReal fontSize);

    /// Appends the text to the content stream
    static void appendText(QByteArray& stream, const QString& text, bool bold, PDFReal fontSize, const QPointF& position);

    /// Appends the symbol to the content stream
    static void appendSymbol(QByteArray& stream, const PDFMarkupLegendSymbol& symbol, const QRectF& rect, int& appearanceIndex);

    /// Returns the color of the annotation blended with the white paper
    static QColor blendWithPaper(const QColor& color, PDFReal opacity);

    /// Writes the settings into the annotation dictionary
    static PDFObject createSettingsObject(const PDFMarkupLegendSettings& settings);

    /// Reads the settings from the annotation dictionary
    static PDFMarkupLegendSettings readSettings(const PDFDocument* document, const PDFObject& object);

    /// Returns the sum of the values formatted with the unit
    static QString formatMeasurement(PDFReal value, const QString& unit);
};

QByteArray PDFMarkupLegendHelper::number(PDFReal value)
{
    if (std::abs(value) < 0.0005)
    {
        return QByteArray("0");
    }

    QByteArray result = QByteArray::number(value, 'f', 3);
    while (result.endsWith('0'))
    {
        result.chop(1);
    }
    if (result.endsWith('.'))
    {
        result.chop(1);
    }
    return result;
}

void PDFMarkupLegendHelper::appendColor(QByteArray& stream, const QColor& color, const char* op)
{
    stream += number(color.redF()) + ' ' + number(color.greenF()) + ' ' + number(color.blueF()) + ' ' + op + '\n';
}

QString PDFMarkupLegendHelper::getCellText(const QString& text)
{
    QString result = text;
    result.replace(QChar('\t'), QChar(' '));
    result.replace(QChar('\n'), QChar(' '));
    result.replace(QChar('\r'), QChar(' '));
    return PDFPageStamper::getRepresentableText(result);
}

std::vector<PDFReal> PDFMarkupLegendHelper::getColumnWidths(const PDFMarkupLegendTable& table, PDFReal fontSize)
{
    const int columnCount = table.getColumnCount();
    std::vector<PDFReal> widths(columnCount, 2.0 * fontSize);

    for (const PDFMarkupLegendRow& row : table.rows)
    {
        const PDFStampFont font = row.bold ? PDFStampFont::HelveticaBold : PDFStampFont::Helvetica;
        for (int i = 0; i < row.cells.size() && i < columnCount; ++i)
        {
            const PDFReal width = PDFPageStamper::getTextWidth(font, getCellText(row.cells[i]), fontSize) + 2.0 * PADDING * fontSize;
            widths[i] = qMax(widths[i], width);
        }
    }

    return widths;
}

PDFReal PDFMarkupLegendHelper::getSymbolColumnWidth(const PDFMarkupLegendTable& table, PDFReal fontSize)
{
    const bool hasSymbol = std::any_of(table.rows.cbegin(), table.rows.cend(), [](const PDFMarkupLegendRow& row) { return row.symbol.isValid(); });
    return hasSymbol ? SYMBOL_WIDTH * fontSize : 0.0;
}

void PDFMarkupLegendHelper::appendText(QByteArray& stream, const QString& text, bool bold, PDFReal fontSize, const QPointF& position)
{
    const QByteArray encoded = PDFEncoding::convertToEncoding(getCellText(text), PDFEncoding::Encoding::WinAnsi);
    if (encoded.isEmpty())
    {
        return;
    }

    stream += "BT\n";
    stream += (bold ? "/PDF4QT_HelvB " : "/PDF4QT_Helv ") + number(fontSize) + " Tf\n";
    stream += number(position.x()) + ' ' + number(position.y()) + " Td\n";
    stream += '<' + encoded.toHex() + "> Tj\n";
    stream += "ET\n";
}

QColor PDFMarkupLegendHelper::blendWithPaper(const QColor& color, PDFReal opacity)
{
    if (!color.isValid())
    {
        return QColor();
    }

    const PDFReal alpha = qBound(0.0, opacity, 1.0);
    auto blend = [alpha](float component) { return static_cast<float>(qBound(0.0, component * alpha + 1.0 - alpha, 1.0)); };
    return QColor::fromRgbF(blend(color.redF()), blend(color.greenF()), blend(color.blueF()));
}

void PDFMarkupLegendHelper::appendSymbol(QByteArray& stream, const PDFMarkupLegendSymbol& symbol, const QRectF& rect, int& appearanceIndex)
{
    if (!symbol.isValid())
    {
        return;
    }

    stream += "q\n";

    if (symbol.shape == PDFMarkupLegendSymbol::Shape::Appearance)
    {
        // Appearance stream scaled into the cell, aspect ratio is kept
        const QRectF box = symbol.appearanceBox;
        if (box.width() > 0.0 && box.height() > 0.0)
        {
            const PDFReal scale = qMin(rect.width() / box.width(), rect.height() / box.height());
            const PDFReal width = box.width() * scale;
            const PDFReal height = box.height() * scale;
            const PDFReal x = rect.center().x() - width * 0.5 - box.left() * scale;
            const PDFReal y = rect.center().y() - height * 0.5 - box.top() * scale;
            stream += number(scale) + " 0 0 " + number(scale) + ' ' + number(x) + ' ' + number(y) + " cm\n";
            stream += "/PDF4QT_S" + QByteArray::number(appearanceIndex) + " Do\n";
        }
        ++appearanceIndex;
        stream += "Q\n";
        return;
    }

    const PDFReal lineWidth = qBound(0.5, symbol.lineWidth, rect.height() * 0.25);
    stream += number(lineWidth) + " w\n";
    if (!symbol.dashPattern.empty())
    {
        stream += '[';
        for (size_t i = 0; i < symbol.dashPattern.size(); ++i)
        {
            stream += (i > 0 ? " " : "") + number(qMax(symbol.dashPattern[i], 0.0));
        }
        stream += "] 0 d\n";
    }
    if (symbol.strokeColor.isValid())
    {
        appendColor(stream, symbol.strokeColor, "RG");
    }
    if (symbol.fillColor.isValid())
    {
        appendColor(stream, symbol.fillColor, "rg");
    }

    const bool hasFill = symbol.fillColor.isValid();
    const bool hasStroke = symbol.strokeColor.isValid();
    const char* paintOperator = hasFill ? (hasStroke ? "B\n" : "f\n") : "S\n";

    switch (symbol.shape)
    {
        case PDFMarkupLegendSymbol::Shape::Line:
        case PDFMarkupLegendSymbol::Shape::Dimension:
        {
            const PDFReal y = rect.center().y();
            stream += number(rect.left()) + ' ' + number(y) + " m " + number(rect.right()) + ' ' + number(y) + " l S\n";
            if (symbol.shape == PDFMarkupLegendSymbol::Shape::Dimension)
            {
                // End ticks of the dimension line, always solid
                const PDFReal tick = rect.height() * 0.35;
                stream += "[] 0 d\n";
                stream += number(rect.left()) + ' ' + number(y - tick) + " m " + number(rect.left()) + ' ' + number(y + tick) + " l S\n";
                stream += number(rect.right()) + ' ' + number(y - tick) + " m " + number(rect.right()) + ' ' + number(y + tick) + " l S\n";
            }
            break;
        }

        case PDFMarkupLegendSymbol::Shape::Rectangle:
        case PDFMarkupLegendSymbol::Shape::Highlight:
        {
            const QRectF box = symbol.shape == PDFMarkupLegendSymbol::Shape::Highlight ? rect.adjusted(0.0, rect.height() * 0.2, 0.0, -rect.height() * 0.2) : rect;
            stream += number(box.left()) + ' ' + number(box.top()) + ' ' + number(box.width()) + ' ' + number(box.height()) + " re " + paintOperator;
            break;
        }

        case PDFMarkupLegendSymbol::Shape::Ellipse:
        {
            // Ellipse from four Bezier curves
            constexpr PDFReal kappa = 0.5522847498;
            const QPointF c = rect.center();
            const PDFReal rx = rect.width() * 0.5;
            const PDFReal ry = rect.height() * 0.5;
            const PDFReal kx = rx * kappa;
            const PDFReal ky = ry * kappa;

            auto point = [](PDFReal x, PDFReal y) { return number(x) + ' ' + number(y) + ' '; };
            stream += point(c.x() + rx, c.y()) + "m\n";
            stream += point(c.x() + rx, c.y() + ky) + point(c.x() + kx, c.y() + ry) + point(c.x(), c.y() + ry) + "c\n";
            stream += point(c.x() - kx, c.y() + ry) + point(c.x() - rx, c.y() + ky) + point(c.x() - rx, c.y()) + "c\n";
            stream += point(c.x() - rx, c.y() - ky) + point(c.x() - kx, c.y() - ry) + point(c.x(), c.y() - ry) + "c\n";
            stream += point(c.x() + kx, c.y() - ry) + point(c.x() + rx, c.y() - ky) + point(c.x() + rx, c.y()) + "c\n";
            stream += hasFill ? (hasStroke ? "b\n" : "f\n") : "s\n";
            break;
        }

        default:
            break;
    }

    stream += "Q\n";
}

PDFObject PDFMarkupLegendHelper::createSettingsObject(const PDFMarkupLegendSettings& settings)
{
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Scope");
    factory << WrapName(settings.scope == PDFMarkupLegendScope::Document ? "Document" : "Sheet");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("TakeoffOnly");
    factory << settings.takeoffOnly;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Kind");
    factory << settings.showKind;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Count");
    factory << settings.showCount;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Length");
    factory << settings.showLength;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Area");
    factory << settings.showArea;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Total");
    factory << settings.showTotal;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Columns");
    factory.beginArray();
    for (const QString& id : settings.columnIds)
    {
        factory << id;
    }
    factory.endArray();
    factory.endDictionaryItem();
    if (!settings.title.isEmpty())
    {
        factory.beginDictionaryItem("Title");
        factory << settings.title;
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    return factory.takeObject();
}

PDFMarkupLegendSettings PDFMarkupLegendHelper::readSettings(const PDFDocument* document, const PDFObject& object)
{
    PDFMarkupLegendSettings settings;
    const PDFDictionary* dictionary = document->getDictionaryFromObject(object);
    if (!dictionary)
    {
        return settings;
    }

    PDFDocumentDataLoaderDecorator loader(document);
    settings.scope = loader.readNameFromDictionary(dictionary, "Scope") == "Document" ? PDFMarkupLegendScope::Document : PDFMarkupLegendScope::Sheet;
    settings.takeoffOnly = loader.readBooleanFromDictionary(dictionary, "TakeoffOnly", settings.takeoffOnly);
    settings.showKind = loader.readBooleanFromDictionary(dictionary, "Kind", settings.showKind);
    settings.showCount = loader.readBooleanFromDictionary(dictionary, "Count", settings.showCount);
    settings.showLength = loader.readBooleanFromDictionary(dictionary, "Length", settings.showLength);
    settings.showArea = loader.readBooleanFromDictionary(dictionary, "Area", settings.showArea);
    settings.showTotal = loader.readBooleanFromDictionary(dictionary, "Total", settings.showTotal);
    settings.title = loader.readTextStringFromDictionary(dictionary, "Title", QString());

    const PDFObject& columnsObject = document->getObject(dictionary->get("Columns"));
    if (const PDFArray* columns = columnsObject.isArray() ? columnsObject.getArray() : nullptr)
    {
        for (size_t i = 0; i < columns->getCount(); ++i)
        {
            const QString id = loader.readTextString(columns->getItem(i), QString());
            if (!id.isEmpty())
            {
                settings.columnIds << id;
            }
        }
    }

    return settings;
}

QString PDFMarkupLegendHelper::formatMeasurement(PDFReal value, const QString& unit)
{
    const QString text = PDFMarkupsList::formatValue(value);
    return unit.isEmpty() ? text : QString("%1 %2").arg(text, unit);
}

QJsonObject PDFMarkupLegendSettings::toJson() const
{
    QJsonObject object;
    object["scope"] = scope == PDFMarkupLegendScope::Document ? QStringLiteral("document") : QStringLiteral("sheet");
    object["takeoffOnly"] = takeoffOnly;
    object["showKind"] = showKind;
    object["showCount"] = showCount;
    object["showLength"] = showLength;
    object["showArea"] = showArea;
    object["showTotal"] = showTotal;
    object["columns"] = QJsonArray::fromStringList(columnIds);
    object["title"] = title;
    return object;
}

PDFMarkupLegendSettings PDFMarkupLegendSettings::fromJson(const QJsonObject& object)
{
    PDFMarkupLegendSettings settings;
    settings.scope = object.value("scope").toString() == QLatin1String("document") ? PDFMarkupLegendScope::Document : PDFMarkupLegendScope::Sheet;
    settings.takeoffOnly = object.value("takeoffOnly").toBool(settings.takeoffOnly);
    settings.showKind = object.value("showKind").toBool(settings.showKind);
    settings.showCount = object.value("showCount").toBool(settings.showCount);
    settings.showLength = object.value("showLength").toBool(settings.showLength);
    settings.showArea = object.value("showArea").toBool(settings.showArea);
    settings.showTotal = object.value("showTotal").toBool(settings.showTotal);
    for (const QJsonValue& value : object.value("columns").toArray())
    {
        if (!value.toString().isEmpty())
        {
            settings.columnIds << value.toString();
        }
    }
    settings.title = object.value("title").toString();
    return settings;
}

int PDFMarkupLegendTable::getColumnCount() const
{
    int count = 0;
    for (const PDFMarkupLegendRow& row : rows)
    {
        count = qMax(count, int(row.cells.size()));
    }
    return count;
}

QString PDFMarkupLegendTable::getText() const
{
    QStringList lines;
    if (!title.isEmpty())
    {
        lines << title;
    }
    for (const PDFMarkupLegendRow& row : rows)
    {
        lines << row.cells.join(QChar('\t'));
    }
    return lines.join(QChar('\n'));
}

bool PDFMarkupLegend::isLegend(const PDFDictionary* dictionary)
{
    return dictionary && dictionary->hasKey(LEGEND_KEY);
}

bool PDFMarkupLegend::isTable(const PDFDictionary* dictionary)
{
    // Count legends and other tables of the lighting tools carry PDF4QT_LightingTable, maps of the earthwork PDF4QT_CutFillMap
    return dictionary && (dictionary->hasKey(LEGEND_KEY) || dictionary->hasKey("PDF4QT_LightingTable") || dictionary->hasKey("PDF4QT_CutFillMap"));
}

bool PDFMarkupLegend::hasLegends(const PDFDocument* document)
{
    if (!document)
    {
        return false;
    }

    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotationReference : catalog->getPage(pageIndex)->getAnnotations())
        {
            if (isLegend(document->getDictionaryFromObject(document->getObjectByReference(annotationReference))))
            {
                return true;
            }
        }
    }

    return false;
}

PDFMarkupLegend::LegendAnnotations PDFMarkupLegend::scan(const PDFDocument* document)
{
    LegendAnnotations result;
    if (!document)
    {
        return result;
    }

    PDFDocumentDataLoaderDecorator loader(document);
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotationReference : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(annotationReference));
            if (!isLegend(dictionary))
            {
                continue;
            }

            LegendAnnotation legend;
            legend.pageIndex = PDFInteger(pageIndex);
            legend.annotation = annotationReference;
            legend.rect = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
            legend.fontSize = qBound(0.0, loader.readNumberFromDictionary(dictionary, FONT_SIZE_KEY, 0.0), 200.0);
            legend.settings = PDFMarkupLegendHelper::readSettings(document, dictionary->get(LEGEND_KEY));
            result.push_back(std::move(legend));
        }
    }

    return result;
}

PDFMarkupLegend::LegendAnnotation PDFMarkupLegend::findLegend(const PDFDocument* document, PDFObjectReference annotation)
{
    for (const LegendAnnotation& legend : scan(document))
    {
        if (legend.annotation == annotation)
        {
            return legend;
        }
    }
    return LegendAnnotation();
}

QString PDFMarkupLegend::getAutomaticTitle(PDFMarkupLegendScope scope, const QString& sheetName)
{
    if (scope == PDFMarkupLegendScope::Document)
    {
        return QCoreApplication::translate("pdf::PDFMarkupLegend", "MARKUP LEGEND - ALL SHEETS");
    }
    if (!sheetName.isEmpty())
    {
        return QCoreApplication::translate("pdf::PDFMarkupLegend", "MARKUP LEGEND - %1").arg(sheetName.toUpper());
    }
    return QCoreApplication::translate("pdf::PDFMarkupLegend", "MARKUP LEGEND");
}

PDFMarkupLegendSymbol PDFMarkupLegend::getSymbol(const PDFDocument* document, PDFObjectReference annotation, PDFMarkupKind kind)
{
    PDFMarkupLegendSymbol symbol;
    const PDFDictionary* dictionary = document ? document->getDictionaryFromObject(document->getObjectByReference(annotation)) : nullptr;
    if (!dictionary)
    {
        return symbol;
    }

    PDFDocumentDataLoaderDecorator loader(document);
    const QByteArray subtype = loader.readNameFromDictionary(dictionary, "Subtype");
    const PDFReal strokeOpacity = loader.readNumberFromDictionary(dictionary, "CA", 1.0);
    const PDFReal fillOpacity = loader.readNumberFromDictionary(dictionary, "ca", strokeOpacity);
    const std::vector<PDFReal> colorArray = loader.readNumberArrayFromDictionary(dictionary, "C");
    const std::vector<PDFReal> interiorArray = loader.readNumberArrayFromDictionary(dictionary, "IC");
    const QColor color = colorArray.empty() ? QColor() : PDFAnnotation::getDrawColorFromAnnotationColor(colorArray, 1.0);
    const QColor interior = interiorArray.empty() ? QColor() : PDFAnnotation::getFillColorFromAnnotationColor(interiorArray, 1.0);

    // Border width and dash pattern (BS, otherwise Border array)
    symbol.lineWidth = 1.0;
    if (const PDFDictionary* borderStyle = document->getDictionaryFromObject(dictionary->get("BS")))
    {
        symbol.lineWidth = loader.readNumberFromDictionary(borderStyle, "W", 1.0);
        if (loader.readNameFromDictionary(borderStyle, "S") == "D")
        {
            symbol.dashPattern = loader.readNumberArrayFromDictionary(borderStyle, "D", { 3.0 });
        }
    }
    else
    {
        const std::vector<PDFReal> border = loader.readNumberArrayFromDictionary(dictionary, "Border");
        if (border.size() >= 3)
        {
            symbol.lineWidth = border[2];
        }
    }

    // Appearance stream of the counted fixtures, stamps and notes
    if (kind == PDFMarkupKind::Count || kind == PDFMarkupKind::Stamp || kind == PDFMarkupKind::Note)
    {
        if (const PDFDictionary* appearanceDictionary = document->getDictionaryFromObject(dictionary->get("AP")))
        {
            PDFObject normal = appearanceDictionary->get("N");
            PDFObjectReference reference = normal.isReference() ? normal.getReference() : PDFObjectReference();
            const PDFObject& normalObject = document->getObject(normal);
            if (normalObject.isDictionary())
            {
                // Appearance states, the current state is in the AS entry
                const QByteArray state = loader.readNameFromDictionary(dictionary, "AS");
                const PDFObject& stateObject = normalObject.getDictionary()->get(state);
                reference = stateObject.isReference() ? stateObject.getReference() : PDFObjectReference();
            }

            const PDFObject& formObject = reference.isValid() ? document->getObjectByReference(reference) : PDFObject();
            if (formObject.isStream())
            {
                const PDFDictionary* formDictionary = formObject.getStream()->getDictionary();
                const QRectF box = loader.readRectangle(formDictionary->get("BBox"), QRectF()).normalized();
                const QTransform matrix = loader.readMatrixFromDictionary(formDictionary, "Matrix", QTransform());
                const QRectF mappedBox = matrix.mapRect(box);
                if (mappedBox.isValid() && !mappedBox.isEmpty())
                {
                    symbol.shape = PDFMarkupLegendSymbol::Shape::Appearance;
                    symbol.appearance = reference;
                    symbol.appearanceBox = mappedBox;
                    return symbol;
                }
            }
        }
    }

    const QColor stroke = PDFMarkupLegendHelper::blendWithPaper(color.isValid() ? color : QColor(Qt::black), strokeOpacity);
    const QColor fill = PDFMarkupLegendHelper::blendWithPaper(interior, fillOpacity);

    switch (kind)
    {
        case PDFMarkupKind::Length:
            symbol.shape = PDFMarkupLegendSymbol::Shape::Dimension;
            symbol.strokeColor = stroke;
            break;

        case PDFMarkupKind::Line:
        case PDFMarkupKind::Arrow:
        case PDFMarkupKind::Polyline:
        case PDFMarkupKind::Ink:
        case PDFMarkupKind::Angle:
            symbol.shape = PDFMarkupLegendSymbol::Shape::Line;
            symbol.strokeColor = stroke;
            break;

        case PDFMarkupKind::TextMarkup:
            symbol.shape = PDFMarkupLegendSymbol::Shape::Highlight;
            symbol.fillColor = PDFMarkupLegendHelper::blendWithPaper(color.isValid() ? color : QColor(Qt::yellow), subtype == "Highlight" ? qMin(strokeOpacity, 0.5) : strokeOpacity);
            break;

        case PDFMarkupKind::Ellipse:
            symbol.shape = PDFMarkupLegendSymbol::Shape::Ellipse;
            symbol.strokeColor = stroke;
            symbol.fillColor = fill;
            break;

        case PDFMarkupKind::Count:
        case PDFMarkupKind::Stamp:
        case PDFMarkupKind::Note:
            // Without the appearance stream - circle or square of the color
            symbol.shape = subtype == "Circle" ? PDFMarkupLegendSymbol::Shape::Ellipse : PDFMarkupLegendSymbol::Shape::Rectangle;
            symbol.strokeColor = stroke;
            symbol.fillColor = fill.isValid() ? fill : PDFMarkupLegendHelper::blendWithPaper(stroke, 0.3);
            symbol.dashPattern.clear();
            break;

        default:
            symbol.shape = PDFMarkupLegendSymbol::Shape::Rectangle;
            symbol.strokeColor = stroke;
            symbol.fillColor = fill;
            break;
    }

    return symbol;
}

PDFMarkupLegendTable PDFMarkupLegend::createTable(const PDFDocument* document,
                                                  const PDFMarkupsListItems& items,
                                                  const PDFMarkupLegendSettings& settings,
                                                  PDFInteger pageIndex,
                                                  const QString& sheetName)
{
    PDFMarkupLegendTable table;
    table.title = settings.title.isEmpty() ? getAutomaticTitle(settings.scope, sheetName) : settings.title;

    // Markups of the legend
    PDFMarkupsListItems legendItems;
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.hidden || (settings.scope == PDFMarkupLegendScope::Sheet && item.pageIndex != pageIndex))
        {
            continue;
        }

        if (settings.takeoffOnly && item.kind != PDFMarkupKind::Count && item.kind != PDFMarkupKind::Length && item.kind != PDFMarkupKind::Area)
        {
            continue;
        }

        legendItems.push_back(item);

        // The legend of a sheet counts the markups drawn on it, the legend of all
        // sheets is the takeoff of the job with the typical multipliers
        if (settings.scope == PDFMarkupLegendScope::Sheet)
        {
            legendItems.back().multiplier = 1;
        }
    }

    // Perimeters of the areas are not lengths of the takeoff (they would be summed
    // with the lengths of the runs), areas show only the area
    PDFMarkupsSummaryItems summary = PDFMarkupsList::summarize(legendItems);
    for (PDFMarkupsSummaryItem& item : summary)
    {
        if (item.kind == PDFMarkupKind::Area)
        {
            item.hasLength = false;
        }
    }

    const bool hasLength = settings.showLength && std::any_of(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.hasLength; });
    const bool hasArea = settings.showArea && std::any_of(summary.cbegin(), summary.cend(), [](const PDFMarkupsSummaryItem& item) { return item.hasArea; });

    // Custom columns of the settings, which exist in the document
    std::vector<size_t> columnIndices;
    const PDFMarkupColumnsPtr columns = PDFMarkupsList::getColumns(items);
    if (columns)
    {
        for (const QString& id : settings.columnIds)
        {
            for (size_t i = 0; i < columns->size(); ++i)
            {
                if ((*columns)[i].id == id)
                {
                    columnIndices.push_back(i);
                    break;
                }
            }
        }
    }

    PDFMarkupLegendRow header;
    header.bold = true;
    header.cells << QCoreApplication::translate("pdf::PDFMarkupLegend", "Markup");
    table.rightAligned.push_back(false);
    if (settings.showKind)
    {
        header.cells << QCoreApplication::translate("pdf::PDFMarkupLegend", "Kind");
        table.rightAligned.push_back(false);
    }
    if (settings.showCount)
    {
        header.cells << QCoreApplication::translate("pdf::PDFMarkupLegend", "Count");
        table.rightAligned.push_back(true);
    }
    if (hasLength)
    {
        header.cells << QCoreApplication::translate("pdf::PDFMarkupLegend", "Length");
        table.rightAligned.push_back(true);
    }
    if (hasArea)
    {
        header.cells << QCoreApplication::translate("pdf::PDFMarkupLegend", "Area");
        table.rightAligned.push_back(true);
    }
    for (size_t columnIndex : columnIndices)
    {
        const PDFMarkupColumn& column = (*columns)[columnIndex];
        header.cells << column.name;
        table.rightAligned.push_back(column.isNumeric());
    }
    table.rows.push_back(header);

    int totalCount = 0;
    PDFReal totalLength = 0.0;
    PDFReal totalArea = 0.0;
    QSet<QString> lengthUnits;
    QSet<QString> areaUnits;
    std::vector<PDFReal> columnTotals(columnIndices.size(), 0.0);
    std::vector<bool> hasColumnTotal(columnIndices.size(), false);

    for (const PDFMarkupsSummaryItem& summaryItem : summary)
    {
        // The first markup of the row defines the symbol
        auto it = std::find_if(legendItems.cbegin(), legendItems.cend(), [&summaryItem](const PDFMarkupsListItem& item)
        {
            return item.getLabel() == summaryItem.label &&
                   item.kind == summaryItem.kind &&
                   (!item.hasLength() || item.lengthUnit == summaryItem.lengthUnit) &&
                   (!item.hasArea() || item.areaUnit == summaryItem.areaUnit);
        });

        PDFMarkupLegendRow row;
        if (it != legendItems.cend())
        {
            row.symbol = getSymbol(document, it->annotation, it->kind);
        }

        row.cells << summaryItem.label;
        if (settings.showKind)
        {
            row.cells << PDFMarkupsList::getKindName(summaryItem.kind);
        }
        if (settings.showCount)
        {
            row.cells << QString::number(summaryItem.count);
        }
        if (hasLength)
        {
            row.cells << (summaryItem.hasLength ? PDFMarkupLegendHelper::formatMeasurement(summaryItem.length, summaryItem.lengthUnit) : QString());
        }
        if (hasArea)
        {
            row.cells << (summaryItem.hasArea ? PDFMarkupLegendHelper::formatMeasurement(summaryItem.area, summaryItem.areaUnit) : QString());
        }
        for (size_t i = 0; i < columnIndices.size(); ++i)
        {
            const size_t columnIndex = columnIndices[i];
            row.cells << PDFMarkupsList::getColumnTotalText(summaryItem, columnIndex);

            if (columnIndex < summaryItem.columnTotals.size() && !std::isnan(summaryItem.columnTotals[columnIndex]) &&
                (*columns)[columnIndex].total == PDFMarkupColumnTotal::Sum)
            {
                columnTotals[i] += summaryItem.columnTotals[columnIndex];
                hasColumnTotal[i] = true;
            }
        }
        table.rows.push_back(std::move(row));

        totalCount += summaryItem.count;
        if (summaryItem.hasLength)
        {
            totalLength += summaryItem.length;
            lengthUnits.insert(summaryItem.lengthUnit);
        }
        if (summaryItem.hasArea)
        {
            totalArea += summaryItem.area;
            areaUnits.insert(summaryItem.areaUnit);
        }
    }

    if (settings.showTotal)
    {
        // Lengths and areas in different units are not summed up
        PDFMarkupLegendRow totalRow;
        totalRow.bold = true;
        totalRow.cells << QCoreApplication::translate("pdf::PDFMarkupLegend", "Total");
        if (settings.showKind)
        {
            totalRow.cells << QString();
        }
        if (settings.showCount)
        {
            totalRow.cells << QString::number(totalCount);
        }
        if (hasLength)
        {
            totalRow.cells << (lengthUnits.size() == 1 ? PDFMarkupLegendHelper::formatMeasurement(totalLength, *lengthUnits.cbegin()) : QString());
        }
        if (hasArea)
        {
            totalRow.cells << (areaUnits.size() == 1 ? PDFMarkupLegendHelper::formatMeasurement(totalArea, *areaUnits.cbegin()) : QString());
        }
        for (size_t i = 0; i < columnIndices.size(); ++i)
        {
            totalRow.cells << (hasColumnTotal[i] ? PDFMarkupColumnSet::formatNumber((*columns)[columnIndices[i]], columnTotals[i], true) : QString());
        }
        table.rows.push_back(std::move(totalRow));
    }

    return table;
}

PDFReal PDFMarkupLegend::getDefaultFontSize(const QSizeF& pageSize)
{
    // Letter / A4 sheets get 8 pt, ARCH D (24 x 36 in) gets about 11 pt
    const PDFReal shortSide = qMin(pageSize.width(), pageSize.height());
    return qBound(8.0, std::round(shortSide / 150.0), 24.0);
}

QSizeF PDFMarkupLegend::getTableSize(const PDFMarkupLegendTable& table, PDFReal fontSize)
{
    using Helper = PDFMarkupLegendHelper;

    const std::vector<PDFReal> widths = Helper::getColumnWidths(table, fontSize);
    PDFReal width = Helper::getSymbolColumnWidth(table, fontSize);
    for (PDFReal columnWidth : widths)
    {
        width += columnWidth;
    }

    if (!table.title.isEmpty())
    {
        const PDFReal titleWidth = PDFPageStamper::getTextWidth(PDFStampFont::HelveticaBold, Helper::getCellText(table.title), fontSize) + 2.0 * Helper::PADDING * fontSize;
        width = qMax(width, titleWidth);
    }

    const int rowCount = int(table.rows.size()) + (table.title.isEmpty() ? 0 : 1);
    return QSizeF(qMax(width, 2.0 * fontSize), qMax(rowCount, 1) * Helper::ROW_HEIGHT * fontSize);
}

QByteArray PDFMarkupLegend::createContentStream(const PDFMarkupLegendTable& table, PDFReal fontSize)
{
    using Helper = PDFMarkupLegendHelper;

    const QSizeF size = getTableSize(table, fontSize);
    std::vector<PDFReal> widths = Helper::getColumnWidths(table, fontSize);
    const PDFReal symbolWidth = Helper::getSymbolColumnWidth(table, fontSize);
    const PDFReal rowHeight = Helper::ROW_HEIGHT * fontSize;
    const PDFReal padding = Helper::PADDING * fontSize;
    const PDFReal baselineOffset = (rowHeight - Helper::CAP_HEIGHT * fontSize) * 0.5;

    // A long title widens the first column (the labels)
    PDFReal columnsWidth = symbolWidth;
    for (PDFReal width : widths)
    {
        columnsWidth += width;
    }
    if (!widths.empty() && columnsWidth < size.width())
    {
        widths.front() += size.width() - columnsWidth;
    }

    QByteArray stream;
    stream += "q\n";

    // Opaque white background, so the table is readable over the drawing
    stream += "1 g 0 0 " + Helper::number(size.width()) + ' ' + Helper::number(size.height()) + " re f\n";

    PDFReal top = size.height();
    if (!table.title.isEmpty())
    {
        stream += "0.85 g 0 " + Helper::number(top - rowHeight) + ' ' + Helper::number(size.width()) + ' ' + Helper::number(rowHeight) + " re f\n";
        stream += "0 g\n";
        Helper::appendText(stream, table.title, true, fontSize, QPointF(padding, top - rowHeight + baselineOffset));
        top -= rowHeight;
    }

    int appearanceIndex = 0;
    for (const PDFMarkupLegendRow& row : table.rows)
    {
        const PDFReal bottom = top - rowHeight;
        PDFReal x = 0.0;

        if (symbolWidth > 0.0)
        {
            if (row.symbol.isValid())
            {
                const PDFReal symbolHeight = 0.9 * fontSize;
                const bool isWide = row.symbol.shape != PDFMarkupLegendSymbol::Shape::Appearance && row.symbol.shape != PDFMarkupLegendSymbol::Shape::Ellipse;
                const PDFReal symbolSizeX = isWide ? symbolWidth - 2.0 * padding : symbolHeight;
                const QRectF symbolRect(x + (symbolWidth - symbolSizeX) * 0.5, bottom + (rowHeight - symbolHeight) * 0.5, symbolSizeX, symbolHeight);
                Helper::appendSymbol(stream, row.symbol, symbolRect, appearanceIndex);
            }
            x += symbolWidth;
        }

        stream += "0 g\n";
        const PDFStampFont font = row.bold ? PDFStampFont::HelveticaBold : PDFStampFont::Helvetica;
        for (int i = 0; i < int(widths.size()); ++i)
        {
            if (i < row.cells.size() && !row.cells[i].isEmpty())
            {
                const QString& text = row.cells[i];
                PDFReal textX = x + padding;
                const bool rightAligned = i < int(table.rightAligned.size()) && table.rightAligned[i];
                if (rightAligned)
                {
                    textX = x + widths[i] - padding - PDFPageStamper::getTextWidth(font, Helper::getCellText(text), fontSize);
                }
                Helper::appendText(stream, text, row.bold, fontSize, QPointF(textX, bottom + baselineOffset));
            }
            x += widths[i];
        }

        top = bottom;
    }

    // Grid: lines between the rows and the columns, frame
    stream += "0 G 0.4 w\n";
    const int rowLines = int(table.rows.size()) + (table.title.isEmpty() ? 0 : 1);
    for (int i = 1; i < rowLines; ++i)
    {
        const PDFReal y = size.height() - i * rowHeight;
        stream += "0 " + Helper::number(y) + " m " + Helper::number(size.width()) + ' ' + Helper::number(y) + " l S\n";
    }

    const PDFReal gridTop = size.height() - (table.title.isEmpty() ? 0.0 : rowHeight);
    PDFReal x = symbolWidth;
    for (int i = 0; i + 1 < int(widths.size()); ++i)
    {
        x += widths[i];
        stream += Helper::number(x) + " 0 m " + Helper::number(x) + ' ' + Helper::number(gridTop) + " l S\n";
    }
    if (symbolWidth > 0.0 && !widths.empty())
    {
        stream += Helper::number(symbolWidth) + " 0 m " + Helper::number(symbolWidth) + ' ' + Helper::number(gridTop) + " l S\n";
    }

    stream += "0 G 1 w 0.5 0.5 " + Helper::number(size.width() - 1.0) + ' ' + Helper::number(size.height() - 1.0) + " re S\n";
    stream += "Q\n";
    return stream;
}

QTransform PDFMarkupLegend::getRotationMatrix(PageRotation rotation)
{
    // The page is displayed rotated clockwise, so the table is rotated
    // counterclockwise in the page coordinate system (y axis points up)
    switch (rotation)
    {
        case PageRotation::Rotate90:
            return QTransform(0.0, 1.0, -1.0, 0.0, 0.0, 0.0);
        case PageRotation::Rotate180:
            return QTransform(-1.0, 0.0, 0.0, -1.0, 0.0, 0.0);
        case PageRotation::Rotate270:
            return QTransform(0.0, -1.0, 1.0, 0.0, 0.0, 0.0);
        default:
            break;
    }

    return QTransform();
}

QRectF PDFMarkupLegend::getAnnotationRect(const QPointF& topLeft, const QSizeF& size, PageRotation rotation)
{
    const QTransform matrix = getRotationMatrix(rotation);
    const QRectF box = matrix.mapRect(QRectF(QPointF(0.0, 0.0), size));
    const QPointF mappedTopLeft = matrix.map(QPointF(0.0, size.height()));
    return box.translated(topLeft - mappedTopLeft);
}

QPointF PDFMarkupLegend::getTopLeft(const QRectF& rect, PageRotation rotation)
{
    const QTransform matrix = getRotationMatrix(rotation);
    const QRectF box = matrix.mapRect(QRectF(0.0, 0.0, 1.0, 1.0));
    const QPointF mappedTopLeft = matrix.map(QPointF(0.0, 1.0)) - box.topLeft();
    const QRectF r = rect.normalized();
    return QPointF(r.left() + mappedTopLeft.x() * r.width(), r.top() + mappedTopLeft.y() * r.height());
}

PDFObjectReference PDFMarkupLegend::createLegend(PDFDocumentBuilder* builder,
                                                 const PDFDocument* document,
                                                 PDFInteger pageIndex,
                                                 const QPointF& topLeft,
                                                 const PDFMarkupLegendSettings& settings,
                                                 PDFReal fontSize)
{
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || size_t(pageIndex) >= catalog->getPageCount())
    {
        return PDFObjectReference();
    }

    const PDFPage* page = catalog->getPage(pageIndex);
    const PDFObjectReference pageReference = page->getPageReference();
    if (fontSize <= 0.0)
    {
        fontSize = getDefaultFontSize(page->getRotatedMediaBox().size());
    }

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("Annot");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Stamp");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("P");
    factory << pageReference;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << WrapName(STAMP_NAME);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subj");
    factory << QCoreApplication::translate("pdf::PDFMarkupLegend", "Markup Legend");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("CreationDate");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("T");
    factory << PDFAuthorSettings::getAuthorName();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("F");
    factory << PDFInteger(4); // Print
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Rect");
    factory << QRectF(topLeft, QSizeF(1.0, 1.0));
    factory.endDictionaryItem();
    factory.endDictionary();

    const PDFObjectReference annotation = builder->addObject(factory.takeObject());

    factory.beginDictionary();
    factory.beginDictionaryItem("Annots");
    factory.beginArray();
    factory << annotation;
    factory.endArray();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->appendTo(pageReference, factory.takeObject());

    LegendAnnotation legend;
    legend.pageIndex = pageIndex;
    legend.annotation = annotation;
    legend.fontSize = fontSize;
    legend.settings = settings;

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    writeLegend(builder, document, legend, items, PDFMarkupsList::getSheetNames(document), true, &topLeft);
    return annotation;
}

bool PDFMarkupLegend::setSettings(PDFDocumentBuilder* builder, const PDFDocument* document, PDFObjectReference annotation, const PDFMarkupLegendSettings& settings)
{
    LegendAnnotation legend = findLegend(document, annotation);
    if (!legend.annotation.isValid())
    {
        return false;
    }

    legend.settings = settings;
    return writeLegend(builder, document, legend, PDFMarkupsList::collect(document), PDFMarkupsList::getSheetNames(document), true);
}

int PDFMarkupLegend::updateLegends(PDFDocumentBuilder* builder, const PDFDocument* document)
{
    const LegendAnnotations legends = scan(document);
    if (legends.empty())
    {
        return 0;
    }

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    const QStringList sheetNames = PDFMarkupsList::getSheetNames(document);

    int count = 0;
    for (const LegendAnnotation& legend : legends)
    {
        if (writeLegend(builder, document, legend, items, sheetNames, false))
        {
            ++count;
        }
    }
    return count;
}

bool PDFMarkupLegend::writeLegend(PDFDocumentBuilder* builder,
                                  const PDFDocument* document,
                                  const LegendAnnotation& legend,
                                  const PDFMarkupsListItems& items,
                                  const QStringList& sheetNames,
                                  bool force,
                                  const QPointF* topLeftOverride)
{
    const PDFCatalog* catalog = document->getCatalog();
    if (legend.pageIndex < 0 || size_t(legend.pageIndex) >= catalog->getPageCount() || !legend.annotation.isValid())
    {
        return false;
    }

    const PDFPage* page = catalog->getPage(legend.pageIndex);
    const PageRotation rotation = page->getPageRotation();
    const PDFReal fontSize = legend.fontSize > 0.0 ? legend.fontSize : getDefaultFontSize(page->getRotatedMediaBox().size());
    const QPointF topLeft = topLeftOverride ? *topLeftOverride : getTopLeft(legend.rect, rotation);
    const QString sheetName = legend.pageIndex < sheetNames.size() ? sheetNames[legend.pageIndex] : QString();

    const PDFMarkupLegendTable table = createTable(document, items, legend.settings, legend.pageIndex, sheetName);
    const QSizeF size = getTableSize(table, fontSize);
    const QRectF rect = getAnnotationRect(topLeft, size, rotation);
    const QByteArray content = createContentStream(table, fontSize);

    // Appearance streams of the symbols
    std::vector<PDFObjectReference> appearances;
    for (const PDFMarkupLegendRow& row : table.rows)
    {
        if (row.symbol.shape == PDFMarkupLegendSymbol::Shape::Appearance)
        {
            appearances.push_back(row.symbol.appearance);
        }
    }

    // Legends are updated after each modification of the markups: a legend
    // showing the same content at the same place is not written again, and
    // the appearance stream of a changed legend is replaced in its object
    PDFObjectReference existingForm;
    PDFDocumentDataLoaderDecorator loader(document);
    if (const PDFDictionary* dictionary = document->getDictionaryFromObject(document->getObjectByReference(legend.annotation)))
    {
        if (const PDFDictionary* appearanceDictionary = document->getDictionaryFromObject(dictionary->get("AP")))
        {
            const PDFObject& normalAppearance = appearanceDictionary->get("N");
            const PDFObject& normalObject = normalAppearance.isReference() ? document->getObjectByReference(normalAppearance.getReference()) : PDFObject();
            if (normalObject.isStream())
            {
                existingForm = normalAppearance.getReference();

                if (!force)
                {
                    const QRectF existingRect = loader.readRectangle(dictionary->get("Rect"), QRectF());
                    const bool isSameRect = qAbs(rect.left() - existingRect.left()) < 0.01 && qAbs(rect.top() - existingRect.top()) < 0.01 &&
                                            qAbs(rect.right() - existingRect.right()) < 0.01 && qAbs(rect.bottom() - existingRect.bottom()) < 0.01;

                    std::vector<PDFObjectReference> existingAppearances;
                    const PDFDictionary* formDictionary = normalObject.getStream()->getDictionary();
                    if (const PDFDictionary* resources = document->getDictionaryFromObject(formDictionary->get("Resources")))
                    {
                        if (const PDFDictionary* xobjects = document->getDictionaryFromObject(resources->get("XObject")))
                        {
                            for (size_t i = 0; i < appearances.size(); ++i)
                            {
                                const PDFObject& item = xobjects->get(QByteArray("PDF4QT_S") + QByteArray::number(int(i)));
                                existingAppearances.push_back(item.isReference() ? item.getReference() : PDFObjectReference());
                            }
                        }
                    }

                    if (isSameRect && existingAppearances == appearances && document->getDecodedStream(normalObject.getStream()) == content)
                    {
                        return false;
                    }
                }

                if (PDFAnnotationManipulator::isAppearanceStreamShared(document, legend.annotation, existingForm))
                {
                    // Copies of a legend (on the other sheets) share its appearance stream,
                    // but each of them shows the markups of its sheet
                    existingForm = PDFObjectReference();
                }
            }
        }
    }

    const QTransform matrix = getRotationMatrix(rotation);

    auto writeFont = [](PDFObjectFactory& factory, const char* baseFont)
    {
        factory.beginDictionary();
        factory.beginDictionaryItem("Type");
        factory << WrapName("Font");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Subtype");
        factory << WrapName("Type1");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("BaseFont");
        factory << WrapName(baseFont);
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Encoding");
        factory << WrapName("WinAnsiEncoding");
        factory.endDictionaryItem();
        factory.endDictionary();
    };

    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem("Type");
    factory << WrapName("XObject");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Subtype");
    factory << WrapName("Form");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("BBox");
    factory << QRectF(QPointF(0.0, 0.0), size);
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Matrix");
    factory.beginArray();
    factory << matrix.m11() << matrix.m12() << matrix.m21() << matrix.m22() << matrix.dx() << matrix.dy();
    factory.endArray();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Resources");
    factory.beginDictionary();
    factory.beginDictionaryItem("Font");
    factory.beginDictionary();
    factory.beginDictionaryItem("PDF4QT_Helv");
    writeFont(factory, "Helvetica");
    factory.endDictionaryItem();
    factory.beginDictionaryItem("PDF4QT_HelvB");
    writeFont(factory, "Helvetica-Bold");
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    if (!appearances.empty())
    {
        factory.beginDictionaryItem("XObject");
        factory.beginDictionary();
        for (size_t i = 0; i < appearances.size(); ++i)
        {
            factory.beginDictionaryItem(QByteArray("PDF4QT_S") + QByteArray::number(int(i)));
            factory << appearances[i];
            factory.endDictionaryItem();
        }
        factory.endDictionary();
        factory.endDictionaryItem();
    }
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Length");
    factory << PDFInteger(content.size());
    factory.endDictionaryItem();
    factory.endDictionary();

    PDFObject formDictionaryObject = factory.takeObject();
    const PDFDictionary* formDictionary = formDictionaryObject.getDictionary();
    Q_ASSERT(formDictionary);
    PDFObject formObject = PDFObject::createStream(PDFStream(PDFDictionaryBuilder(*formDictionary), QByteArray(content)));
    PDFObjectReference form = existingForm;
    if (form.isValid())
    {
        builder->setObject(form, std::move(formObject));
    }
    else
    {
        form = builder->addObject(std::move(formObject));
    }

    factory.beginDictionary();
    factory.beginDictionaryItem("Rect");
    factory << rect;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("AP");
    factory.beginDictionary();
    factory.beginDictionaryItem("N");
    factory << form;
    factory.endDictionaryItem();
    factory.endDictionary();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Contents");
    factory << table.getText();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("M");
    factory << WrapCurrentDateTime();
    factory.endDictionaryItem();
    factory.beginDictionaryItem(FONT_SIZE_KEY);
    factory << fontSize;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(legend.annotation, factory.takeObject());

    // Settings are replaced as a whole (mergeTo merges the dictionaries)
    factory.beginDictionary();
    factory.beginDictionaryItem(LEGEND_KEY);
    factory << PDFObject();
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(legend.annotation, factory.takeObject());
    builder->mergeTo(legend.annotation, [&]()
    {
        PDFObjectFactory settingsFactory;
        settingsFactory.beginDictionary();
        settingsFactory.beginDictionaryItem(LEGEND_KEY);
        settingsFactory << PDFMarkupLegendHelper::createSettingsObject(legend.settings);
        settingsFactory.endDictionaryItem();
        settingsFactory.endDictionary();
        return settingsFactory.takeObject();
    }());
    return true;
}

}   // namespace pdf
