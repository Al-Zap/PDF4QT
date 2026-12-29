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

#include "pdfpricelist.h"
#include "pdfdocxexporter.h"

#include <QFile>
#include <QLocale>
#include <QFileInfo>
#include <QStringDecoder>
#include <QXmlStreamReader>
#include <QRegularExpression>
#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>

namespace pdf
{

/// Helper functions of the price list import
class PDFPriceListImportHelper
{
public:
    PDFPriceListImportHelper() = delete;

    /// Returns the cells of the CSV text with the separator
    static std::vector<QStringList> parseCsv(const QString& text, QChar separator);

    /// Detects the separator of the CSV text from its first lines
    static QChar detectSeparator(const QString& text);

    /// Returns the index of the column of the cell reference (B12 = 1)
    static int getColumnIndex(QStringView reference);

    /// Reads the text of the element (all its <t> elements), the reader is at the start element
    static QString readText(QXmlStreamReader& reader);

    /// Reads the shared strings of the workbook
    static QStringList readSharedStrings(const QByteArray& data);

    /// Format of the numbers of a cell style
    enum class NumberFormat
    {
        Other,
        Percent,
        DateTime
    };

    /// Returns the format of the numbers of a number format code (0.00%, m/d/yyyy)
    static NumberFormat getNumberFormat(const QString& formatCode);

    /// Returns the format of the numbers of a built-in number format of the workbooks
    static NumberFormat getBuiltInNumberFormat(int numberFormatId);

    /// Reads the formats of the numbers of the cell styles (cellXfs of the styles part)
    static std::vector<NumberFormat> readCellStyles(const QByteArray& data);

    /// Reads the rows of the worksheet and the cells shown as a percent, a date or a time
    static void readWorksheet(const QByteArray& data, const QStringList& sharedStrings, const std::vector<NumberFormat>& cellStyles, PDFPriceListSheet& sheet);

    /// Normalized text of a caption of a column (lower case, only letters, digits, # and spaces)
    static QString normalizeCaption(const QString& text);

    /// Returns the column of the caption and its score (higher wins), or LastColumn
    static PDFPriceListColumn getCaptionColumn(const QString& caption, int& score);

    /// Returns the quantity of the unit of the list and the unit of the item, which it
    /// gives after the quantity is removed (CFT, 100 ft and 100' -> 100 and ft, C -> 100
    /// and empty, HRS -> 1 and hr). Units of the same meaning have the same text.
    static std::pair<PDFReal, QString> splitUnit(const QString& unit);

    /// Returns the text of the unit common for the units of the same meaning (EACH, PCS -> ea,
    /// LF -> ft, CU YD -> cy), other units are returned in lower case
    static QString getCommonUnit(const QString& unit);

    /// Returns the key of a name for the matching (letter case and repeated spaces are ignored)
    static QString getNameKey(const QString& name) { return name.simplified().toCaseFolded(); }

    /// Removes the leading slash or "per" of the unit (/C, per M)
    static QString stripPer(const QString& unit);

    /// Returns true, if the quote at the position opens a quoted cell. Only a quote at the
    /// start of a cell does, a quote inside of a cell is an inch mark (3/4" EMT).
    static bool isOpeningQuote(const QString& cell) { return cell.trimmed().isEmpty(); }

    /// Returns true, if the quote at the position closes a quoted cell (a separator or
    /// the end of the row follows)
    static bool isClosingQuote(const QString& text, qsizetype position, QChar separator);

    /// Returns true, if the caption names a price as well as a unit (Price UOM, Price Unit,
    /// Price Per), so the cells tell, what the column is
    static bool isPriceOrUnitCaption(const QString& caption);

    /// Returns true, if most of the cells below the header are prices
    static bool isPriceColumn(const PDFPriceListSheet& sheet, int headerRow, int column);

    /// Returns the cell of the row, or an empty text
    static QString getCell(const QStringList& row, int column);
};

bool PDFPriceListImportHelper::isClosingQuote(const QString& text, qsizetype position, QChar separator)
{
    for (qsizetype i = position + 1; i < text.size(); ++i)
    {
        const QChar c = text[i];
        if (c == separator || c == '\r' || c == '\n')
        {
            return true;
        }
        if (!c.isSpace())
        {
            return false;
        }
    }
    return true;
}

std::vector<QStringList> PDFPriceListImportHelper::parseCsv(const QString& text, QChar separator)
{
    std::vector<QStringList> rows;
    QStringList row;
    QString cell;
    bool inQuotes = false;
    bool rowHasData = false;

    const qsizetype length = text.size();
    for (qsizetype i = 0; i < length; ++i)
    {
        const QChar c = text[i];
        if (inQuotes)
        {
            if (c == '"')
            {
                if (i + 1 < length && text[i + 1] == '"')
                {
                    cell += '"';
                    ++i;
                }
                else if (isClosingQuote(text, i, separator))
                {
                    inQuotes = false;
                }
                else
                {
                    // An inch mark, which the writer of the file did not double
                    cell += c;
                }
            }
            else
            {
                cell += c;
            }
            continue;
        }

        if (c == '"' && isOpeningQuote(cell))
        {
            cell.clear();
            inQuotes = true;
            rowHasData = true;
        }
        else if (c == separator)
        {
            row << cell.trimmed();
            cell.clear();
            rowHasData = true;
        }
        else if (c == '\r' || c == '\n')
        {
            if (c == '\r' && i + 1 < length && text[i + 1] == '\n')
            {
                ++i;
            }
            if (rowHasData || !cell.trimmed().isEmpty())
            {
                row << cell.trimmed();
                rows.push_back(row);
            }
            row.clear();
            cell.clear();
            rowHasData = false;
        }
        else
        {
            cell += c;
        }
    }

    if (rowHasData || !cell.trimmed().isEmpty())
    {
        row << cell.trimmed();
        rows.push_back(row);
    }

    return rows;
}

QChar PDFPriceListImportHelper::detectSeparator(const QString& text)
{
    const std::array<QChar, 3> separators = { QChar(','), QChar(';'), QChar('\t') };
    std::array<int, 3> counts = { };
    auto isSeparator = [&separators](QChar c) { return std::find(separators.cbegin(), separators.cend(), c) != separators.cend(); };

    bool inQuotes = false;
    bool isCellStart = true;
    int lines = 0;
    for (qsizetype position = 0; position < text.size(); ++position)
    {
        const QChar c = text[position];
        const bool wasCellStart = isCellStart;
        isCellStart = !inQuotes && (c == '\n' || c == '\r' || isSeparator(c) || (isCellStart && c.isSpace()));
        if (c == '"')
        {
            if (!inQuotes)
            {
                // A quote inside of a cell is an inch mark
                inQuotes = wasCellStart;
            }
            else if (position + 1 < text.size() && text[position + 1] == '"')
            {
                ++position;
            }
            else
            {
                inQuotes = std::none_of(separators.cbegin(), separators.cend(), [&text, position](QChar separator) { return isClosingQuote(text, position, separator); });
            }
        }
        else if (!inQuotes && c == '\n' && ++lines >= 10)
        {
            break;
        }
        else if (!inQuotes)
        {
            for (size_t i = 0; i < separators.size(); ++i)
            {
                if (c == separators[i])
                {
                    ++counts[i];
                }
            }
        }
    }

    const size_t best = std::distance(counts.cbegin(), std::max_element(counts.cbegin(), counts.cend()));
    return counts[best] > 0 ? separators[best] : QChar(',');
}

int PDFPriceListImportHelper::getColumnIndex(QStringView reference)
{
    int column = 0;
    for (const QChar c : reference)
    {
        const QChar upper = c.toUpper();
        if (upper < 'A' || upper > 'Z' || column > 16384)
        {
            break;
        }
        column = column * 26 + (upper.unicode() - 'A' + 1);
    }
    return column - 1;
}

QString PDFPriceListImportHelper::readText(QXmlStreamReader& reader)
{
    QString text;
    const QStringView elementName = reader.name();
    const QString endName = elementName.toString();
    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("t"))
        {
            text += reader.readElementText();
        }
        else if (reader.isStartElement() && (reader.name() == QLatin1String("rPh") || reader.name() == QLatin1String("phoneticPr")))
        {
            // Phonetic runs are not a part of the text
            reader.skipCurrentElement();
        }
        else if (reader.isEndElement() && reader.name() == endName)
        {
            break;
        }
    }
    return text;
}

