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

#include "pdfrequestforquote.h"
#include "pdfmarkupslist.h"
#include "pdfxlsxwriter.h"

#include <QCollator>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QSaveFile>
#include <QTextDocument>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace pdf
{

/// Helper functions of the request for quote
class PDFRequestForQuoteHelper
{
public:
    PDFRequestForQuoteHelper() = delete;

    /// Key of a text for the comparison (case and spaces ignored)
    static QString getKey(const QString& text) { return text.simplified().toCaseFolded(); }

    /// Adds the quantity to the line of the key (a new line is created by the function)
    template<typename CreateFunction>
    static void addQuantity(PDFRequestForQuoteLines& lines, std::map<QString, size_t>& indices, const QString& key, PDFReal quantity, CreateFunction createFunction)
    {
        auto it = indices.find(key);
        if (it == indices.end())
        {
            it = indices.emplace(key, lines.size()).first;
            lines.push_back(createFunction());
        }
        lines[it->second].quantity += quantity;
    }

    /// Creates the line of the cost item of the library
    static PDFRequestForQuoteLine createItemLine(const PDFCostItem& item)
    {
        PDFRequestForQuoteLine line;
        line.itemId = item.id;
        line.description = item.name;
        line.catalogNumber = item.catalogNumber.trimmed();
        line.supplier = item.supplier.trimmed();
        line.unit = item.unit;
        line.lastPrice = item.unitCost;
        line.lastPriceDate = item.priceDate;
        line.placeholder = item.placeholder;
        return line;
    }

    /// Returns the material item of the library with the name and the unit, or nullptr, if there is
    /// none or more of them. A line typed in the job details, or added there from the price library,
    /// has the name of the item only.
    static const PDFCostItem* findItemByName(const PDFEstimateLibrary& library, const QString& name, const QString& unit)
    {
        const PDFCostItem* result = nullptr;
        const QString nameKey = getKey(name);
        for (const PDFCostItem& item : library.items)
        {
            if (item.category == PDFCostCategory::Material && getKey(item.name) == nameKey && getKey(item.unit) == getKey(unit))
            {
                if (result)
                {
                    return nullptr;
                }
                result = &item;
            }
        }
        return nameKey.isEmpty() ? nullptr : result;
    }

    /// Sorts the lines in the natural order of their descriptions
    static void sortLines(PDFRequestForQuoteLines& lines)
    {
        QCollator collator;
        collator.setNumericMode(true);
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        std::stable_sort(lines.begin(), lines.end(), [&collator](const PDFRequestForQuoteLine& left, const PDFRequestForQuoteLine& right)
        {
            return collator.compare(left.description, right.description) < 0;
        });
    }

    /// Text of the HTML with the line ends kept
    static QString escape(const QString& text) { return text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")); }

    /// Writes the data into the file, which replaces an earlier file only when it is complete
    static bool writeData(const QString& fileName, const QByteArray& data, QString* errorMessage)
    {
        QSaveFile file(fileName);
        if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
        {
            if (errorMessage)
            {
                *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
            }
            return false;
        }
        return true;
    }
};

bool PDFRequestForQuoteLine::needsPrice(int days, const QDate& today) const
{
    if (placeholder || !(lastPrice > 0.0))
    {
        return true;
    }

    if (days <= 0)
    {
        return false;
    }

    return !lastPriceDate.isValid() || lastPriceDate.daysTo(today) > days;
}

QJsonObject PDFRequestForQuoteSettings::toJson() const
{
    QJsonObject object;
    object["supplier"] = supplier;
    object["projectName"] = projectName;
    object["projectAddress"] = projectAddress;
    object["company"] = company;
    object["companyAddress"] = companyAddress;
    object["contact"] = contact;
    if (requestDate.isValid())
    {
        object["requestDate"] = requestDate.toString(Qt::ISODate);
    }
    if (dueDate.isValid())
    {
        object["dueDate"] = dueDate.toString(Qt::ISODate);
    }
    object["delivery"] = delivery;
    object["notes"] = notes;
    object["roundUpQuantities"] = roundUpQuantities;
    return object;
}

PDFRequestForQuoteSettings PDFRequestForQuoteSettings::fromJson(const QJsonObject& object)
{
    PDFRequestForQuoteSettings settings;
    settings.supplier = object["supplier"].toString();
    settings.projectName = object["projectName"].toString();
    settings.projectAddress = object["projectAddress"].toString();
    settings.company = object["company"].toString();
    settings.companyAddress = object["companyAddress"].toString();
    settings.contact = object["contact"].toString();
    settings.requestDate = QDate::fromString(object["requestDate"].toString(), Qt::ISODate);
    settings.dueDate = QDate::fromString(object["dueDate"].toString(), Qt::ISODate);
    settings.delivery = object["delivery"].toString();
    settings.notes = object["notes"].toString();
    settings.roundUpQuantities = object["roundUpQuantities"].toBool(true);
    return settings;
}

PDFRequestForQuoteLines PDFRequestForQuote::createLines(const PDFWorksheetResult& bid, const PDFEstimate& estimate, const PDFEstimateLibrary& library)
{
    PDFRequestForQuoteLines lines;
    std::map<QString, size_t> indices;

    // Lines of a deduct alternate are the work, which is left out, nothing is bought for them
    std::set<QString> deductAlternateIds;
    for (const PDFWorksheetResult::AlternateTotal& alternateTotal : bid.alternates)
    {
        if (alternateTotal.alternate.deduct)
        {
            deductAlternateIds.insert(alternateTotal.alternate.id);
        }
    }

    for (const PDFWorksheetRow& row : bid.rows)
    {
        if (!row.isInBid() || row.rule || row.category != PDFCostCategory::Material || !(row.quantity > 0.0) || deductAlternateIds.count(row.alternateId))
        {
            continue;
        }

        const PDFCostItem* item = nullptr;
        if (row.estimateLineIndex >= 0 && row.estimateLineIndex < int(estimate.lines.size()))
        {
            item = library.findItem(estimate.lines[row.estimateLineIndex].itemId);
        }
        if (!item)
        {
            item = PDFRequestForQuoteHelper::findItemByName(library, row.description, row.unit);
        }

        if (item)
        {
            PDFRequestForQuoteHelper::addQuantity(lines, indices, QStringLiteral("item:") + item->id, row.quantity, [item]() { return PDFRequestForQuoteHelper::createItemLine(*item); });
        }
        else
        {
            // A line typed in the job details, or an item no longer in the price library
            const QString key = QStringLiteral("text:%1|%2").arg(PDFRequestForQuoteHelper::getKey(row.description), PDFRequestForQuoteHelper::getKey(row.unit));
            PDFRequestForQuoteHelper::addQuantity(lines, indices, key, row.quantity, [&row]()
            {
                PDFRequestForQuoteLine line;
                line.description = row.description.simplified();
                line.unit = row.unit;
                line.lastPrice = row.unitCost;
                return line;
            });
        }
    }

    PDFRequestForQuoteHelper::sortLines(lines);
    return lines;
}

PDFRequestForQuoteLines PDFRequestForQuote::createLines(const PDFEstimate& estimate, const PDFEstimateLibrary& library)
{
    PDFRequestForQuoteLines lines;
    std::map<QString, size_t> indices;

    for (const PDFEstimateLine& estimateLine : estimate.lines)
    {
        if (!estimateLine.priced || estimateLine.category != PDFCostCategory::Material || !(estimateLine.quantity > 0.0))
        {
            continue;
        }

        const PDFCostItem* item = library.findItem(estimateLine.itemId);
        if (!item)
        {
            item = PDFRequestForQuoteHelper::findItemByName(library, estimateLine.itemName, estimateLine.unit);
        }

        if (item)
        {
            PDFRequestForQuoteHelper::addQuantity(lines, indices, QStringLiteral("item:") + item->id, estimateLine.quantity, [item]() { return PDFRequestForQuoteHelper::createItemLine(*item); });
        }
        else
        {
            const QString key = QStringLiteral("text:%1|%2").arg(PDFRequestForQuoteHelper::getKey(estimateLine.itemName), PDFRequestForQuoteHelper::getKey(estimateLine.unit));
            PDFRequestForQuoteHelper::addQuantity(lines, indices, key, estimateLine.quantity, [&estimateLine]()
            {
                PDFRequestForQuoteLine line;
                line.description = estimateLine.itemName.simplified();
                line.unit = estimateLine.unit;
                line.lastPrice = estimateLine.unitCost;
                line.placeholder = estimateLine.placeholder;
                return line;
            });
        }
    }

    PDFRequestForQuoteHelper::sortLines(lines);
    return lines;
}

QStringList PDFRequestForQuote::getSuppliers(const PDFRequestForQuoteLines& lines)
{
    std::map<QString, QString> suppliers;
    for (const PDFRequestForQuoteLine& line : lines)
    {
        if (!line.supplier.trimmed().isEmpty())
        {
            suppliers.emplace(PDFRequestForQuoteHelper::getKey(line.supplier), line.supplier.simplified());
        }
    }

    QStringList result;
    for (const auto& supplier : suppliers)
    {
        result << supplier.second;
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(result.begin(), result.end(), [&collator](const QString& left, const QString& right) { return collator.compare(left, right) < 0; });
    return result;
}

void PDFRequestForQuote::selectLines(PDFRequestForQuoteLines& lines, bool filterSupplier, const QString& supplier, bool needsPriceOnly, int days, const QDate& today)
{
    const QString supplierKey = PDFRequestForQuoteHelper::getKey(supplier);
    for (PDFRequestForQuoteLine& line : lines)
    {
        line.included = (!filterSupplier || PDFRequestForQuoteHelper::getKey(line.supplier) == supplierKey) &&
                        (!needsPriceOnly || line.needsPrice(days, today));
    }
}

int PDFRequestForQuote::getIncludedCount(const PDFRequestForQuoteLines& lines)
{
    return int(std::count_if(lines.cbegin(), lines.cend(), [](const PDFRequestForQuoteLine& line) { return line.included; }));
}

PDFReal PDFRequestForQuote::getQuantity(const PDFRequestForQuoteLine& line, const PDFRequestForQuoteSettings& settings)
{
    if (!settings.roundUpQuantities)
    {
        return line.quantity;
    }

    // 12.0000001 pieces computed from the lengths are 12 pieces, not 13
    return qMax(0.0, std::ceil(line.quantity - 1e-6));
}

QString PDFRequestForQuote::formatQuantity(PDFReal quantity)
{
    const QLocale locale;
    const PDFReal rounded = std::round(quantity * 100.0) / 100.0;
    if (qFuzzyCompare(1.0 + rounded, 1.0 + std::round(rounded)))
    {
        return locale.toString(std::round(rounded), 'f', 0);
    }

    QString text = locale.toString(rounded, 'f', 2);
    if (text.endsWith(QLatin1Char('0')))
    {
        text.chop(1);
    }
    return text;
}

QString PDFRequestForQuote::getSubject(const PDFRequestForQuoteSettings& settings)
{
    const QString projectName = settings.projectName.simplified();
    return projectName.isEmpty() ? PDFTranslationContext::tr("Request for Quote") : PDFTranslationContext::tr("Request for Quote - %1").arg(projectName);
}

std::vector<std::pair<QString, QString>> PDFRequestForQuote::getHeaderLines(const PDFRequestForQuoteSettings& settings)
{
    std::vector<std::pair<QString, QString>> lines;
    auto add = [&lines](const QString& caption, const QString& text)
    {
        if (!text.trimmed().isEmpty())
        {
            lines.emplace_back(caption, text.trimmed());
        }
    };

    const QLocale locale;
    add(PDFTranslationContext::tr("To"), settings.supplier);
    add(PDFTranslationContext::tr("From"), settings.company);
    add(PDFTranslationContext::tr("Project"), settings.projectName);
    add(PDFTranslationContext::tr("Location"), settings.projectAddress);
    add(PDFTranslationContext::tr("Date"), settings.requestDate.isValid() ? locale.toString(settings.requestDate, QLocale::LongFormat) : QString());
    add(PDFTranslationContext::tr("Quote needed by"), settings.dueDate.isValid() ? locale.toString(settings.dueDate, QLocale::LongFormat) : QString());
    add(PDFTranslationContext::tr("Delivery"), settings.delivery);
    return lines;
}

std::vector<QStringList> PDFRequestForQuote::createTable(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings)
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Line"),
                      PDFTranslationContext::tr("Catalog Number"),
                      PDFTranslationContext::tr("Description"),
                      PDFTranslationContext::tr("Quantity"),
                      PDFTranslationContext::tr("Unit"),
                      PDFTranslationContext::tr("Unit Price"),
                      PDFTranslationContext::tr("Lead Time") });

    int number = 0;
    for (const PDFRequestForQuoteLine& line : lines)
    {
        if (!line.included)
        {
            continue;
        }

        table.push_back({ QString::number(++number),
                          line.catalogNumber,
                          line.description,
                          formatQuantity(getQuantity(line, settings)),
                          line.unit,
                          QString(),
                          QString() });
    }

    return table;
}

