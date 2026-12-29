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

#include "pdfaccountingexport.h"
#include "pdfestimate.h"

#include <QDir>
#include <QRegularExpression>
#include <QSaveFile>

#include <cmath>
#include <map>

namespace pdf
{

/// Formatting of the fields of the exported files
class PDFAccountingExportHelper
{
public:
    PDFAccountingExportHelper() = delete;

    /// Cell of a CSV table - numbers are written as they are, texts are quoted when needed
    struct Cell
    {
        QString text;
        bool number = false;
    };

    static PDFReal roundCents(PDFReal value)
    {
        return std::round(value * 100.0) / 100.0;
    }

    /// Number with a decimal point and at most \p decimals decimal places (trailing zeros removed)
    static QString formatNumber(PDFReal value, int decimals)
    {
        QString text = QString::number(value, 'f', decimals);
        if (text.contains(QLatin1Char('.')))
        {
            while (text.endsWith(QLatin1Char('0')))
            {
                text.chop(1);
            }
            if (text.endsWith(QLatin1Char('.')))
            {
                text.chop(1);
            }
        }
        if (text == QLatin1String("-0"))
        {
            text = QStringLiteral("0");
        }
        return text;
    }

    static QString formatAmount(PDFReal value)
    {
        const QString text = QString::number(roundCents(value), 'f', 2);
        return text == QLatin1String("-0.00") ? QStringLiteral("0.00") : text;
    }

    static QString formatDate(const QDate& date)
    {
        return date.toString(QStringLiteral("MM/dd/yyyy"));
    }

    static PDFReal roundPrice(PDFReal value)
    {
        return std::round(value * 1e5) / 1e5;
    }

    /// Is the product of the written quantity and price the written amount in cents?
    static bool isAmount(PDFReal product, PDFReal amount)
    {
        return std::abs(product - amount) < 0.0045;
    }

    /// Name of an item: at most 31 characters, unique among the used names (case insensitive)
    static QString makeUniqueName(const QString& name, QStringList& usedNames)
    {
        constexpr int MAX_LENGTH = 31;
        QString candidate = name.left(MAX_LENGTH).trimmed();
        for (int number = 2; usedNames.contains(candidate, Qt::CaseInsensitive); ++number)
        {
            const QString suffix = QStringLiteral(" %1").arg(number);
            candidate = name.left(MAX_LENGTH - suffix.size()).trimmed() + suffix;
        }

        usedNames << candidate;
        return candidate;
    }

    /// Text field of an IIF file: no tabs, line breaks or quotes
    static QString iifText(QString text)
    {
        text.replace(QLatin1Char('\t'), QLatin1Char(' '));
        text.replace(QLatin1Char('\r'), QLatin1Char(' '));
        text.replace(QLatin1Char('\n'), QLatin1Char(' '));

        // Inches of the conduit sizes stay inches (2" PVC = 2 in. PVC, never 2' PVC)
        static const QRegularExpression inchExpression(QStringLiteral("([\\d\u00BC-\u00BE])\\s*(?:\"|\u2033|\u201D|'')(?=(\\w?))"));
        QRegularExpressionMatch match = inchExpression.match(text);
        while (match.hasMatch())
        {
            text.replace(match.capturedStart(), match.capturedLength(), match.captured(1) + (match.captured(2).isEmpty() ? QStringLiteral(" in.") : QStringLiteral(" in. ")));
            match = inchExpression.match(text);
        }
        text.replace(QLatin1Char('"'), QLatin1Char('\''));
        return text.simplified();
    }

    /// Text in the Windows code page 1252, other characters are replaced by similar ones
    static QByteArray toWindowsText(const QString& text)
    {
        static const std::map<char16_t, const char*> replacements = {
            { u'\u20AC', "\x80" }, { u'\u2026', "\x85" }, { u'\u2018', "\x91" }, { u'\u2019', "\x92" }, { u'\u201C', "\x93" }, { u'\u201D', "\x94" },
            { u'\u2022', "\x95" }, { u'\u2013', "\x96" }, { u'\u2014', "\x97" }, { u'\u2122', "\x99" }, { u'\u2032', "'" }, { u'\u2033', " in." },
            { u'\u2010', "-" }, { u'\u2011', "-" }, { u'\u2212', "-" }, { u'\u2264', "<=" }, { u'\u2265', ">=" }, { u'\u2205', "\xD8" }, { u'\u2300', "\xD8" } };
        QByteArray result;
        result.reserve(text.size());
        for (const QChar& character : text)
        {
            auto it = replacements.find(character.unicode());
            if (it != replacements.cend())
            {
                result += it->second;
            }
            else
            {
                result += character.unicode() < 0x80 || (character.unicode() >= 0xA0 && character.unicode() <= 0xFF) ? char(character.unicode()) : '?';
            }
        }
        return result;
    }