QStringList PDFPriceListImportHelper::readSharedStrings(const QByteArray& data)
{
    QStringList strings;
    QXmlStreamReader reader(data);
    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("si"))
        {
            strings << readText(reader);
        }
    }
    return strings;
}

PDFPriceListImportHelper::NumberFormat PDFPriceListImportHelper::getNumberFormat(const QString& formatCode)
{
    // Texts in quotes, escaped characters, colors, conditions and currencies in
    // brackets and the padding (_x, *x) are not a part of the format of the number
    QString code;
    bool isQuoted = false;
    bool isBracketed = false;
    for (qsizetype i = 0; i < formatCode.size(); ++i)
    {
        const QChar character = formatCode[i];
        if (isQuoted)
        {
            isQuoted = character != QChar('"');
        }
        else if (isBracketed)
        {
            isBracketed = character != QChar(']');
        }
        else if (character == QChar('"'))
        {
            isQuoted = true;
        }
        else if (character == QChar('['))
        {
            // [h] and [mm] are elapsed times
            const qsizetype close = formatCode.indexOf(QChar(']'), i);
            const QString content = close > i ? formatCode.mid(i + 1, close - i - 1).toLower() : QString();
            if (!content.isEmpty() && (content.count(QChar('h')) == content.size() || content.count(QChar('m')) == content.size() || content.count(QChar('s')) == content.size()))
            {
                return NumberFormat::DateTime;
            }
            isBracketed = true;
        }
        else if (character == QChar('\\') || character == QChar('_') || character == QChar('*'))
        {
            ++i;
        }
        else
        {
            code += character.toLower();
        }
    }

    if (code.contains(QChar('%')))
    {
        return NumberFormat::Percent;
    }

    if (code == QLatin1String("general"))
    {
        return NumberFormat::Other;
    }

    for (const QChar character : { QChar('d'), QChar('m'), QChar('y'), QChar('h'), QChar('s') })
    {
        if (code.contains(character))
        {
            return NumberFormat::DateTime;
        }
    }
    return NumberFormat::Other;
}

PDFPriceListImportHelper::NumberFormat PDFPriceListImportHelper::getBuiltInNumberFormat(int numberFormatId)
{
    if (numberFormatId == 9 || numberFormatId == 10)
    {
        return NumberFormat::Percent;
    }

    // Dates and times of the built-in formats (also of the east asian locales)
    if ((numberFormatId >= 14 && numberFormatId <= 22) || (numberFormatId >= 27 && numberFormatId <= 36) ||
        (numberFormatId >= 45 && numberFormatId <= 47) || (numberFormatId >= 50 && numberFormatId <= 58))
    {
        return NumberFormat::DateTime;
    }
    return NumberFormat::Other;
}

std::vector<PDFPriceListImportHelper::NumberFormat> PDFPriceListImportHelper::readCellStyles(const QByteArray& data)
{
    std::vector<NumberFormat> cellStyles;
    std::map<int, NumberFormat> customFormats;
    bool isCellStyles = false;

    QXmlStreamReader reader(data);
    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("numFmt"))
        {
            bool ok = false;
            const int id = reader.attributes().value("numFmtId").toInt(&ok);
            if (ok)
            {
                customFormats[id] = getNumberFormat(reader.attributes().value("formatCode").toString());
            }
        }
        else if (reader.name() == QLatin1String("cellXfs"))
        {
            isCellStyles = reader.isStartElement();
        }
        else if (isCellStyles && reader.isStartElement() && reader.name() == QLatin1String("xf"))
        {
            bool ok = false;
            const int id = reader.attributes().value("numFmtId").toInt(&ok);
            auto it = customFormats.find(id);
            cellStyles.push_back(!ok ? NumberFormat::Other : (it != customFormats.cend() ? it->second : getBuiltInNumberFormat(id)));
        }
    }
    return cellStyles;
}

void PDFPriceListImportHelper::readWorksheet(const QByteArray& data, const QStringList& sharedStrings, const std::vector<NumberFormat>& cellStyles, PDFPriceListSheet& sheet)
{
    std::vector<QStringList>& rows = sheet.rows;
    QXmlStreamReader reader(data);

    QStringList row;
    int rowIndex = -1;
    int nextColumn = 0;

    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("row"))
        {
            bool ok = false;
            const int number = reader.attributes().value("r").toInt(&ok);
            rowIndex = ok ? number - 1 : rowIndex + 1;
            row.clear();
            nextColumn = 0;
        }
        else if (reader.isEndElement() && reader.name() == QLatin1String("row"))
        {
            // Rows are kept at their index, so that the row numbers of the workbook stay
            if (rowIndex >= 0 && rowIndex < 1000000)
            {
                if (int(rows.size()) <= rowIndex)
                {
                    rows.resize(rowIndex + 1);
                }
                rows[rowIndex] = row;
            }
        }
        else if (reader.isStartElement() && reader.name() == QLatin1String("c"))
        {
            const QXmlStreamAttributes attributes = reader.attributes();
            const QStringView reference = attributes.value("r");
            const int column = reference.isEmpty() ? nextColumn : getColumnIndex(reference);
            const QString type = attributes.value("t").toString();
            bool hasStyle = false;
            const int style = attributes.value("s").toInt(&hasStyle);
            nextColumn = column + 1;

            QString value;
            while (!reader.atEnd())
            {
                reader.readNext();
                if (reader.isStartElement() && reader.name() == QLatin1String("v"))
                {
                    value = reader.readElementText();
                }
                else if (reader.isStartElement() && reader.name() == QLatin1String("is"))
                {
                    value = readText(reader);
                }
                else if (reader.isEndElement() && reader.name() == QLatin1String("c"))
                {
                    break;
                }
            }

            if (type == QLatin1String("s"))
            {
                bool ok = false;
                const int index = value.toInt(&ok);
                value = (ok && index >= 0 && index < sharedStrings.size()) ? sharedStrings[index] : QString();
            }
            else if (type == QLatin1String("b"))
            {
                value = (value == QLatin1String("1")) ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
            }
            else if (type.isEmpty() || type == QLatin1String("n"))
            {
                // Decimals as they are shown by Excel: 0.3 is stored as 0.30000000000000004
                bool ok = false;
                const PDFReal number = value.toDouble(&ok);
                if (ok && (value.contains(QChar('.')) || value.contains(QChar('e'), Qt::CaseInsensitive)))
                {
                    value = QString::number(number, 'g', 15);
                }
            }

            if (column >= 0 && column < 16384)
            {
                while (row.size() <= column)
                {
                    row << QString();
                }
                row[column] = value.trimmed();

                // Numbers shown as a percent, a date or a time: the cell holds another number than the user sees
                const bool isNumber = (type.isEmpty() || type == QLatin1String("n")) && !row[column].isEmpty();
                if (isNumber && hasStyle && style >= 0 && style < int(cellStyles.size()) && rowIndex >= 0 && rowIndex < 1000000)
                {
                    if (cellStyles[style] == NumberFormat::Percent)
                    {
                        sheet.percentCells.emplace(rowIndex, column);
                    }
                    else if (cellStyles[style] == NumberFormat::DateTime)
                    {
                        sheet.dateCells.emplace(rowIndex, column);
                    }
                }
            }
        }
    }
}