QString PDFRequestForQuote::createText(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings)
{
    QStringList text;
    text << getSubject(settings);
    text << QString();

    for (const auto& headerLine : getHeaderLines(settings))
    {
        text << QStringLiteral("%1: %2").arg(headerLine.first, QString(headerLine.second).replace(QLatin1Char('\n'), QLatin1String(", ")));
    }
    text << QString();
    text << PDFTranslationContext::tr("Please quote the following material with the unit prices and the lead times:");
    text << QString();

    int number = 0;
    for (const PDFRequestForQuoteLine& line : lines)
    {
        if (!line.included)
        {
            continue;
        }

        // 1. 12 ea - 25 ft square steel pole (SSS-25-4-11)
        QString row = QStringLiteral("%1. %2 %3 - %4").arg(++number).arg(formatQuantity(getQuantity(line, settings)), line.unit, line.description).simplified();
        if (!line.catalogNumber.isEmpty())
        {
            row += QStringLiteral(" (%1)").arg(line.catalogNumber);
        }
        text << row;
    }

    if (!settings.notes.trimmed().isEmpty())
    {
        text << QString();
        text << settings.notes.trimmed();
    }

    text << QString();
    text << PDFTranslationContext::tr("Thank you,");
    if (!settings.contact.trimmed().isEmpty())
    {
        text << settings.contact.trimmed();
    }
    else if (!settings.company.trimmed().isEmpty())
    {
        text << settings.company.trimmed();
    }

    return text.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString PDFRequestForQuote::createHtml(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings)
{
    auto escape = &PDFRequestForQuoteHelper::escape;

    QString html;
    html += QLatin1String("<html><body style=\"font-family: sans-serif; font-size: 10pt;\">");
    if (!settings.company.trimmed().isEmpty())
    {
        html += QString("<p style=\"font-size: 16pt; font-weight: bold;\">%1</p>").arg(escape(settings.company.trimmed()));
    }
    if (!settings.companyAddress.trimmed().isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(settings.companyAddress.trimmed()));
    }
    html += QString("<h2>%1</h2>").arg(escape(getSubject(settings)));

    html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"2\">");
    for (const auto& headerLine : getHeaderLines(settings))
    {
        html += QString("<tr><td><b>%1:</b>&nbsp;&nbsp;</td><td>%2</td></tr>").arg(escape(headerLine.first), escape(headerLine.second));
    }
    html += QLatin1String("</table>");

    html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("Please quote the following material with the unit prices and the lead times:")));

    const std::vector<QStringList> table = createTable(lines, settings);
    html += QLatin1String("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"4\" border=\"1\" style=\"border-collapse: collapse; border-color: #808080;\">");
    for (size_t i = 0; i < table.size(); ++i)
    {
        const QStringList& row = table[i];
        html += QLatin1String(i == 0 ? "<tr style=\"background-color: #e8e8e8;\">" : "<tr>");
        for (int column = 0; column < row.size(); ++column)
        {
            // Line and Quantity are numbers
            const bool isNumber = column == 0 || column == 3;
            const QString cell = escape(row[column]);
            if (i == 0)
            {
                html += QString("<th align=\"%1\">%2</th>").arg(isNumber ? "right" : "left", cell);
            }
            else
            {
                html += QString("<td align=\"%1\">%2</td>").arg(isNumber ? "right" : "left", cell.isEmpty() ? QStringLiteral("&nbsp;") : cell);
            }
        }
        html += QLatin1String("</tr>");
    }
    html += QLatin1String("</table>");

    if (!settings.notes.trimmed().isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(settings.notes.trimmed()));
    }
    if (!settings.contact.trimmed().isEmpty())
    {
        html += QString("<p>%1<br>%2</p>").arg(escape(PDFTranslationContext::tr("Please send the quote to:")), escape(settings.contact.trimmed()));
    }

    html += QLatin1String("</body></html>");
    return html;
}