    static QString csvField(const Cell& cell)
    {
        QString text = cell.text;
        if (!cell.number && !text.isEmpty() && QStringLiteral("=+-@").contains(text.front()))
        {
            // Formula injection: a text is never a formula of the spreadsheet
            text.prepend(QLatin1Char('\''));
        }
        if (text.contains(QLatin1Char(',')) || text.contains(QLatin1Char('"')) || text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r')))
        {
            text.replace(QLatin1String("\""), QLatin1String("\"\""));
            text = QLatin1Char('"') + text + QLatin1Char('"');
        }
        return text;
    }

    /// CSV in UTF-8 with the byte order mark, comma separated (accounting programs expect commas)
    static QByteArray createCsv(const std::vector<std::vector<Cell>>& rows)
    {
        QString text;
        for (const std::vector<Cell>& row : rows)
        {
            QStringList fields;
            for (const Cell& cell : row)
            {
                fields << csvField(cell);
            }
            text += fields.join(QLatin1Char(',')) + QStringLiteral("\r\n");
        }
        return QByteArray("\xEF\xBB\xBF") + text.toUtf8();
    }

    static Cell text(const QString& value) { return Cell{ value, false }; }
    static Cell number(const QString& value) { return Cell{ value, true }; }

    static QDate getDate(const PDFAccountingExportSettings& settings)
    {
        return settings.date.isValid() ? settings.date : QDate::currentDate();
    }

    /// Unique items of the lines (first line of each item)
    static std::vector<const PDFAccountingLine*> getItems(const std::vector<PDFAccountingLine>& lines)
    {
        std::vector<const PDFAccountingLine*> items;
        QStringList names;
        for (const PDFAccountingLine& line : lines)
        {
            if (!names.contains(line.item, Qt::CaseInsensitive))
            {
                names << line.item;
                items.push_back(&line);
            }
        }
        return items;
    }

    static bool isService(PDFCostCategory category)
    {
        return category == PDFCostCategory::Labor || category == PDFCostCategory::Subcontract;
    }
};

QJsonObject PDFAccountingExportSettings::toJson() const
{
    QJsonObject object;
    object["format"] = int(format);
    object["customer"] = customer;
    object["estimateNumber"] = estimateNumber;
    object["incomeAccount"] = incomeAccount;
    object["expenseAccount"] = expenseAccount;
    object["costCode"] = costCode;
    object["markupsAsLines"] = markupsAsLines;
    return object;
}

PDFAccountingExportSettings PDFAccountingExportSettings::fromJson(const QJsonObject& object)
{
    PDFAccountingExportSettings settings;
    settings.format = PDFAccountingFormat(qBound(0, object["format"].toInt(int(settings.format)), int(PDFAccountingFormat::LastFormat) - 1));
    settings.customer = object["customer"].toString();
    settings.estimateNumber = object["estimateNumber"].toString();
    settings.incomeAccount = object["incomeAccount"].toString(settings.incomeAccount);
    settings.expenseAccount = object["expenseAccount"].toString(settings.expenseAccount);
    settings.costCode = object["costCode"].toString();
    settings.markupsAsLines = object["markupsAsLines"].toBool(settings.markupsAsLines);
    return settings;
}

QString PDFAccountingExport::makeItemName(const QString& text, QStringList& usedNames)
{
    QString name = text;
    name.replace(QLatin1Char(':'), QLatin1Char('-'));
    name = name.simplified();
    if (name.isEmpty())
    {
        name = PDFTranslationContext::tr("Item");
    }
    return PDFAccountingExportHelper::makeUniqueName(name, usedNames);
}

QString PDFAccountingExport::getCustomer(const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings)
{
    for (const QString& name : { settings.customer, job.client, job.projectName })
    {
        const QString customer = name.simplified().replace(QLatin1Char(':'), QLatin1Char('-'));
        if (!customer.isEmpty())
        {
            return customer.left(41);
        }
    }
    return PDFTranslationContext::tr("Customer");
}

std::vector<PDFAccountingLine> PDFAccountingExport::createLines(const PDFWorksheetResult& result, const PDFAccountingExportSettings& settings)
{
    struct Part
    {
        QString alternateId;
        QString name;
        const PDFWorksheetTotals* totals = nullptr;
        PDFReal sign = 1.0;
    };

    std::vector<Part> parts = { Part{ QString(), QString(), &result.base, 1.0 } };
    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        if (alternate.alternate.isInTotal())
        {
            parts.push_back(Part{ alternate.alternate.id, alternate.alternate.name, &alternate.totals, alternate.alternate.deduct ? -1.0 : 1.0 });
        }
    }