QString PDFPriceListImportHelper::normalizeCaption(const QString& text)
{
    QString result;
    for (const QChar c : text.toLower())
    {
        if (c.isLetterOrNumber() || c == '#')
        {
            result += c;
        }
        else if (!result.isEmpty() && !result.endsWith(' '))
        {
            result += ' ';
        }
    }
    return result.trimmed();
}

bool PDFPriceListImportHelper::isPriceOrUnitCaption(const QString& caption)
{
    const QString text = normalizeCaption(caption);
    const QStringList words = text.split(' ', Qt::SkipEmptyParts);
    auto hasWord = [&words](const char* word) { return words.contains(QLatin1String(word)); };

    if (!hasWord("price") && !hasWord("cost") && !hasWord("net") && !hasWord("sell") && !hasWord("rate"))
    {
        return false;
    }

    // Unit Price is a price, Price Unit is the unit of the price
    return hasWord("uom") || hasWord("um") || text.endsWith(QLatin1String(" u m")) || hasWord("per") || words.back() == QLatin1String("unit");
}

bool PDFPriceListImportHelper::isPriceColumn(const PDFPriceListSheet& sheet, int headerRow, int column)
{
    int filled = 0;
    int prices = 0;
    const int lastRow = qMin(int(sheet.rows.size()), headerRow + 51);
    for (int rowIndex = headerRow + 1; rowIndex < lastRow; ++rowIndex)
    {
        const QString cell = getCell(sheet.rows[rowIndex], column);
        if (cell.isEmpty())
        {
            continue;
        }

        // Units can be written as the quantity of the price (1, 100, 1000)
        ++filled;
        PDFReal price = 0.0;
        PDFReal perQuantity = 1.0;
        if (PDFPriceListImport::parsePrice(cell, price, perQuantity) && (cell.contains('.') || (price != 1.0 && price != 100.0 && price != 1000.0)))
        {
            ++prices;
        }
    }
    return prices * 2 > filled;
}

PDFPriceListColumn PDFPriceListImportHelper::getCaptionColumn(const QString& caption, int& score)
{
    const QString text = normalizeCaption(caption);
    const QStringList words = text.split(' ', Qt::SkipEmptyParts);
    auto hasWord = [&words](const char* word) { return words.contains(QLatin1String(word)); };
    auto hasPrefix = [&words](const char* prefix) { return std::any_of(words.cbegin(), words.cend(), [prefix](const QString& word) { return word.startsWith(QLatin1String(prefix)); }); };

    score = 0;
    if (text.isEmpty())
    {
        return PDFPriceListColumn::LastColumn;
    }

    // Totals of the quote are not prices of a unit, weights, lead times and discounts are not prices at all
    if (hasPrefix("ext") || hasWord("total") || hasWord("amount") || hasPrefix("qty") || hasPrefix("quant") ||
        hasPrefix("weight") || hasWord("wt") || hasWord("lead") || hasPrefix("disc") || hasPrefix("multiplier") || hasWord("page"))
    {
        return PDFPriceListColumn::LastColumn;
    }

    if (hasWord("date") || hasWord("effective") || hasWord("updated"))
    {
        // The end of the validity and the delivery are not the date of the price
        if (hasPrefix("expir") || hasWord("valid") || hasWord("until") || hasWord("thru") || hasWord("through") || hasWord("end") ||
            hasPrefix("ship") || hasPrefix("deliver") || hasWord("due") || hasWord("available") || hasWord("order"))
        {
            return PDFPriceListColumn::LastColumn;
        }

        score = 2;
        return PDFPriceListColumn::Date;
    }

    // The column of a number (Item #, Part No., Stock Code)
    const bool isNumber = hasWord("#") || hasWord("number") || hasWord("no") || hasWord("num") || hasWord("code") || hasWord("id") || text.endsWith('#');

    if (hasWord("price") || hasWord("cost") || hasWord("net") || hasWord("sell") || hasWord("rate"))
    {
        // Groups of the prices and prices, which are no longer valid
        if (hasWord("code") || hasWord("class") || hasWord("group") || hasWord("category") || hasWord("type") || hasWord("terms") ||
            hasWord("old") || hasWord("previous") || hasWord("prior") || hasWord("last"))
        {
            return PDFPriceListColumn::LastColumn;
        }

        if (hasWord("net") || hasWord("sell") || hasWord("your") || hasWord("quote") || hasWord("quoted") || hasWord("special") || hasWord("contract"))
        {
            score = 3;
        }
        else if (hasWord("list") || hasWord("msrp") || hasWord("retail"))
        {
            score = 1;
        }
        else
        {
            score = 2;
        }
        return PDFPriceListColumn::Price;
    }

    // Catalog Description is a description
    const bool isDescription = hasPrefix("desc") && !isNumber;

    if (!isDescription && (hasPrefix("catalog") || hasWord("cat") || hasWord("sku") || hasWord("model") || hasWord("part") || hasWord("pn") ||
                           text == QLatin1String("p n") || (hasWord("product") && isNumber)))
    {
        score = 3;
        return PDFPriceListColumn::CatalogNumber;
    }

    // Item # is often the number of the row, the catalog number wins, when the list has both
    if (!isDescription && isNumber && (hasWord("item") || hasWord("stock") || hasWord("material") || hasPrefix("mfr") || hasPrefix("mfg") ||
                                       hasPrefix("manufacturer") || hasWord("vendor") || hasWord("supplier") || hasWord("order") || hasWord("style")))
    {
        score = 2;
        return PDFPriceListColumn::CatalogNumber;
    }

    // The manufacturer is neither the catalog number nor the description
    if (hasPrefix("mfr") || hasPrefix("mfg") || hasPrefix("manufacturer") || hasWord("vendor") || hasWord("supplier") || hasWord("brand") || hasWord("customer"))
    {
        return PDFPriceListColumn::LastColumn;
    }

    if (hasPrefix("desc") || hasWord("name") || hasWord("product"))
    {
        score = 2;
        return PDFPriceListColumn::Description;
    }

    if (hasWord("unit") || hasWord("uom") || hasWord("um") || text == QLatin1String("u m") || hasWord("per"))
    {
        score = 2;
        return PDFPriceListColumn::Unit;
    }

    if (hasWord("item"))
    {
        // An item column alone is the catalog number only, if no other column is
        score = 1;
        return PDFPriceListColumn::CatalogNumber;
    }

    return PDFPriceListColumn::LastColumn;
}