QString PDFRequestForQuote::createCsv(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings)
{
    std::vector<QStringList> table;
    table.push_back({ getSubject(settings) });
    for (const auto& headerLine : getHeaderLines(settings))
    {
        table.push_back({ headerLine.first, QString(headerLine.second).replace(QLatin1Char('\n'), QLatin1String(", ")) });
    }
    table.push_back({ });

    std::vector<QStringList> lineTable = createTable(lines, settings);
    int lineIndex = 0;
    for (size_t i = 0; i < lineTable.size(); ++i)
    {
        if (i > 0)
        {
            // Quantities as plain numbers, a spreadsheet reads 1,235 as a text or as 1.235
            while (lineIndex < int(lines.size()) && !lines[lineIndex].included)
            {
                ++lineIndex;
            }
            lineTable[i][3] = QString::number(getQuantity(lines[lineIndex], settings), 'f', 2);
            while (lineTable[i][3].contains(QLatin1Char('.')) && (lineTable[i][3].endsWith(QLatin1Char('0')) || lineTable[i][3].endsWith(QLatin1Char('.'))))
            {
                lineTable[i][3].chop(1);
            }
            ++lineIndex;
        }
        table.push_back(std::move(lineTable[i]));
    }

    return PDFMarkupsList::createCsv(table);
}