    std::vector<PDFAccountingLine> lines;
    QStringList usedNames;
    std::map<QString, QString> itemNames;
    auto getItemName = [&](const QString& text)
    {
        const QString key = text.toCaseFolded();
        auto it = itemNames.find(key);
        if (it == itemNames.cend())
        {
            it = itemNames.emplace(key, makeItemName(text, usedNames)).first;
        }
        return it->second;
    };

    PDFReal previousTotal = 0.0;    // total of the previous parts, not rounded
    for (const Part& part : parts)
    {
        const PDFReal partTotal = part.sign * part.totals->total;
        const size_t firstLine = lines.size();
        const PDFReal factor = (!settings.markupsAsLines && part.totals->cost != 0.0) ? part.totals->total / part.totals->cost : 1.0;
        const QString alternatePrefix = part.name.isEmpty() ? QString() : PDFTranslationContext::tr("Alternate %1: ").arg(part.name);

        for (const PDFWorksheetRow& row : result.rows)
        {
            if (!row.isInBid() || row.alternateId != part.alternateId)
            {
                continue;
            }

            PDFAccountingLine line;
            const QString itemText = !row.description.isEmpty() ? row.description : row.takeoffLabel;
            line.item = getItemName(itemText);
            QString description = itemText;
            if (!row.takeoffLabel.isEmpty() && row.takeoffLabel.compare(itemText, Qt::CaseInsensitive) != 0)
            {
                description = QStringLiteral("%1 - %2").arg(row.takeoffLabel, itemText);
            }
            if (!row.space.isEmpty())
            {
                description += QStringLiteral(" (%1)").arg(row.space);
            }
            line.description = alternatePrefix + description;
            line.itemDescription = itemText;
            line.takeoffLabel = row.takeoffLabel;
            line.costCode = !settings.costCode.isEmpty() ? settings.costCode : (!row.phase.isEmpty() ? row.phase : (!row.takeoffLabel.isEmpty() ? row.takeoffLabel : itemText));
            line.category = row.category;
            // The quantity as it is written, so the price multiplied by it is the amount
            const PDFReal quantity = std::round(row.quantity * 1e4) / 1e4;
            line.quantity = quantity > 0.0 ? quantity : 1.0;
            line.unit = quantity > 0.0 ? row.unit : QString();
            line.cost = part.sign * row.total;
            line.unitCost = line.cost / line.quantity;
            line.amount = PDFAccountingExportHelper::roundCents(line.cost * factor);
            line.alternate = part.name;
            lines.push_back(std::move(line));
        }

        if (lines.size() == firstLine)
        {
            previousTotal += partTotal;
            continue;
        }

        if (settings.markupsAsLines)
        {
            auto addMarkupLine = [&](const QString& name, PDFReal value)
            {
                const PDFReal amount = PDFAccountingExportHelper::roundCents(part.sign * value);
                if (amount == 0.0)
                {
                    return;
                }

                PDFAccountingLine line;
                line.item = getItemName(name);
                line.description = alternatePrefix + name;
                line.itemDescription = name;
                line.costCode = !settings.costCode.isEmpty() ? settings.costCode : name;
                line.category = PDFCostCategory::Other;
                line.amount = amount;
                line.markupLine = true;
                line.alternate = part.name;
                lines.push_back(std::move(line));
            };

            for (size_t i = 0; i < part.totals->categoryMarkups.size(); ++i)
            {
                addMarkupLine(PDFTranslationContext::tr("Markup - %1").arg(PDFEstimator::getCategoryName(PDFCostCategory(i))), part.totals->categoryMarkups[i]);
            }
            addMarkupLine(PDFTranslationContext::tr("Sales Tax on Material"), part.totals->tax);
            addMarkupLine(PDFTranslationContext::tr("Overhead and Profit"), part.totals->overheadProfit);
            addMarkupLine(PDFTranslationContext::tr("Contingency"), part.totals->contingency);
            addMarkupLine(PDFTranslationContext::tr("Bond"), part.totals->bond);
        }

        // Rounding: the lines of the parts sum exactly to the bid total in cents
        const PDFReal target = PDFAccountingExportHelper::roundCents(previousTotal + partTotal) - PDFAccountingExportHelper::roundCents(previousTotal);
        previousTotal += partTotal;

        // The programs multiply the quantity by the price (5 decimals), so the amount of a line
        // is their product (12345.67 ft of wire can't have the amount exact to a cent). The cents
        // go to the largest line of a small quantity, whose price can hold them, a line of a markup
        // is preferred.
        PDFReal sum = 0.0;
        size_t adjusted = lines.size();
        size_t largest = firstLine;
        for (size_t i = firstLine; i < lines.size(); ++i)
        {
            PDFAccountingLine& line = lines[i];
            line.unitPrice = PDFAccountingExportHelper::roundPrice(line.amount / line.quantity);
            line.amount = PDFAccountingExportHelper::roundCents(line.quantity * line.unitPrice);
            sum += line.amount;

            if (std::abs(line.amount) > std::abs(lines[largest].amount))
            {
                largest = i;
            }
            const bool canHoldCents = line.quantity <= 800.0;
            if (canHoldCents && (adjusted == lines.size() || (line.markupLine && !lines[adjusted].markupLine) ||
                                 (line.markupLine == lines[adjusted].markupLine && std::abs(line.amount) > std::abs(lines[adjusted].amount))))
            {
                adjusted = i;
            }
        }

        const PDFReal difference = PDFAccountingExportHelper::roundCents(target - sum);
        if (difference != 0.0)
        {
            if (adjusted == lines.size())
            {
                // Only long runs: the largest one is a lump sum with its quantity in the description
                adjusted = largest;
                PDFAccountingLine& line = lines[adjusted];
                line.description += QStringLiteral(" (%1)").arg(QStringLiteral("%1 %2").arg(PDFAccountingExportHelper::formatNumber(line.quantity, 4), line.unit).trimmed());
                line.quantity = 1.0;
                line.unit = QStringLiteral("ls");
                line.unitCost = line.cost;
            }
            PDFAccountingLine& line = lines[adjusted];
            line.amount = PDFAccountingExportHelper::roundCents(line.amount + difference);
            line.unitPrice = PDFAccountingExportHelper::roundPrice(line.amount / line.quantity);
        }
    }