QString PDFPriceListImportHelper::stripPer(const QString& unit)
{
    QString text = unit.trimmed();
    if (text.startsWith('/'))
    {
        text = text.mid(1).trimmed();
    }
    if (text.startsWith(QLatin1String("per "), Qt::CaseInsensitive))
    {
        text = text.mid(4).trimmed();
    }
    return text;
}

QString PDFPriceListImportHelper::getCommonUnit(const QString& unit)
{
    static const std::map<QString, QStringList> commonUnits = {
        { "ea", { "each", "e", "pc", "pcs", "piece", "pieces", "unit", "units", "u" } },
        { "ft", { "'", "feet", "foot", "lf", "lin ft", "linear ft", "linear feet", "linear foot", "lnft" } },
        { "hr", { "h", "hrs", "hour", "hours" } },
        { "cy", { "cu yd", "cu yds", "cuyd", "cubic yard", "cubic yards", "yd3", "yd\u00B3" } },
        { "cf", { "cu ft", "cuft", "cubic foot", "cubic feet", "ft3", "ft\u00B3" } },
        { "gal", { "gals", "gallon", "gallons" } },
        { "ton", { "tons", "tn", "tns" } },
        { "lb", { "lbs", "pound", "pounds" } },
        { "bag", { "bags", "bg" } },
        { "box", { "boxes", "bx" } },
        { "roll", { "rolls", "rl", "rls" } },
        { "pair", { "pairs", "pr" } },
        { "set", { "sets" } },
        { "day", { "days", "dy" } },
        { "ls", { "lump sum" } }
    };

    QString text = unit.simplified().toLower();
    text.remove('.');
    text = text.trimmed();
    for (const auto& [commonUnit, units] : commonUnits)
    {
        if (units.contains(text))
        {
            return commonUnit;
        }
    }
    return text;
}

std::pair<PDFReal, QString> PDFPriceListImportHelper::splitUnit(const QString& unit)
{
    // Capital M is a thousand (supplier lists), small m is a meter
    QString text = stripPer(unit);
    PDFReal quantity = 1.0;

    // Quantity written by digits (100, 100 ft, 100', 1000/ft)
    static const QRegularExpression quantityExpression(QStringLiteral("^(\\d{1,3}(?:,\\d{3})+|\\d+)\\s*[/-]?\\s*(\\D*)$"));
    const QRegularExpressionMatch match = quantityExpression.match(text);
    if (match.hasMatch())
    {
        const PDFReal number = match.captured(1).remove(',').toDouble();
        if (number > 0.0)
        {
            quantity = number;
            text = match.captured(2).trimmed();
        }
    }

    const QString key = text.toLower();
    if (text == QLatin1String("M") && quantity != 1.0)
    {
        // 100 M is a coil of 100 meters
        return { quantity, QStringLiteral("m") };
    }
    if (text == QLatin1String("M") || key == QLatin1String("thousand"))
    {
        return { quantity * 1000.0, QString() };
    }
    if (key == QLatin1String("c") || key == QLatin1String("hundred"))
    {
        return { quantity * 100.0, QString() };
    }
    if (key == QLatin1String("mft") || key == QLatin1String("mlf") || key == QLatin1String("m ft") || key == QLatin1String("m lf"))
    {
        return { quantity * 1000.0, QStringLiteral("ft") };
    }
    if (key == QLatin1String("cft") || key == QLatin1String("clf") || key == QLatin1String("c ft") || key == QLatin1String("c lf"))
    {
        return { quantity * 100.0, QStringLiteral("ft") };
    }
    return { quantity, getCommonUnit(text) };
}

QString PDFPriceListImportHelper::getCell(const QStringList& row, int column)
{
    return (column >= 0 && column < row.size()) ? row[column].trimmed() : QString();
}

int PDFPriceListImportResult::getCount(PDFPriceListChange::Status status) const
{
    return int(std::count_if(changes.cbegin(), changes.cend(), [status](const PDFPriceListChange& change) { return change.status == status; }));
}

PDFPriceListSheet PDFPriceListImport::readCsv(const QByteArray& data)
{
    // The byte order mark tells the encoding (Excel writes "Unicode Text" as UTF-16)
    const std::optional<QStringConverter::Encoding> encoding = QStringDecoder::encodingForData(data);
    QStringDecoder decoder(encoding.value_or(QStringDecoder::Utf8), QStringDecoder::Flag::Stateless);
    QString text = decoder.decode(data);
    if (decoder.hasError() && !encoding)
    {
        text = QString::fromLatin1(data);
    }
    if (text.startsWith(QChar(QChar::ByteOrderMark)))
    {
        text.remove(0, 1);
    }

    PDFPriceListSheet sheet;
    sheet.rows = PDFPriceListImportHelper::parseCsv(text, PDFPriceListImportHelper::detectSeparator(text));
    return sheet;
}

bool PDFPriceListImport::readXlsx(const QByteArray& data, std::vector<PDFPriceListSheet>& sheets, QString* errorMessage)
{
    sheets.clear();

    std::vector<std::pair<QString, QByteArray>> files;
    if (!PDFDocxExporter::readZipArchive(data, files))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFPriceListImport", "The file is not an Excel workbook (XLSX).");
        }
        return false;
    }

    std::map<QString, QByteArray> fileMap;
    for (auto& file : files)
    {
        fileMap[file.first] = std::move(file.second);
    }

    auto getFile = [&fileMap](const QString& name) -> QByteArray
    {
        auto it = fileMap.find(name);
        return it != fileMap.cend() ? it->second : QByteArray();
    };

    const QByteArray workbook = getFile("xl/workbook.xml");
    if (workbook.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFPriceListImport", "The file is not an Excel workbook (XLSX).");
        }
        return false;
    }

    // Targets of the relationships of the workbook
    std::map<QString, QString> targets;
    {
        QXmlStreamReader reader(getFile("xl/_rels/workbook.xml.rels"));
        while (!reader.atEnd())
        {
            reader.readNext();
            if (reader.isStartElement() && reader.name() == QLatin1String("Relationship"))
            {
                QString target = reader.attributes().value("Target").toString();
                if (target.startsWith('/'))
                {
                    target = target.mid(1);
                }
                else
                {
                    target.prepend(QLatin1String("xl/"));
                }
                targets[reader.attributes().value("Id").toString()] = target;
            }
        }
    }

    const QStringList sharedStrings = PDFPriceListImportHelper::readSharedStrings(getFile("xl/sharedStrings.xml"));
    const std::vector<PDFPriceListImportHelper::NumberFormat> cellStyles = PDFPriceListImportHelper::readCellStyles(getFile("xl/styles.xml"));

    QXmlStreamReader reader(workbook);
    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("sheet"))
        {
            const QXmlStreamAttributes attributes = reader.attributes();
            QString relationshipId;
            for (const QXmlStreamAttribute& attribute : attributes)
            {
                if (attribute.name() == QLatin1String("id"))
                {
                    relationshipId = attribute.value().toString();
                }
            }

            auto it = targets.find(relationshipId);
            if (it == targets.cend() || !fileMap.count(it->second))
            {
                // Chart sheets and missing parts are not sheets of cells
                continue;
            }

            PDFPriceListSheet sheet;
            sheet.name = attributes.value("name").toString();
            PDFPriceListImportHelper::readWorksheet(getFile(it->second), sharedStrings, cellStyles, sheet);
            sheets.push_back(std::move(sheet));
        }
    }

    if (sheets.empty())
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFPriceListImport", "The workbook has no sheets.");
        }
        return false;
    }

    return true;
}