QByteArray PDFRequestForQuote::createXlsx(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings, bool compress)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    std::vector<Row> rows;
    rows.push_back({ Cell::createText(getSubject(settings), PDFXlsxWorkbook::StyleTitle) });
    for (const auto& headerLine : getHeaderLines(settings))
    {
        rows.push_back({ Cell::createText(headerLine.first, PDFXlsxWorkbook::StyleBold), Cell::createText(QString(headerLine.second).replace(QLatin1Char('\n'), QLatin1String(", "))) });
    }
    rows.push_back({ });

    // Header of the table with the price extended by the spreadsheet
    Row header;
    const std::vector<QStringList> table = createTable(lines, settings);
    for (const QString& text : table.front())
    {
        header.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
    }
    header.insert(header.begin() + 6, Cell::createText(PDFTranslationContext::tr("Extended Price"), PDFXlsxWorkbook::StyleBold));
    rows.push_back(header);
    const int headerRowCount = int(rows.size());

    int number = 0;
    for (const PDFRequestForQuoteLine& line : lines)
    {
        if (!line.included)
        {
            continue;
        }

        const PDFReal quantity = getQuantity(line, settings);
        const bool isWhole = qFuzzyCompare(1.0 + quantity, 1.0 + std::round(quantity));
        const QString rowName = QString::number(rows.size() + 1);

        Row row;
        row.push_back(Cell::createNumber(++number, PDFXlsxWorkbook::StyleInteger));
        row.push_back(Cell::createText(line.catalogNumber));
        row.push_back(Cell::createText(line.description));
        row.push_back(Cell::createNumber(quantity, isWhole ? PDFXlsxWorkbook::StyleInteger : PDFXlsxWorkbook::StyleNumber));
        row.push_back(Cell::createText(line.unit));
        row.push_back(Cell{ Cell::Type::Empty, QString(), 0.0, PDFXlsxWorkbook::StyleUnitPrice });
        row.push_back(Cell::createFormula(QString("D%1*F%1").arg(rowName), 0.0, PDFXlsxWorkbook::StyleCurrency));
        rows.push_back(row);
    }

    if (number > 0)
    {
        Row totalRow(5);
        totalRow.push_back(Cell::createText(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold));
        totalRow.push_back(Cell::createFormula(QString("SUM(G%1:G%2)").arg(headerRowCount + 1).arg(rows.size()), 0.0, PDFXlsxWorkbook::StyleBoldCurrency));
        rows.push_back(totalRow);
    }

    if (!settings.notes.trimmed().isEmpty())
    {
        rows.push_back({ });
        for (const QString& note : settings.notes.trimmed().split(QLatin1Char('\n')))
        {
            rows.push_back({ Cell::createText(note) });
        }
    }
    if (!settings.contact.trimmed().isEmpty())
    {
        rows.push_back({ });
        rows.push_back({ Cell::createText(PDFTranslationContext::tr("Please send the quote to:"), PDFXlsxWorkbook::StyleBold) });
        for (const QString& contactLine : settings.contact.trimmed().split(QLatin1Char('\n')))
        {
            rows.push_back({ Cell::createText(contactLine) });
        }
    }

    PDFXlsxWorkbook workbook;
    workbook.addSheet(PDFTranslationContext::tr("Request for Quote"), std::move(rows), { 16, 24, 48, 12, 8, 14, 16, 16 }, headerRowCount);
    return workbook.create(compress);
}