    return lines;
}

QByteArray PDFAccountingExport::createIif(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings)
{
    using Helper = PDFAccountingExportHelper;

    const std::vector<PDFAccountingLine> lines = createLines(result, settings);
    const QString customer = Helper::iifText(getCustomer(job, settings)).left(41);
    const QString date = Helper::formatDate(Helper::getDate(settings));
    const QString documentNumber = Helper::iifText(settings.estimateNumber);
    const QString incomeAccount = Helper::iifText(settings.incomeAccount);
    const QString expenseAccount = Helper::iifText(settings.expenseAccount);

    QStringList rows;
    auto addRow = [&rows](const QStringList& fields) { rows << fields.join(QLatin1Char('\t')); };

    // Names of the items without the inch marks, unique also after the replacement
    std::map<QString, QString> itemNames;
    QStringList usedNames;
    for (const PDFAccountingLine* item : Helper::getItems(lines))
    {
        itemNames[item->item] = Helper::makeUniqueName(Helper::iifText(item->item), usedNames);
    }

    // Customer (QuickBooks keeps an existing customer of the name)
    QStringList address = { customer };
    for (const QString& addressLine : job.clientAddress.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
    {
        if (address.size() < 5)
        {
            address << Helper::iifText(addressLine);
        }
    }
    while (address.size() < 5)
    {
        address << QString();
    }
    addRow({ "!CUST", "NAME", "BADDR1", "BADDR2", "BADDR3", "BADDR4", "BADDR5" });
    addRow(QStringList({ "CUST", customer }) + address);

    // Items of the lines (QuickBooks keeps existing items of the names)
    addRow({ "!INVITEM", "NAME", "INVITEMTYPE", "DESC", "PURCHASEDESC", "ACCNT", "COGSACCNT", "PRICE", "COST", "TAXABLE" });
    for (const PDFAccountingLine* item : Helper::getItems(lines))
    {
        QString type = QStringLiteral("OTHC");
        if (!item->markupLine)
        {
            type = Helper::isService(item->category) ? QStringLiteral("SERV") : QStringLiteral("PART");
            if (item->category == PDFCostCategory::Other)
            {
                type = QStringLiteral("OTHC");
            }
        }
        const QString description = Helper::iifText(item->itemDescription);
        addRow({ "INVITEM", itemNames[item->item], type, description, description, incomeAccount, expenseAccount,
                 Helper::formatNumber(std::abs(item->getUnitPrice()), 5), Helper::formatNumber(std::abs(item->unitCost), 5), "N" });
    }

    // Estimate: the header is the total for the customer, the lines are negative (as the lines of an invoice)
    PDFReal total = 0.0;
    for (const PDFAccountingLine& line : lines)
    {
        total += line.amount;
    }

    addRow({ "!TRNS", "TRNSID", "TRNSTYPE", "DATE", "ACCNT", "NAME", "AMOUNT", "DOCNUM", "MEMO" });
    addRow({ "!SPL", "SPLID", "TRNSTYPE", "DATE", "ACCNT", "NAME", "AMOUNT", "DOCNUM", "MEMO", "QNTY", "PRICE", "INVITEM", "TAXABLE" });
    addRow({ "!ENDTRNS" });
    addRow({ "TRNS", QString(), "ESTIMATES", date, "Estimates", customer, Helper::formatAmount(total), documentNumber, Helper::iifText(job.projectName) });
    for (const PDFAccountingLine& line : lines)
    {
        addRow({ "SPL", QString(), "ESTIMATES", date, incomeAccount, QString(), Helper::formatAmount(-line.amount), documentNumber,
                 Helper::iifText(line.description), Helper::formatNumber(-line.quantity, 4), Helper::formatNumber(line.getUnitPrice(), 5), itemNames[line.item], "N" });
    }
    addRow({ "ENDTRNS" });

    // QuickBooks Desktop reads the IIF files in the code page of Windows
    return Helper::toWindowsText(rows.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n"));
}

QByteArray PDFAccountingExport::createQuickBooksOnlineEstimate(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings)
{
    using Helper = PDFAccountingExportHelper;

    const std::vector<PDFAccountingLine> lines = createLines(result, settings);
    const QDate date = Helper::getDate(settings);
    const QString customer = getCustomer(job, settings);
    const QString address = job.clientAddress.split(QLatin1Char('\n'), Qt::SkipEmptyParts).join(QStringLiteral(", "));

    std::vector<std::vector<Helper::Cell>> rows;
    rows.push_back({ Helper::text("Estimate No"), Helper::text("Customer"), Helper::text("Estimate Date"), Helper::text("Expiration Date"),
                     Helper::text("Billing Address Line 1"), Helper::text("Memo"), Helper::text("Product/Service"),
                     Helper::text("Product/Service Description"), Helper::text("Product/Service Quantity"), Helper::text("Product/Service Rate"),
                     Helper::text("Product/Service Amount"), Helper::text("Product/Service Taxable") });
    for (const PDFAccountingLine& line : lines)
    {
        rows.push_back({ Helper::text(settings.estimateNumber), Helper::text(customer), Helper::text(Helper::formatDate(date)),
                         Helper::text(Helper::formatDate(date.addDays(qMax(0, job.validityDays)))), Helper::text(address), Helper::text(job.projectName),
                         Helper::text(line.item), Helper::text(line.description), Helper::number(Helper::formatNumber(line.quantity, 4)),
                         Helper::number(Helper::formatNumber(line.getUnitPrice(), 5)), Helper::number(Helper::formatAmount(line.amount)), Helper::text("N") });
    }
    return Helper::createCsv(rows);
}

QByteArray PDFAccountingExport::createQuickBooksOnlineItems(const PDFWorksheetResult& result, const PDFAccountingExportSettings& settings)
{
    using Helper = PDFAccountingExportHelper;

    const std::vector<PDFAccountingLine> lines = createLines(result, settings);
    std::vector<std::vector<Helper::Cell>> rows;
    rows.push_back({ Helper::text("Product/Service Name"), Helper::text("Sales Description"), Helper::text("SKU"), Helper::text("Type"),
                     Helper::text("Sales Price / Rate"), Helper::text("Income Account"), Helper::text("Purchase Description"),
                     Helper::text("Purchase Cost"), Helper::text("Expense Account") });
    for (const PDFAccountingLine* item : Helper::getItems(lines))
    {
        const bool service = item->markupLine || Helper::isService(item->category) || item->category == PDFCostCategory::Other;
        rows.push_back({ Helper::text(item->item), Helper::text(item->itemDescription), Helper::text(QString()),
                         Helper::text(service ? QStringLiteral("Service") : QStringLiteral("Non-inventory")),
                         Helper::number(Helper::formatNumber(std::abs(item->getUnitPrice()), 5)), Helper::text(settings.incomeAccount),
                         Helper::text(item->itemDescription), Helper::number(Helper::formatNumber(std::abs(item->unitCost), 5)),
                         Helper::text(settings.expenseAccount) });
    }
    return Helper::createCsv(rows);
}

QString PDFAccountingExport::getCostType(PDFCostCategory category)
{
    switch (category)
    {
        case PDFCostCategory::Material:
            return QStringLiteral("Material");
        case PDFCostCategory::Labor:
            return QStringLiteral("Labor");
        case PDFCostCategory::Equipment:
            return QStringLiteral("Equipment");
        case PDFCostCategory::Subcontract:
            return QStringLiteral("Subcontractor");
        default:
            return QStringLiteral("Other");
    }
}

QByteArray PDFAccountingExport::createBuildertrend(const PDFWorksheetResult& result, const PDFAccountingExportSettings& settings)
{
    using Helper = PDFAccountingExportHelper;

    const std::vector<PDFAccountingLine> lines = createLines(result, settings);
    std::vector<std::vector<Helper::Cell>> rows;
    rows.push_back({ Helper::text("Title"), Helper::text("Cost Code"), Helper::text("Description"), Helper::text("Quantity"), Helper::text("Unit"),
                     Helper::text("Unit Cost"), Helper::text("Cost Type"), Helper::text("Markup"), Helper::text("Markup Type"),
                     Helper::text("Builder Cost"), Helper::text("Owner Price") });
    for (const PDFAccountingLine& line : lines)
    {
        // A markup line is a cost of its own amount for Buildertrend,
        // and the owner price is quantity x unit cost x markup, so the cost and the markup are
        // the values giving the amount
        const PDFReal unitCost = line.markupLine ? line.unitPrice : Helper::roundPrice(line.unitCost);
        const PDFReal exactCost = line.quantity * unitCost;
        const PDFReal cost = Helper::roundCents(exactCost);
        const PDFReal markup = !line.markupLine && exactCost + cost != 0.0 ? (2.0 * line.amount / (exactCost + cost) - 1.0) * 100.0 : 0.0;
        int markupDecimals = 4;
        QString markupText = Helper::formatNumber(markup, markupDecimals);
        auto isPrice = [&](PDFReal value) { return Helper::isAmount(value * (1.0 + markupText.toDouble() / 100.0), line.amount); };
        while (markupDecimals < 10 && !(isPrice(exactCost) && isPrice(cost)))
        {
            markupText = Helper::formatNumber(markup, ++markupDecimals);
        }
        rows.push_back({ Helper::text(line.item), Helper::text(line.costCode), Helper::text(line.description),
                         Helper::number(Helper::formatNumber(line.quantity, 4)), Helper::text(line.unit),
                         Helper::number(Helper::formatNumber(unitCost, 5)), Helper::text(getCostType(line.category)),
                         Helper::number(markupText), Helper::text("%"),
                         Helper::number(Helper::formatAmount(cost)), Helper::number(Helper::formatAmount(line.amount)) });
    }
    return Helper::createCsv(rows);
}

QByteArray PDFAccountingExport::createFile(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings)
{
    switch (settings.format)
    {
        case PDFAccountingFormat::QuickBooksDesktop:
            return createIif(result, job, settings);
        case PDFAccountingFormat::QuickBooksOnlineEstimate:
            return createQuickBooksOnlineEstimate(result, job, settings);
        case PDFAccountingFormat::QuickBooksOnlineItems:
            return createQuickBooksOnlineItems(result, settings);
        case PDFAccountingFormat::Buildertrend:
            return createBuildertrend(result, settings);
        default:
            Q_ASSERT(false);
            break;
    }
    return QByteArray();
}

bool PDFAccountingExport::writeFile(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job,
                                    const PDFAccountingExportSettings& settings, QString* errorMessage)
{
    // The amounts without the plans, which can't be read, are too low
    if (settings.format != PDFAccountingFormat::QuickBooksOnlineItems && !result.unreadFiles.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = PDFEstimator::getUnreadFilesError(result.unreadFiles);
        }
        return false;
    }

    // The estimate goes to the customer, it can't have placeholder prices
    if (settings.format != PDFAccountingFormat::QuickBooksOnlineItems && result.hasPlaceholders())
    {
        if (errorMessage)
        {
            *errorMessage = result.getPlaceholderError();
        }
        return false;
    }

    const QByteArray data = createFile(result, job, settings);
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }
        return false;
    }
    return true;
}