bool PDFPriceListImport::readFile(const QString& fileName, std::vector<PDFPriceListSheet>& sheets, QString* errorMessage)
{
    sheets.clear();

    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFPriceListImport", "The file can't be opened: %1").arg(file.errorString());
        }
        return false;
    }

    const QByteArray data = file.readAll();
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("xlsx") || suffix == QLatin1String("xlsm") || data.startsWith("PK\x03\x04"))
    {
        return readXlsx(data, sheets, errorMessage);
    }

    if (suffix == QLatin1String("xls"))
    {
        if (errorMessage)
        {
            *errorMessage = QCoreApplication::translate("PDFPriceListImport", "Old Excel files (.xls) can't be read. Save the file in Excel as .xlsx or .csv.");
        }
        return false;
    }

    sheets.push_back(readCsv(data));
    sheets.back().name = QFileInfo(fileName).completeBaseName();
    return true;
}

PDFPriceListImportSettings PDFPriceListImport::detectSettings(const PDFPriceListSheet& sheet)
{
    PDFPriceListImportSettings settings;

    // Header without a catalog number (Description, Price), used when no row has the catalog number
    PDFPriceListImportSettings descriptionSettings;

    const int headerRowsToSearch = qMin(int(sheet.rows.size()), 20);
    for (int rowIndex = 0; rowIndex < headerRowsToSearch; ++rowIndex)
    {
        const QStringList& row = sheet.rows[rowIndex];
        std::array<int, size_t(PDFPriceListColumn::LastColumn)> columns = { -1, -1, -1, -1, -1 };
        std::array<int, size_t(PDFPriceListColumn::LastColumn)> scores = { };

        for (int column = 0; column < row.size(); ++column)
        {
            int score = 0;
            PDFPriceListColumn kind = PDFPriceListImportHelper::getCaptionColumn(row[column], score);
            if (kind == PDFPriceListColumn::Price && PDFPriceListImportHelper::isPriceOrUnitCaption(row[column]) &&
                !PDFPriceListImportHelper::isPriceColumn(sheet, rowIndex, column))
            {
                // Unit of the price (Price UOM = C, M, E), it wins over the unit of the package
                kind = PDFPriceListColumn::Unit;
                score = 3;
            }

            if (kind != PDFPriceListColumn::LastColumn && score > scores[size_t(kind)])
            {
                scores[size_t(kind)] = score;
                columns[size_t(kind)] = column;
            }
        }

        if (columns[size_t(PDFPriceListColumn::CatalogNumber)] >= 0 && columns[size_t(PDFPriceListColumn::Price)] >= 0)
        {
            settings.headerRow = rowIndex;
            settings.columns = columns;
            return settings;
        }

        if (descriptionSettings.headerRow < 0 && columns[size_t(PDFPriceListColumn::Description)] >= 0 && columns[size_t(PDFPriceListColumn::Price)] >= 0)
        {
            descriptionSettings.headerRow = rowIndex;
            descriptionSettings.columns = columns;
        }
    }

    if (descriptionSettings.headerRow >= 0)
    {
        return descriptionSettings;
    }

    // No header - the catalog number is the first column of texts, the price the first column of prices
    const int sampleRows = qMin(int(sheet.rows.size()), 50);
    int columnCount = 0;
    for (int rowIndex = 0; rowIndex < sampleRows; ++rowIndex)
    {
        columnCount = qMax(columnCount, int(sheet.rows[rowIndex].size()));
    }

    for (int column = 0; column < columnCount; ++column)
    {
        int texts = 0;
        int prices = 0;
        int filled = 0;
        for (int rowIndex = 0; rowIndex < sampleRows; ++rowIndex)
        {
            const QString cell = PDFPriceListImportHelper::getCell(sheet.rows[rowIndex], column);
            if (cell.isEmpty())
            {
                continue;
            }

            ++filled;
            PDFReal price = 0.0;
            PDFReal perQuantity = 1.0;
            if (parsePrice(cell, price, perQuantity) && (cell.contains('.') || cell.contains('$')))
            {
                ++prices;
            }
            else
            {
                ++texts;
            }
        }

        if (filled == 0)
        {
            continue;
        }

        if (settings.getColumn(PDFPriceListColumn::CatalogNumber) < 0 && texts * 2 > filled)
        {
            settings.setColumn(PDFPriceListColumn::CatalogNumber, column);
        }
        else if (settings.getColumn(PDFPriceListColumn::Description) < 0 && settings.getColumn(PDFPriceListColumn::CatalogNumber) >= 0 &&
                 settings.getColumn(PDFPriceListColumn::Price) < 0 && texts * 2 > filled)
        {
            settings.setColumn(PDFPriceListColumn::Description, column);
        }
        else if (settings.getColumn(PDFPriceListColumn::Price) < 0 && prices * 2 > filled)
        {
            settings.setColumn(PDFPriceListColumn::Price, column);
        }
    }

    return settings;
}