bool PDFRequestForQuote::writeFile(const QString& fileName, const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings, QString* errorMessage)
{
    if (getIncludedCount(lines) == 0)
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("The request for quote has no lines.");
        }
        return false;
    }

    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("xlsx"))
    {
        return PDFRequestForQuoteHelper::writeData(fileName, createXlsx(lines, settings), errorMessage);
    }
    if (suffix == QLatin1String("txt"))
    {
        return PDFRequestForQuoteHelper::writeData(fileName, createText(lines, settings).replace(QLatin1Char('\n'), QLatin1String("\r\n")).toUtf8(), errorMessage);
    }
    if (suffix == QLatin1String("html") || suffix == QLatin1String("htm"))
    {
        return PDFRequestForQuoteHelper::writeData(fileName, createHtml(lines, settings).toUtf8(), errorMessage);
    }
    if (suffix != QLatin1String("pdf"))
    {
        // The byte order mark tells Excel, that the file is UTF-8
        return PDFRequestForQuoteHelper::writeData(fileName, QByteArray("\xEF\xBB\xBF") + createCsv(lines, settings).toUtf8(), errorMessage);
    }

    // An earlier request is replaced only by a completely written one
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    {
        QPdfWriter writer(&file);
        // The document adds its own margin of 2 cm with the page number
        writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Portrait, QMarginsF(0, 0, 0, 0), QPageLayout::Point));
        writer.setResolution(300);
        writer.setTitle(getSubject(settings));
        writer.setCreator(QStringLiteral("PDF4QT"));

        QTextDocument document;
        document.setHtml(createHtml(lines, settings));
        document.print(&writer);
    }

    if (file.error() != QFile::NoError || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    return true;
}

}   // namespace pdf