QString PDFAccountingExport::getFormatName(PDFAccountingFormat format)
{
    switch (format)
    {
        case PDFAccountingFormat::QuickBooksDesktop:
            return PDFTranslationContext::tr("QuickBooks Desktop estimate (IIF)");
        case PDFAccountingFormat::QuickBooksOnlineEstimate:
            return PDFTranslationContext::tr("QuickBooks Online estimate (CSV)");
        case PDFAccountingFormat::QuickBooksOnlineItems:
            return PDFTranslationContext::tr("QuickBooks Online products and services (CSV)");
        case PDFAccountingFormat::Buildertrend:
            return PDFTranslationContext::tr("Buildertrend estimate (CSV)");
        default:
            Q_ASSERT(false);
            break;
    }
    return QString();
}

QString PDFAccountingExport::getFormatDescription(PDFAccountingFormat format)
{
    switch (format)
    {
        case PDFAccountingFormat::QuickBooksDesktop:
            return PDFTranslationContext::tr("In QuickBooks Desktop: File > Utilities > Import > IIF Files. The customer and the items are added when they are missing, the estimate is created for the customer.");
        case PDFAccountingFormat::QuickBooksOnlineEstimate:
            return PDFTranslationContext::tr("QuickBooks Online can't import estimates by itself - import the file by an import app (SaasAnt Transactions, Transaction Pro). Import the products and services first.");
        case PDFAccountingFormat::QuickBooksOnlineItems:
            return PDFTranslationContext::tr("In QuickBooks Online: Settings > Import Data > Products and Services. The accounts must exist in the chart of accounts.");
        case PDFAccountingFormat::Buildertrend:
            return PDFTranslationContext::tr("In Buildertrend: the Estimate of the job > Import > Import from Excel, then check the mapping of the columns and of the cost codes.");
        default:
            Q_ASSERT(false);
            break;
    }
    return QString();
}

QString PDFAccountingExport::getFileFilter(PDFAccountingFormat format)
{
    return format == PDFAccountingFormat::QuickBooksDesktop ? PDFTranslationContext::tr("QuickBooks Interchange Format (*.iif)")
                                                           : PDFTranslationContext::tr("CSV file (*.csv)");
}

QString PDFAccountingExport::getFileSuffix(PDFAccountingFormat format)
{
    return format == PDFAccountingFormat::QuickBooksDesktop ? QStringLiteral("iif") : QStringLiteral("csv");
}

}   // namespace pdf