PDFPriceListImportResult PDFPriceListImport::createChanges(const PDFEstimateLibrary& library, const PDFPriceListSheet& sheet, const PDFPriceListImportSettings& settings)
{
    PDFPriceListImportResult result;

    const int catalogColumn = settings.getColumn(PDFPriceListColumn::CatalogNumber);
    const int descriptionColumn = settings.getColumn(PDFPriceListColumn::Description);
    const int unitColumn = settings.getColumn(PDFPriceListColumn::Unit);
    const int priceColumn = settings.getColumn(PDFPriceListColumn::Price);
    const int dateColumn = settings.getColumn(PDFPriceListColumn::Date);
    const QDate defaultDate = settings.priceDate.isValid() ? settings.priceDate : QDate::currentDate();

    if ((catalogColumn < 0 && descriptionColumn < 0) || priceColumn < 0)
    {
        return result;
    }

    // Cost items by their normalized catalog numbers
    std::map<QString, std::vector<const PDFCostItem*>> itemsByCatalogNumber;
    for (const PDFCostItem& item : library.items)
    {
        const QString key = normalizeCatalogNumber(item.catalogNumber);
        if (!key.isEmpty())
        {
            itemsByCatalogNumber[key].push_back(&item);
        }
    }

    // Cost items by their names: a row without a catalog number, or with a number not in the
    // library, is matched by its description to the items without a catalog number (the reply
    // to a request for quote, see PDFRequestForQuote). A list without a column of the catalog
    // numbers is matched to all items.
    std::map<QString, std::vector<const PDFCostItem*>> itemsByName;
    for (const PDFCostItem& item : library.items)
    {
        const QString nameKey = PDFPriceListImportHelper::getNameKey(item.name);
        if ((catalogColumn < 0 || normalizeCatalogNumber(item.catalogNumber).isEmpty()) && !nameKey.isEmpty())
        {
            itemsByName[nameKey].push_back(&item);
        }
    }

    // Catalog numbers and names, whose row was already used
    std::set<QString> usedKeys;
    for (int rowIndex = settings.headerRow + 1; rowIndex < int(sheet.rows.size()); ++rowIndex)
    {
        const QStringList& row = sheet.rows[rowIndex];
        if (std::all_of(row.cbegin(), row.cend(), [](const QString& cell) { return cell.trimmed().isEmpty(); }))
        {
            continue;
        }

        PDFPriceListChange change;
        change.row = rowIndex;
        change.catalogNumber = PDFPriceListImportHelper::getCell(row, catalogColumn);
        change.description = PDFPriceListImportHelper::getCell(row, descriptionColumn);
        change.unit = PDFPriceListImportHelper::getCell(row, unitColumn);

        const QString priceText = PDFPriceListImportHelper::getCell(row, priceColumn);
        PDFReal perQuantity = 1.0;
        QString perUnit;
        const bool hasPrice = parsePrice(priceText, change.listPrice, perQuantity, &perUnit);
        if (!perUnit.isEmpty())
        {
            // The unit written next to the price is the unit of the price
            change.unit = getUnitWithQuantity(perUnit, change.unit);
        }

        const QString dateText = PDFPriceListImportHelper::getCell(row, dateColumn);
        change.date = dateText.isEmpty() ? QDate() : parseDate(dateText);
        if (!change.date.isValid())
        {
            change.date = defaultDate;
        }

        const QString key = normalizeCatalogNumber(change.catalogNumber);
        // The only column of a simple list (Item, Price) can hold the names
        const QString nameKey = PDFPriceListImportHelper::getNameKey(descriptionColumn >= 0 ? change.description : change.catalogNumber);
        auto itCatalog = key.isEmpty() ? itemsByCatalogNumber.cend() : itemsByCatalogNumber.find(key);
        auto itName = (itCatalog != itemsByCatalogNumber.cend() || nameKey.isEmpty()) ? itemsByName.cend() : itemsByName.find(nameKey);

        // A catalog number has no line end, so the key of a name is never a catalog number
        const QString usedNameKey = QStringLiteral("\n") + nameKey;
        if (itName != itemsByName.cend() && !key.isEmpty() && usedKeys.count(usedNameKey))
        {
            // More catalog numbers have the same description, the first one is the item
            itName = itemsByName.cend();
        }

        const std::vector<const PDFCostItem*>* matchedItems = nullptr;
        if (itCatalog != itemsByCatalogNumber.cend())
        {
            matchedItems = &itCatalog->second;
        }
        else if (itName != itemsByName.cend())
        {
            matchedItems = &itName->second;
        }

        const bool isNameOnly = key.isEmpty() && catalogColumn < 0 && !nameKey.isEmpty();
        if ((key.isEmpty() && !matchedItems && !isNameOnly) || !hasPrice)
        {
            change.status = PDFPriceListChange::Status::Invalid;
            change.note = (key.isEmpty() && !isNameOnly) ? QCoreApplication::translate("PDFPriceListImport", "No catalog number")
                                                         : QCoreApplication::translate("PDFPriceListImport", "No price (%1)").arg(priceText.isEmpty() ? QCoreApplication::translate("PDFPriceListImport", "empty") : priceText);
            result.changes.push_back(std::move(change));
            continue;
        }

        if (usedKeys.count(key.isEmpty() ? usedNameKey : key))
        {
            change.status = PDFPriceListChange::Status::Duplicate;
            change.note = key.isEmpty() ? QCoreApplication::translate("PDFPriceListImport", "The item is on an earlier row")
                                        : QCoreApplication::translate("PDFPriceListImport", "The catalog number is on an earlier row");
            result.changes.push_back(std::move(change));
            continue;
        }

        // Price of one unit: per C (100) and per M (1000) are divided
        const auto [quantity, baseUnit] = PDFPriceListImportHelper::splitUnit(change.unit);
        change.unitCost = change.listPrice / quantity;
        if (quantity != 1.0)
        {
            change.note = QCoreApplication::translate("PDFPriceListImport", "Price per %1 divided by %1").arg(quantity, 0, 'f', 0);
        }

        auto setUsed = [&usedKeys, &key, &usedNameKey, isMatchedByName = itName != itemsByName.cend()]()
        {
            if (!key.isEmpty())
            {
                usedKeys.insert(key);
            }
            if (key.isEmpty() || isMatchedByName)
            {
                usedKeys.insert(usedNameKey);
            }
        };

        if (!matchedItems)
        {
            if (settings.addNewItems)
            {
                change.status = PDFPriceListChange::Status::New;
                change.itemName = change.description.isEmpty() ? change.catalogNumber : change.description;
            }
            else
            {
                change.status = PDFPriceListChange::Status::NotInLibrary;
            }
            setUsed();
            result.changes.push_back(std::move(change));
            continue;
        }

        // Unit of the list is converted to the unit of each item (price per m to price per ft)
        bool allUnchanged = true;
        QDate newerDate;
        QStringList mismatchedItems;
        for (const PDFCostItem* item : *matchedItems)
        {
            PDFReal itemUnitCost = 0.0;
            if (!convertUnit(change.listPrice, change.unit, item->unit, itemUnitCost))
            {
                mismatchedItems << QCoreApplication::translate("PDFPriceListImport", "Unit %1 of the list differs from unit %2 of the item").arg(change.unit, item->unit);
                continue;
            }

            change.itemIds << item->id;
            change.itemUnitCosts.push_back(itemUnitCost);
            if (change.itemIds.size() == 1)
            {
                const auto [itemQuantity, itemBaseUnit] = PDFPriceListImportHelper::splitUnit(item->unit);
                if (itemQuantity == quantity && quantity != 1.0)
                {
                    // The item has the price of the same quantity as the list
                    change.note.clear();
                }
                if (!baseUnit.isEmpty() && !itemBaseUnit.isEmpty() && baseUnit != itemBaseUnit)
                {
                    change.note = QCoreApplication::translate("PDFPriceListImport", "Price per %1 converted to price per %2").arg(change.unit, item->unit);
                }

                change.itemName = item->name;
                change.oldUnitCost = settings.sellPrices ? (item->hasSellPrice() ? item->sellPrice : 0.0) : item->unitCost;
                change.unitCost = itemUnitCost;
            }

            const PDFReal oldPrice = settings.sellPrices ? item->sellPrice : item->unitCost;
            if (oldPrice > 0.0 && !item->placeholder && (itemUnitCost > oldPrice * PDFPriceListChange::LARGE_CHANGE_RATIO || itemUnitCost * PDFPriceListChange::LARGE_CHANGE_RATIO < oldPrice))
            {
                change.isLargeChange = true;
            }

            const bool samePrice = std::abs(oldPrice - itemUnitCost) < 1e-6 && !item->placeholder;
            const bool sameSupplier = settings.supplier.isEmpty() || item->supplier == settings.supplier;
            if (!samePrice || item->priceDate != change.date || !sameSupplier)
            {
                allUnchanged = false;
            }
            if (!samePrice && !item->placeholder && item->priceDate.isValid() && item->priceDate > change.date)
            {
                newerDate = item->priceDate;
            }
        }

        if (change.itemIds.isEmpty())
        {
            // A later row of the same catalog number can have the unit of the item
            change.status = PDFPriceListChange::Status::UnitMismatch;
            change.note = mismatchedItems.front();
            result.changes.push_back(std::move(change));
            continue;
        }

        QStringList notes;
        change.status = allUnchanged ? PDFPriceListChange::Status::Unchanged : PDFPriceListChange::Status::Updated;
        if (change.isLargeChange)
        {
            notes << QCoreApplication::translate("PDFPriceListImport", "Check the unit: the price is very different from the old one");
        }
        if (newerDate.isValid())
        {
            notes << QCoreApplication::translate("PDFPriceListImport", "The library has a newer price of %1").arg(QLocale().toString(newerDate, QLocale::ShortFormat));
        }
        if (!change.note.isEmpty())
        {
            notes << change.note;
        }
        mismatchedItems.removeDuplicates();
        notes << mismatchedItems;
        change.note = notes.join(QStringLiteral("; "));

        setUsed();
        result.changes.push_back(std::move(change));
    }

    return result;
}

int PDFPriceListImport::apply(PDFEstimateLibrary& library, const PDFPriceListImportResult& result, const PDFPriceListImportSettings& settings)
{
    int changedItems = 0;
    for (const PDFPriceListChange& change : result.changes)
    {
        if (change.status == PDFPriceListChange::Status::Updated)
        {
            for (PDFCostItem& item : library.items)
            {
                if (!change.itemIds.contains(item.id))
                {
                    continue;
                }

                const qsizetype index = change.itemIds.indexOf(item.id);
                const PDFReal unitCost = (index >= 0 && size_t(index) < change.itemUnitCosts.size()) ? change.itemUnitCosts[index] : change.unitCost;
                const QString supplier = settings.supplier.isEmpty() ? item.supplier : settings.supplier;
                if (settings.sellPrices)
                {
                    // Sell price of the rate sheet, the cost stays
                    item.sellPrice = unitCost;
                    item.priceDate = change.date;
                    item.supplier = supplier;
                }
                else
                {
                    item.setPrice(unitCost, change.date, supplier);
                }
                item.placeholder = false;
                if (item.catalogNumber.isEmpty() && PDFPriceListImportHelper::getNameKey(change.catalogNumber) != PDFPriceListImportHelper::getNameKey(item.name))
                {
                    item.catalogNumber = change.catalogNumber;
                }
                ++changedItems;
            }
        }
        else if (change.status == PDFPriceListChange::Status::New)
        {
            PDFCostItem item;
            item.id = PDFEstimateLibrary::createId();
            item.name = change.itemName;
            item.category = settings.newItemCategory;
            item.catalogNumber = change.catalogNumber;

            const QString baseUnit = PDFPriceListImportHelper::splitUnit(change.unit).second;
            item.unit = (baseUnit.isEmpty() || baseUnit == QLatin1String("ea")) ? PDFEstimator::getDefaultUnit(PDFAssemblyBasis::Count) : baseUnit;

            if (settings.sellPrices)
            {
                item.sellPrice = change.unitCost;
            }
            else
            {
                item.unitCost = change.unitCost;
            }
            item.priceDate = change.date;
            item.supplier = settings.supplier;
            library.items.push_back(std::move(item));
            ++changedItems;
        }
    }

    return changedItems;
}

std::vector<const PDFCostItem*> PDFPriceListImport::getOldPrices(const PDFEstimateLibrary& library, int days, const QDate& today)
{
    std::vector<const PDFCostItem*> items;
    for (const PDFCostItem& item : library.items)
    {
        if (item.isPriceOlderThan(days, today))
        {
            items.push_back(&item);
        }
    }

    std::stable_sort(items.begin(), items.end(), [](const PDFCostItem* left, const PDFCostItem* right)
    {
        if (left->priceDate.isValid() != right->priceDate.isValid())
        {
            return !left->priceDate.isValid();
        }
        return left->priceDate < right->priceDate;
    });

    return items;
}

QString PDFPriceListImport::normalizeCatalogNumber(const QString& catalogNumber)
{
    QString result;
    result.reserve(catalogNumber.size());
    for (const QChar c : catalogNumber)
    {
        if (c.isSpace() || c == '-' || c == '.' || c == '/' || c == '_' || c == QChar(0x2010) || c == QChar(0x2013))
        {
            continue;
        }
        result += c.toUpper();
    }
    return result;
}

bool PDFPriceListImport::parsePrice(const QString& text, PDFReal& price, PDFReal& perQuantity, QString* perUnit)
{
    price = 0.0;
    perQuantity = 1.0;
    if (perUnit)
    {
        perUnit->clear();
    }

    QString value = text.trimmed();
    if (value.isEmpty() || value.startsWith('-') || value.startsWith('(') || value.contains(QLatin1String("call"), Qt::CaseInsensitive))
    {
        return false;
    }

    // Unit of the price after a slash or "per" (12.50/ea, 45.00/C, 120 per M, 45.00/100 ft)
    static const QRegularExpression perExpression(QStringLiteral("\\s*(?:/|\\bper\\b)\\s*((?:\\d[\\d,]*\\s*)?(?:[a-z][a-z. ]*|')|100|1,?000)\\s*$"), QRegularExpression::CaseInsensitiveOption);
    // Unit of the price behind it, as the distributors print it (45.00 C, 620.00 M, 12.50 EA)
    static const QRegularExpression suffixExpression(QStringLiteral("(?<=\\.\\d{2}|\\.\\d{3}|\\.\\d{4})\\s*(E|EA|C|M|CFT|CLF|MFT|MLF|FT|LF)$"));
    QRegularExpressionMatch perMatch = perExpression.match(value);
    if (!perMatch.hasMatch())
    {
        perMatch = suffixExpression.match(value);
    }
    if (perMatch.hasMatch())
    {
        perQuantity = getUnitQuantity(perMatch.captured(1));
        if (perUnit)
        {
            *perUnit = perMatch.captured(1).trimmed();
        }
        value = value.left(perMatch.capturedStart()).trimmed();
    }
    value = value.toLower();

    value.remove(QRegularExpression(QStringLiteral("^(usd|us\\$|\\$|eur|€|£|gbp|cad|c\\$)\\s*")));
    value.remove(QRegularExpression(QStringLiteral("\\s*(usd|eur|€|\\$)$")));
    value.remove(' ');
    value.remove(QChar(0x00A0));

    const bool hasDot = value.contains('.');
    const bool hasComma = value.contains(',');
    if (hasDot && hasComma)
    {
        // 1,234.50 or 1.234,50 - the last one is the decimal separator
        if (value.lastIndexOf(',') > value.lastIndexOf('.'))
        {
            value.remove('.');
            value.replace(',', '.');
        }
        else
        {
            value.remove(',');
        }
    }
    else if (hasComma)
    {
        // 1,250 is a thousand, 12,50 is a decimal comma
        static const QRegularExpression thousandsExpression(QStringLiteral("^\\d{1,3}(,\\d{3})+$"));
        if (thousandsExpression.match(value).hasMatch())
        {
            value.remove(',');
        }
        else
        {
            value.replace(',', '.');
        }
    }

    static const QRegularExpression numberExpression(QStringLiteral("^\\d*\\.?\\d+(e[+-]?\\d+)?$|^\\d+\\.$"));
    if (!numberExpression.match(value).hasMatch())
    {
        return false;
    }

    bool ok = false;
    price = value.toDouble(&ok);
    return ok && std::isfinite(price) && price > 0.0;
}

QDate PDFPriceListImport::parseDate(const QString& text)
{
    const QString value = text.trimmed();
    if (value.isEmpty())
    {
        return QDate();
    }

    // Excel serial number of the day (1 = 1.1.1900, with the leap year bug of 1900)
    bool ok = false;
    const double serial = value.toDouble(&ok);
    if (ok)
    {
        if (serial >= 20000.0 && serial < 100000.0)
        {
            return QDate(1899, 12, 30).addDays(qint64(std::floor(serial)));
        }
        return QDate();
    }

    // Date and time (2026-12-01T00:00:00): the date only
    static const QRegularExpression isoExpression(QStringLiteral("^(\\d{4}-\\d{2}-\\d{2})[T ]"));
    const QRegularExpressionMatch isoMatch = isoExpression.match(value);
    if (isoMatch.hasMatch())
    {
        return QDate::fromString(isoMatch.captured(1), Qt::ISODate);
    }

    static const QStringList formats = { "yyyy-MM-dd", "M/d/yyyy", "M/d/yy", "M-d-yyyy", "d.M.yyyy", "yyyy/M/d", "MMM d, yyyy", "MMMM d, yyyy", "d MMM yyyy", "d-MMM-yy", "d-MMM-yyyy" };
    const QLocale englishLocale(QLocale::English, QLocale::UnitedStates);
    for (const QString& format : formats)
    {
        QDate date = englishLocale.toDate(value, format);
        if (date.isValid())
        {
            // Two digit years are years of this century
            if (date.year() < 100)
            {
                date = date.addYears(2000);
            }
            else if (format.endsWith(QLatin1String("yy")) && !format.endsWith(QLatin1String("yyyy")) && date.year() < 1970)
            {
                date = date.addYears(100);
            }
            return date;
        }
    }

    return QDate();
}

PDFReal PDFPriceListImport::getUnitQuantity(const QString& unit)
{
    return PDFPriceListImportHelper::splitUnit(unit).first;
}

QString PDFPriceListImport::getUnitWithQuantity(const QString& per, const QString& unit)
{
    const auto [perQuantity, perBaseUnit] = PDFPriceListImportHelper::splitUnit(per);
    if (!perBaseUnit.isEmpty())
    {
        return per.trimmed();
    }

    // One of the unit is the unit itself (Per 1 and Unit C are 100 units)
    if (perQuantity == 1.0)
    {
        return unit.trimmed();
    }

    const QString baseUnit = PDFPriceListImportHelper::splitUnit(unit).second;
    return baseUnit.isEmpty() ? per.trimmed() : QString("%1 %2").arg(perQuantity, 0, 'f', 0).arg(baseUnit);
}

QString PDFPriceListImport::getBaseUnit(const QString& unit)
{
    return PDFPriceListImportHelper::splitUnit(unit).second;
}

bool PDFPriceListImport::convertUnit(PDFReal value, const QString& fromUnit, const QString& toUnit, PDFReal& result)
{
    const auto [fromQuantity, fromBaseUnit] = PDFPriceListImportHelper::splitUnit(fromUnit);
    const auto [toQuantity, toBaseUnit] = PDFPriceListImportHelper::splitUnit(toUnit);

    // Units are compared only, when both are known (a price per C is a price of 100 units of the item)
    PDFReal factor = 1.0;
    if (!fromBaseUnit.isEmpty() && !toBaseUnit.isEmpty() && fromBaseUnit != toBaseUnit &&
        !PDFEstimator::convertLength(1.0, toBaseUnit, fromBaseUnit, factor) && !PDFEstimator::convertArea(1.0, toBaseUnit, fromBaseUnit, factor))
    {
        return false;
    }

    result = value / fromQuantity * factor * toQuantity;
    return true;
}

int PDFPriceListImport::getUnitCostDecimals(PDFReal unitCost)
{
    int decimals = 2;
    PDFReal scaled = std::abs(unitCost) * 100.0;
    while (decimals < 4 && std::abs(scaled - std::round(scaled)) > 1e-6 * qMax(1.0, scaled))
    {
        ++decimals;
        scaled *= 10.0;
    }
    return decimals;
}

QString PDFPriceListImport::formatUnitCost(PDFReal unitCost)
{
    // The system locale of Windows formats currency by the settings of the system
    // and ignores the precision, so the locale of the same language and territory
    // from the data of Qt is used (prices of fractions of a cent need 3 or 4 decimals)
    const QLocale systemLocale;
    QLocale locale(systemLocale.language(), systemLocale.script(), systemLocale.territory());
    if (locale.language() == QLocale::C)
    {
        locale = QLocale(QLocale::English, QLocale::UnitedStates);
    }
    return locale.toCurrencyString(unitCost, QString(), getUnitCostDecimals(unitCost));
}

QString PDFPriceListImport::getColumnName(PDFPriceListColumn column)
{
    switch (column)
    {
        case PDFPriceListColumn::CatalogNumber:
            return QCoreApplication::translate("PDFPriceListImport", "Catalog Number");
        case PDFPriceListColumn::Description:
            return QCoreApplication::translate("PDFPriceListImport", "Description");
        case PDFPriceListColumn::Unit:
            return QCoreApplication::translate("PDFPriceListImport", "Unit");
        case PDFPriceListColumn::Price:
            return QCoreApplication::translate("PDFPriceListImport", "Price");
        case PDFPriceListColumn::Date:
            return QCoreApplication::translate("PDFPriceListImport", "Date");
        default:
            break;
    }
    return QString();
}

QString PDFPriceListImport::getStatusName(PDFPriceListChange::Status status)
{
    switch (status)
    {
        case PDFPriceListChange::Status::Updated:
            return QCoreApplication::translate("PDFPriceListImport", "Price changed");
        case PDFPriceListChange::Status::Unchanged:
            return QCoreApplication::translate("PDFPriceListImport", "Same price");
        case PDFPriceListChange::Status::New:
            return QCoreApplication::translate("PDFPriceListImport", "New item");
        case PDFPriceListChange::Status::NotInLibrary:
            return QCoreApplication::translate("PDFPriceListImport", "Not in library");
        case PDFPriceListChange::Status::UnitMismatch:
            return QCoreApplication::translate("PDFPriceListImport", "Unit differs");
        case PDFPriceListChange::Status::Duplicate:
            return QCoreApplication::translate("PDFPriceListImport", "Duplicate");
        case PDFPriceListChange::Status::Invalid:
            return QCoreApplication::translate("PDFPriceListImport", "Skipped");
    }
    return QString();
}

}   // namespace pdf
