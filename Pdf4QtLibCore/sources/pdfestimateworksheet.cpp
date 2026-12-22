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

#include "pdfestimateworksheet.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfspaces.h"
#include "pdfxlsxwriter.h"

#include <QDate>
#include <QFile>
#include <QSaveFile>
#include <QPdfWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTextDocument>
#include <QPageLayout>
#include <QPageSize>

#include <algorithm>
#include <map>
#include <set>

namespace pdf
{

/// Helper functions of the estimate worksheet
class PDFEstimateWorksheetHelper
{
public:
    PDFEstimateWorksheetHelper() = delete;

    /// Returns true, if both values are equal (NaN equals NaN)
    static bool isSame(PDFReal a, PDFReal b) { return a == b || (std::isnan(a) && std::isnan(b)); }

    /// Writes a number into the object, if it is not NaN
    static void writeOptional(QJsonObject& object, const char* key, PDFReal value);

    /// Reads an optional number (NaN, if it is missing or invalid)
    static PDFReal readOptional(const QJsonObject& object, const char* key);

    /// Reads a finite number (default value, if it is missing or invalid)
    static PDFReal readNumber(const QJsonObject& object, const char* key, PDFReal defaultValue);

    /// Returns true, if the unit is an hour
    static bool isHourUnit(const QString& unit);

    /// Adds the row to the totals
    static void addRow(PDFWorksheetTotals& totals, const PDFWorksheetRow& row);

    /// Computes the markups, the tax, overhead and profit, contingency and bond of the totals
    static void finish(PDFWorksheetTotals& totals, const PDFWorksheetResult& result);

    /// Returns the name of the part of the bid (base bid or an alternate)
    static QString getPartName(const PDFWorksheetResult& result, const QString& alternateId);

    /// Returns the catalog dictionary of the document
    static const PDFDictionary* getCatalog(const PDFObjectStorage* storage);
};

void PDFEstimateWorksheetHelper::writeOptional(QJsonObject& object, const char* key, PDFReal value)
{
    if (std::isfinite(value))
    {
        object[key] = value;
    }
}

PDFReal PDFEstimateWorksheetHelper::readOptional(const QJsonObject& object, const char* key)
{
    const QJsonValue value = object[key];
    if (!value.isDouble() || !std::isfinite(value.toDouble()))
    {
        return qQNaN();
    }
    return value.toDouble();
}

PDFReal PDFEstimateWorksheetHelper::readNumber(const QJsonObject& object, const char* key, PDFReal defaultValue)
{
    const PDFReal value = readOptional(object, key);
    return std::isnan(value) ? defaultValue : value;
}

bool PDFEstimateWorksheetHelper::isHourUnit(const QString& unit)
{
    const QString normalized = unit.trimmed().toLower();
    return normalized == QLatin1String("hr") || normalized == QLatin1String("hrs") || normalized == QLatin1String("h") ||
           normalized == QLatin1String("hour") || normalized == QLatin1String("hours") || normalized == PDFTranslationContext::tr("hr").toLower();
}

void PDFEstimateWorksheetHelper::addRow(PDFWorksheetTotals& totals, const PDFWorksheetRow& row)
{
    totals.categoryCosts[size_t(row.category)] += row.total;
    totals.laborHours += row.laborHours;
    ++totals.lineCount;
}

void PDFEstimateWorksheetHelper::finish(PDFWorksheetTotals& totals, const PDFWorksheetResult& result)
{
    totals.cost = 0.0;
    totals.categoryMarkup = 0.0;
    for (size_t i = 0; i < totals.categoryCosts.size(); ++i)
    {
        totals.categoryMarkups[i] = totals.categoryCosts[i] * result.categoryMarkupPercents[i] / 100.0;
        totals.cost += totals.categoryCosts[i];
        totals.categoryMarkup += totals.categoryMarkups[i];
    }

    totals.tax = totals.categoryCosts[size_t(PDFCostCategory::Material)] * result.materialTaxPercent / 100.0;
    const PDFReal subtotal = totals.cost + totals.categoryMarkup + totals.tax;
    totals.overheadProfit = subtotal * result.overheadProfitPercent / 100.0;
    totals.contingency = (subtotal + totals.overheadProfit) * result.contingencyPercent / 100.0;
    totals.bond = (subtotal + totals.overheadProfit + totals.contingency) * result.bondPercent / 100.0;
    totals.total = subtotal + totals.overheadProfit + totals.contingency + totals.bond;
}

QString PDFEstimateWorksheetHelper::getPartName(const PDFWorksheetResult& result, const QString& alternateId)
{
    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        if (alternate.alternate.id == alternateId)
        {
            return alternate.alternate.name;
        }
    }

    return PDFTranslationContext::tr("Base Bid");
}

const PDFDictionary* PDFEstimateWorksheetHelper::getCatalog(const PDFObjectStorage* storage)
{
    const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
    return trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
}

QJsonObject PDFWorksheetExtraLine::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["description"] = description;
    object["category"] = PDFEstimator::getCategoryKey(category);
    object["quantity"] = quantity;
    object["unit"] = unit;
    object["unitCost"] = unitCost;
    if (!phase.isEmpty())
    {
        object["phase"] = phase;
    }
    if (!space.isEmpty())
    {
        object["space"] = space;
    }
    if (!alternateId.isEmpty())
    {
        object["alternate"] = alternateId;
    }
    if (!note.isEmpty())
    {
        object["note"] = note;
    }
    if (placeholder)
    {
        object["placeholder"] = true;
    }
    return object;
}

PDFWorksheetExtraLine PDFWorksheetExtraLine::fromJson(const QJsonObject& object)
{
    PDFWorksheetExtraLine line;
    line.id = object["id"].toString();
    line.description = object["description"].toString();
    line.category = PDFEstimator::getCategoryFromKey(object["category"].toString());
    line.quantity = PDFEstimateWorksheetHelper::readNumber(object, "quantity", 0.0);
    line.unit = object["unit"].toString();
    line.unitCost = PDFEstimateWorksheetHelper::readNumber(object, "unitCost", 0.0);
    line.phase = object["phase"].toString();
    line.space = object["space"].toString();
    line.alternateId = object["alternate"].toString();
    line.note = object["note"].toString();
    line.placeholder = object["placeholder"].toBool();
    return line;
}

bool PDFWorksheetOverride::operator==(const PDFWorksheetOverride& other) const
{
    return key == other.key &&
           PDFEstimateWorksheetHelper::isSame(quantity, other.quantity) &&
           PDFEstimateWorksheetHelper::isSame(unitCost, other.unitCost) &&
           excluded == other.excluded &&
           phase == other.phase &&
           alternateId == other.alternateId &&
           note == other.note;
}

QJsonObject PDFWorksheetOverride::toJson() const
{
    QJsonObject object;
    object["key"] = key;
    PDFEstimateWorksheetHelper::writeOptional(object, "quantity", quantity);
    PDFEstimateWorksheetHelper::writeOptional(object, "unitCost", unitCost);
    if (excluded)
    {
        object["excluded"] = true;
    }
    if (!phase.isEmpty())
    {
        object["phase"] = phase;
    }
    if (!alternateId.isEmpty())
    {
        object["alternate"] = alternateId;
    }
    if (!note.isEmpty())
    {
        object["note"] = note;
    }
    return object;
}

PDFWorksheetOverride PDFWorksheetOverride::fromJson(const QJsonObject& object)
{
    PDFWorksheetOverride result;
    result.key = object["key"].toString();
    result.quantity = PDFEstimateWorksheetHelper::readOptional(object, "quantity");
    result.unitCost = PDFEstimateWorksheetHelper::readOptional(object, "unitCost");
    result.excluded = object["excluded"].toBool();
    result.phase = object["phase"].toString();
    result.alternateId = object["alternate"].toString();
    result.note = object["note"].toString();
    return result;
}

QJsonObject PDFWorksheetAlternate::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["deduct"] = deduct;
    object["accepted"] = accepted;
    if (option)
    {
        object["option"] = true;
    }
    return object;
}

PDFWorksheetAlternate PDFWorksheetAlternate::fromJson(const QJsonObject& object)
{
    PDFWorksheetAlternate alternate;
    alternate.id = object["id"].toString();
    alternate.name = object["name"].toString();
    alternate.deduct = object["deduct"].toBool();
    alternate.accepted = object["accepted"].toBool();
    alternate.option = object["option"].toBool();
    return alternate;
}

QJsonObject PDFWorksheetJob::toJson() const
{
    QJsonObject object;
    object["projectName"] = projectName;
    object["projectAddress"] = projectAddress;
    object["client"] = client;
    object["clientAddress"] = clientAddress;
    object["attention"] = attention;
    object["company"] = company;
    object["companyAddress"] = companyAddress;
    object["estimator"] = estimator;
    object["bidDate"] = bidDate;
    object["scope"] = scope;
    object["inclusions"] = inclusions;
    object["exclusions"] = exclusions;
    object["validityDays"] = validityDays;
    object["itemizedProposal"] = itemizedProposal;
    return object;
}

PDFWorksheetJob PDFWorksheetJob::fromJson(const QJsonObject& object)
{
    PDFWorksheetJob job;
    job.projectName = object["projectName"].toString();
    job.projectAddress = object["projectAddress"].toString();
    job.client = object["client"].toString();
    job.clientAddress = object["clientAddress"].toString();
    job.attention = object["attention"].toString();
    job.company = object["company"].toString();
    job.companyAddress = object["companyAddress"].toString();
    job.estimator = object["estimator"].toString();
    job.bidDate = object["bidDate"].toString();
    job.scope = object["scope"].toString();
    job.inclusions = object["inclusions"].toString();
    job.exclusions = object["exclusions"].toString();
    job.validityDays = qBound(0, object["validityDays"].toInt(30), 3650);
    job.itemizedProposal = object["itemizedProposal"].toBool();
    return job;
}

bool PDFEstimateWorksheet::operator==(const PDFEstimateWorksheet& other) const
{
    for (size_t i = 0; i < categoryMarkupPercents.size(); ++i)
    {
        if (categoryMarkupPercents[i] != other.categoryMarkupPercents[i])
        {
            return false;
        }
    }

    return extraLines == other.extraLines &&
           overrides == other.overrides &&
           alternates == other.alternates &&
           job == other.job &&
           PDFEstimateWorksheetHelper::isSame(materialTaxPercent, other.materialTaxPercent) &&
           PDFEstimateWorksheetHelper::isSame(overheadProfitPercent, other.overheadProfitPercent) &&
           contingencyPercent == other.contingencyPercent &&
           bondPercent == other.bondPercent;
}

bool PDFEstimateWorksheet::isEmpty() const
{
    return *this == PDFEstimateWorksheet();
}

const PDFWorksheetOverride* PDFEstimateWorksheet::findOverride(const QString& key) const
{
    auto it = std::find_if(overrides.cbegin(), overrides.cend(), [&key](const PDFWorksheetOverride& item) { return item.key == key; });
    return it != overrides.cend() ? &*it : nullptr;
}

PDFWorksheetOverride& PDFEstimateWorksheet::getOverride(const QString& key)
{
    auto it = std::find_if(overrides.begin(), overrides.end(), [&key](const PDFWorksheetOverride& item) { return item.key == key; });
    if (it != overrides.end())
    {
        return *it;
    }

    PDFWorksheetOverride newOverride;
    newOverride.key = key;
    overrides.push_back(std::move(newOverride));
    return overrides.back();
}

void PDFEstimateWorksheet::removeEmptyOverrides()
{
    overrides.erase(std::remove_if(overrides.begin(), overrides.end(), [](const PDFWorksheetOverride& item) { return item.isEmpty(); }), overrides.end());
}

void PDFEstimateWorksheet::removeOverrides(const QStringList& keys)
{
    overrides.erase(std::remove_if(overrides.begin(), overrides.end(), [&keys](const PDFWorksheetOverride& item) { return keys.contains(item.key); }), overrides.end());
}

PDFWorksheetExtraLine* PDFEstimateWorksheet::findExtraLine(const QString& id)
{
    auto it = std::find_if(extraLines.begin(), extraLines.end(), [&id](const PDFWorksheetExtraLine& line) { return line.id == id; });
    return it != extraLines.end() ? &*it : nullptr;
}

const PDFWorksheetAlternate* PDFEstimateWorksheet::findAlternate(const QString& id) const
{
    auto it = std::find_if(alternates.cbegin(), alternates.cend(), [&id](const PDFWorksheetAlternate& alternate) { return alternate.id == id; });
    return it != alternates.cend() ? &*it : nullptr;
}

void PDFEstimateWorksheet::removeAlternate(const QString& id)
{
    alternates.erase(std::remove_if(alternates.begin(), alternates.end(), [&id](const PDFWorksheetAlternate& alternate) { return alternate.id == id; }), alternates.end());
    for (PDFWorksheetExtraLine& line : extraLines)
    {
        if (line.alternateId == id)
        {
            line.alternateId.clear();
        }
    }
    for (PDFWorksheetOverride& item : overrides)
    {
        if (item.alternateId == id)
        {
            item.alternateId.clear();
        }
    }
    removeEmptyOverrides();
}

QString PDFEstimateWorksheet::getLineKey(const PDFEstimateLine& line, const QString& previousItemKey)
{
    if (line.itemId.startsWith(QLatin1String(PDFEstimator::LABOR_LINE_PREFIX)) && !previousItemKey.isEmpty())
    {
        return QString("%1|%2").arg(previousItemKey, line.itemId);
    }

    return QString("%1|%2|%3|%4").arg(line.space, line.takeoffLabel, line.assemblyId, line.priced ? line.itemId : QStringLiteral("-"));
}

PDFWorksheetResult PDFEstimateWorksheet::calculate(const PDFEstimate& estimate) const
{
    PDFWorksheetResult result;
    result.materialTaxPercent = std::isnan(materialTaxPercent) ? estimate.materialTaxPercent : materialTaxPercent;
    result.overheadProfitPercent = std::isnan(overheadProfitPercent) ? estimate.markupPercent : overheadProfitPercent;
    result.categoryMarkupPercents = categoryMarkupPercents;
    result.contingencyPercent = contingencyPercent;
    result.bondPercent = bondPercent;

    for (const PDFWorksheetAlternate& alternate : alternates)
    {
        PDFWorksheetResult::AlternateTotal alternateTotal;
        alternateTotal.alternate = alternate;
        result.alternates.push_back(std::move(alternateTotal));
    }

    auto getAlternateId = [this](const QString& id) { return findAlternate(id) ? id : QString(); };

    // Lines of the takeoff
    std::set<QString> usedKeys;
    QString previousItemKey;
    PDFReal previousItemRatio = 1.0;
    for (size_t i = 0; i < estimate.lines.size(); ++i)
    {
        const PDFEstimateLine& line = estimate.lines[i];
        const bool isLaborLine = line.itemId.startsWith(QLatin1String(PDFEstimator::LABOR_LINE_PREFIX));

        QString key = getLineKey(line, isLaborLine ? previousItemKey : QString());
        if (usedKeys.count(key))
        {
            // The same item twice in one assembly
            int index = 2;
            while (usedKeys.count(QString("%1#%2").arg(key).arg(index)))
            {
                ++index;
            }
            key = QString("%1#%2").arg(key).arg(index);
        }
        usedKeys.insert(key);

        PDFWorksheetRow row;
        row.key = key;
        row.estimateLineIndex = int(i);
        row.takeoffLabel = line.takeoffLabel;
        row.space = line.space;
        row.priced = line.priced;
        row.note = line.note;

        const PDFWorksheetOverride* lineOverride = findOverride(key);
        if (!line.priced)
        {
            row.description = line.takeoffLabel;
            row.quantity = line.takeoffQuantity;
            row.takeoffQuantity = line.takeoffQuantity;
            row.unit = line.takeoffUnit;
            row.excluded = lineOverride && lineOverride->excluded;
            if (lineOverride)
            {
                row.phase = lineOverride->phase;
                row.alternateId = getAlternateId(lineOverride->alternateId);
            }
            if (!row.excluded)
            {
                ++result.unpricedCount;
            }
            result.rows.push_back(std::move(row));
            previousItemKey.clear();
            continue;
        }

        row.description = line.itemName;
        row.category = line.category;
        row.takeoffQuantity = line.quantity;
        row.unit = line.unit;
        row.libraryUnitCost = line.unitCost;
        row.unitCost = line.unitCost;
        row.quantity = line.quantity;

        if (lineOverride && lineOverride->hasQuantity())
        {
            row.quantity = lineOverride->quantity;
            row.quantityOverridden = true;
        }
        else if (isLaborLine)
        {
            // Labor follows the changed quantity of its item
            row.quantity = line.quantity * previousItemRatio;
        }

        if (lineOverride && lineOverride->hasUnitCost())
        {
            row.unitCost = lineOverride->unitCost;
            row.unitCostOverridden = true;
        }
        row.placeholder = line.placeholder && !row.unitCostOverridden;

        const PDFReal ratio = qFuzzyIsNull(line.quantity) ? 1.0 : row.quantity / line.quantity;
        row.laborHours = line.laborHours * ratio;
        row.total = row.quantity * row.unitCost;

        if (lineOverride)
        {
            row.excluded = lineOverride->excluded;
            row.phase = lineOverride->phase;
            row.alternateId = getAlternateId(lineOverride->alternateId);
            if (!lineOverride->note.isEmpty())
            {
                row.note = lineOverride->note;
            }
        }

        if (!isLaborLine)
        {
            previousItemKey = key;
            previousItemRatio = ratio;
        }

        result.rows.push_back(std::move(row));
    }

    for (const PDFWorksheetOverride& item : overrides)
    {
        if (!usedKeys.count(item.key))
        {
            result.staleOverrides << item.key;
        }
    }

    // Lines, which are not on the plan
    for (const PDFWorksheetExtraLine& line : extraLines)
    {
        PDFWorksheetRow row;
        row.extraLineId = line.id;
        row.description = line.description;
        row.space = line.space;
        row.category = line.category;
        row.quantity = line.quantity;
        row.takeoffQuantity = line.quantity;
        row.unit = line.unit;
        row.unitCost = line.unitCost;
        row.libraryUnitCost = line.unitCost;
        row.total = line.quantity * line.unitCost;
        row.laborHours = (line.category == PDFCostCategory::Labor && PDFEstimateWorksheetHelper::isHourUnit(line.unit)) ? line.quantity : 0.0;
        row.phase = line.phase;
        row.alternateId = getAlternateId(line.alternateId);
        row.note = line.note;
        row.placeholder = line.placeholder;
        result.rows.push_back(std::move(row));
    }

    // Totals of the base bid and of the alternates
    for (const PDFWorksheetRow& row : result.rows)
    {
        if (!row.isInBid())
        {
            continue;
        }

        if (row.placeholder && !result.placeholderItems.contains(row.description))
        {
            result.placeholderItems << row.description;
        }

        if (row.alternateId.isEmpty())
        {
            PDFEstimateWorksheetHelper::addRow(result.base, row);
        }
        else
        {
            for (PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
            {
                if (alternate.alternate.id == row.alternateId)
                {
                    PDFEstimateWorksheetHelper::addRow(alternate.totals, row);
                    break;
                }
            }
        }
    }

    PDFEstimateWorksheetHelper::finish(result.base, result);
    result.total = result.base.total;
    for (PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        PDFEstimateWorksheetHelper::finish(alternate.totals, result);
        alternate.amount = alternate.alternate.deduct ? -alternate.totals.total : alternate.totals.total;
        if (alternate.alternate.isInTotal())
        {
            result.acceptedAlternates += alternate.amount;
        }
    }
    result.total += result.acceptedAlternates;

    return result;
}

QByteArray PDFEstimateWorksheet::toJson() const
{
    QJsonObject object;
    object["version"] = 1;

    QJsonArray extraLinesArray;
    for (const PDFWorksheetExtraLine& line : extraLines)
    {
        extraLinesArray.append(line.toJson());
    }
    object["extraLines"] = extraLinesArray;

    QJsonArray overridesArray;
    for (const PDFWorksheetOverride& item : overrides)
    {
        if (!item.isEmpty())
        {
            overridesArray.append(item.toJson());
        }
    }
    object["overrides"] = overridesArray;

    QJsonArray alternatesArray;
    for (const PDFWorksheetAlternate& alternate : alternates)
    {
        alternatesArray.append(alternate.toJson());
    }
    object["alternates"] = alternatesArray;
    object["job"] = job.toJson();

    PDFEstimateWorksheetHelper::writeOptional(object, "materialTaxPercent", materialTaxPercent);
    PDFEstimateWorksheetHelper::writeOptional(object, "overheadProfitPercent", overheadProfitPercent);
    QJsonObject categoryMarkups;
    for (size_t i = 0; i < categoryMarkupPercents.size(); ++i)
    {
        if (!qFuzzyIsNull(categoryMarkupPercents[i]))
        {
            categoryMarkups[PDFEstimator::getCategoryKey(PDFCostCategory(i))] = categoryMarkupPercents[i];
        }
    }
    object["categoryMarkups"] = categoryMarkups;
    object["contingencyPercent"] = contingencyPercent;
    object["bondPercent"] = bondPercent;

    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

PDFEstimateWorksheet PDFEstimateWorksheet::fromJson(const QByteArray& data, bool* ok)
{
    PDFEstimateWorksheet worksheet;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (ok)
    {
        *ok = error.error == QJsonParseError::NoError && document.isObject();
    }
    if (!document.isObject())
    {
        return worksheet;
    }

    const QJsonObject object = document.object();

    std::set<QString> ids;
    for (const QJsonValue& value : object["extraLines"].toArray())
    {
        PDFWorksheetExtraLine line = PDFWorksheetExtraLine::fromJson(value.toObject());
        if (line.id.isEmpty() || ids.count(line.id))
        {
            line.id = PDFEstimateLibrary::createId();
        }
        ids.insert(line.id);
        worksheet.extraLines.push_back(std::move(line));
    }

    std::set<QString> keys;
    for (const QJsonValue& value : object["overrides"].toArray())
    {
        PDFWorksheetOverride item = PDFWorksheetOverride::fromJson(value.toObject());
        if (item.key.isEmpty() || item.isEmpty() || !keys.insert(item.key).second)
        {
            continue;
        }
        worksheet.overrides.push_back(std::move(item));
    }

    std::set<QString> alternateIds;
    for (const QJsonValue& value : object["alternates"].toArray())
    {
        PDFWorksheetAlternate alternate = PDFWorksheetAlternate::fromJson(value.toObject());
        if (alternate.id.isEmpty() || !alternateIds.insert(alternate.id).second)
        {
            continue;
        }
        worksheet.alternates.push_back(std::move(alternate));
    }

    worksheet.job = PDFWorksheetJob::fromJson(object["job"].toObject());
    worksheet.materialTaxPercent = PDFEstimateWorksheetHelper::readOptional(object, "materialTaxPercent");
    worksheet.overheadProfitPercent = PDFEstimateWorksheetHelper::readOptional(object, "overheadProfitPercent");
    const QJsonObject categoryMarkups = object["categoryMarkups"].toObject();
    for (size_t i = 0; i < worksheet.categoryMarkupPercents.size(); ++i)
    {
        worksheet.categoryMarkupPercents[i] = PDFEstimateWorksheetHelper::readNumber(categoryMarkups, PDFEstimator::getCategoryKey(PDFCostCategory(i)).toLatin1().constData(), 0.0);
    }
    worksheet.contingencyPercent = PDFEstimateWorksheetHelper::readNumber(object, "contingencyPercent", 0.0);
    worksheet.bondPercent = PDFEstimateWorksheetHelper::readNumber(object, "bondPercent", 0.0);
    return worksheet;
}

PDFEstimateWorksheet PDFEstimateWorksheet::load(const PDFDocument* document)
{
    if (!document)
    {
        return PDFEstimateWorksheet();
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFDictionary* catalog = PDFEstimateWorksheetHelper::getCatalog(storage);
    const PDFObject& object = catalog ? storage->getObject(catalog->get(WORKSHEET_KEY)) : storage->getObject(PDFObject());
    if (!object.isStream())
    {
        return PDFEstimateWorksheet();
    }

    try
    {
        return fromJson(document->getDecodedStream(object.getStream()));
    }
    catch (const PDFException&)
    {
        return PDFEstimateWorksheet();
    }
}

void PDFEstimateWorksheet::store(PDFDocumentBuilder* builder, const PDFEstimateWorksheet& worksheet)
{
    const PDFObjectReference catalogReference = builder->getCatalogReference();
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(storage->getObject(catalogReference));
    if (!catalogDictionary)
    {
        return;
    }

    const PDFObject& oldEntry = catalogDictionary->get(WORKSHEET_KEY);
    PDFDictionaryBuilder catalogBuilder(*catalogDictionary);
    if (worksheet.isEmpty())
    {
        if (oldEntry.isReference())
        {
            builder->setObject(oldEntry.getReference(), PDFObject());
        }
        catalogBuilder.removeEntry(WORKSHEET_KEY);
    }
    else
    {
        QByteArray data = worksheet.toJson();
        PDFDictionaryBuilder streamDictionary;
        streamDictionary.setEntry(PDFInplaceOrMemoryString("Length"), PDFObject::createInteger(data.size()));
        PDFObject stream = PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(data)));

        PDFObjectReference reference;
        if (oldEntry.isReference() && storage->getObject(oldEntry).isStream())
        {
            reference = oldEntry.getReference();
            builder->setObject(reference, std::move(stream));
        }
        else
        {
            reference = builder->addObject(std::move(stream));
        }
        catalogBuilder.setEntry(PDFInplaceOrMemoryString(WORKSHEET_KEY), PDFObject::createReference(reference));
    }

    builder->setObject(catalogReference, PDFObject::createDictionary(std::move(catalogBuilder)));
}

QString PDFEstimateWorksheet::getGroupingName(PDFWorksheetGrouping grouping)
{
    switch (grouping)
    {
        case PDFWorksheetGrouping::Item:
            return PDFTranslationContext::tr("Takeoff Item");
        case PDFWorksheetGrouping::Space:
            return PDFTranslationContext::tr("Space");
        case PDFWorksheetGrouping::Phase:
            return PDFTranslationContext::tr("Phase");
        case PDFWorksheetGrouping::Category:
            return PDFTranslationContext::tr("Category");
        case PDFWorksheetGrouping::Alternate:
            return PDFTranslationContext::tr("Alternate");
        default:
            break;
    }

    return QString();
}

QString PDFEstimateWorksheet::getGroupName(const PDFWorksheetResult& result, const PDFWorksheetRow& row, PDFWorksheetGrouping grouping)
{
    switch (grouping)
    {
        case PDFWorksheetGrouping::Item:
            return row.isExtraLine() ? PDFTranslationContext::tr("Additional Lines") : row.takeoffLabel;
        case PDFWorksheetGrouping::Space:
            return row.space.isEmpty() ? PDFTranslationContext::tr("(No space)") : PDFSpaces::getDisplayName(row.space);
        case PDFWorksheetGrouping::Phase:
            return row.phase.isEmpty() ? PDFTranslationContext::tr("(No phase)") : row.phase;
        case PDFWorksheetGrouping::Category:
            return row.priced ? PDFEstimator::getCategoryName(row.category) : PDFTranslationContext::tr("Not Priced");
        case PDFWorksheetGrouping::Alternate:
            return PDFEstimateWorksheetHelper::getPartName(result, row.alternateId);
        default:
            break;
    }

    return QString();
}

std::vector<QStringList> PDFEstimateWorksheet::createTable(const PDFWorksheetResult& result)
{
    std::vector<QStringList> table;
    table.push_back(QStringList() << PDFTranslationContext::tr("Description")
                                  << PDFTranslationContext::tr("Takeoff Item")
                                  << PDFTranslationContext::tr("Category")
                                  << PDFTranslationContext::tr("Quantity")
                                  << PDFTranslationContext::tr("Unit")
                                  << PDFTranslationContext::tr("Unit Cost")
                                  << PDFTranslationContext::tr("Total")
                                  << PDFTranslationContext::tr("Phase")
                                  << PDFTranslationContext::tr("Space")
                                  << PDFTranslationContext::tr("Bid Part")
                                  << PDFTranslationContext::tr("Note"));

    for (const PDFWorksheetRow& row : result.rows)
    {
        QString note = row.note;
        if (row.excluded)
        {
            note = note.isEmpty() ? PDFTranslationContext::tr("Excluded") : PDFTranslationContext::tr("Excluded - %1").arg(note);
        }

        table.push_back(QStringList() << row.description
                                      << (row.isExtraLine() ? QString() : row.takeoffLabel)
                                      << (row.priced ? PDFEstimator::getCategoryName(row.category) : PDFTranslationContext::tr("Not Priced"))
                                      << PDFMarkupsList::formatValue(row.quantity)
                                      << row.unit
                                      << (row.priced ? PDFEstimator::formatCurrency(row.unitCost) : QString())
                                      << (row.isInBid() ? PDFEstimator::formatCurrency(row.total) : QString())
                                      << row.phase
                                      << (row.space.isEmpty() ? QString() : PDFSpaces::getDisplayName(row.space))
                                      << PDFEstimateWorksheetHelper::getPartName(result, row.alternateId)
                                      << note);
    }

    return table;
}

std::vector<QStringList> PDFEstimateWorksheet::createSummaryTable(const PDFWorksheetResult& result)
{
    std::vector<QStringList> table;
    auto add = [&table](const QString& label, PDFReal value)
    {
        table.push_back(QStringList() << label << PDFEstimator::formatCurrency(value));
    };
    auto addTotal = [&table](const QString& label, PDFReal value)
    {
        table.push_back(QStringList() << label << PDFEstimator::formatCurrency(value) << QStringLiteral("total"));
    };

    const PDFWorksheetTotals& base = result.base;
    for (size_t i = 0; i < base.categoryCosts.size(); ++i)
    {
        if (!qFuzzyIsNull(base.categoryCosts[i]))
        {
            add(PDFEstimator::getCategoryName(PDFCostCategory(i)), base.categoryCosts[i]);
        }
    }
    add(PDFTranslationContext::tr("Cost"), base.cost);
    for (size_t i = 0; i < base.categoryMarkups.size(); ++i)
    {
        if (!qFuzzyIsNull(base.categoryMarkups[i]))
        {
            add(PDFTranslationContext::tr("Markup on %1 (%2 %)").arg(PDFEstimator::getCategoryName(PDFCostCategory(i)), PDFMarkupsList::formatValue(result.categoryMarkupPercents[i])), base.categoryMarkups[i]);
        }
    }
    add(PDFTranslationContext::tr("Sales Tax on Material (%1 %)").arg(PDFMarkupsList::formatValue(result.materialTaxPercent)), base.tax);
    add(PDFTranslationContext::tr("Overhead & Profit (%1 %)").arg(PDFMarkupsList::formatValue(result.overheadProfitPercent)), base.overheadProfit);
    if (!qFuzzyIsNull(result.contingencyPercent))
    {
        add(PDFTranslationContext::tr("Contingency (%1 %)").arg(PDFMarkupsList::formatValue(result.contingencyPercent)), base.contingency);
    }
    if (!qFuzzyIsNull(result.bondPercent))
    {
        add(PDFTranslationContext::tr("Bond (%1 %)").arg(PDFMarkupsList::formatValue(result.bondPercent)), base.bond);
    }
    addTotal(PDFTranslationContext::tr("Base Bid"), base.total);

    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        QString label = alternate.alternate.deduct ? PDFTranslationContext::tr("Deduct Alternate: %1").arg(alternate.alternate.name)
                                                   : PDFTranslationContext::tr("Add Alternate: %1").arg(alternate.alternate.name);
        if (alternate.alternate.option)
        {
            label = alternate.alternate.deduct ? PDFTranslationContext::tr("Deduct Option: %1 (not in the total)").arg(alternate.alternate.name)
                                               : PDFTranslationContext::tr("Option: %1 (not in the total)").arg(alternate.alternate.name);
        }
        else if (alternate.alternate.accepted)
        {
            label = PDFTranslationContext::tr("%1 (accepted)").arg(label);
        }
        add(label, alternate.amount);
    }

    if (!result.alternates.empty())
    {
        addTotal(PDFTranslationContext::tr("Total with Accepted Alternates"), result.total);
    }

    if (base.laborHours > 0.0)
    {
        table.push_back(QStringList() << PDFTranslationContext::tr("Labor Hours (base bid)") << PDFMarkupsList::formatValue(base.laborHours));
    }

    return table;
}

QByteArray PDFEstimateWorksheet::createXlsx(const PDFWorksheetResult& result, const PDFWorksheetJob& job, bool compress)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    PDFXlsxWorkbook workbook;

    // Sheet of the lines in the bid: G = D * F, the summary sums G by C (category) and J (part of the bid)
    std::vector<Row> rows;
    Row header;
    const std::vector<QStringList> table = createTable(result);
    for (const QString& text : table.front())
    {
        header.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
    }
    rows.push_back(header);

    for (const PDFWorksheetRow& row : result.rows)
    {
        if (!row.isInBid())
        {
            continue;
        }

        const QString rowName = QString::number(rows.size() + 1);
        rows.push_back({ Cell::createText(row.description),
                         Cell::createText(row.isExtraLine() ? QString() : row.takeoffLabel),
                         Cell::createText(PDFEstimator::getCategoryName(row.category)),
                         Cell::createNumber(row.quantity, PDFXlsxWorkbook::StyleNumber),
                         Cell::createText(row.unit),
                         Cell::createNumber(row.unitCost, PDFXlsxWorkbook::StyleCurrency),
                         Cell::createFormula(QString("D%1*F%1").arg(rowName), row.total, PDFXlsxWorkbook::StyleCurrency),
                         Cell::createText(row.phase),
                         Cell::createText(row.space.isEmpty() ? QString() : PDFSpaces::getDisplayName(row.space)),
                         Cell::createText(PDFEstimateWorksheetHelper::getPartName(result, row.alternateId)),
                         Cell::createText(row.note) });
    }
    const int lastLineRow = qMax(2, int(rows.size()));
    const QString linesSheet = workbook.addSheet(PDFTranslationContext::tr("Worksheet"), std::move(rows), { 36, 18, 13, 12, 8, 14, 14, 14, 14, 20, 30 }, 1);

    auto getRange = [&linesSheet, lastLineRow](const QString& column)
    {
        return QString("%1!$%2$2:$%2$%3").arg(PDFXlsxWorkbook::quoteSheetName(linesSheet), column).arg(lastLineRow);
    };

    // Sheet of the bid summary: rates first, then a block of each part of the bid
    std::vector<Row> summary;
    const QString title = job.projectName.isEmpty() ? PDFTranslationContext::tr("Bid Summary") : PDFTranslationContext::tr("Bid Summary - %1").arg(job.projectName);
    summary.push_back({ Cell::createText(title, PDFXlsxWorkbook::StyleTitle) });
    if (!job.client.isEmpty())
    {
        summary.push_back({ Cell::createText(PDFTranslationContext::tr("Client")), Cell::createText(job.client) });
    }
    if (!job.bidDate.isEmpty())
    {
        summary.push_back({ Cell::createText(PDFTranslationContext::tr("Bid Date")), Cell::createText(job.bidDate) });
    }
    summary.push_back({ });
    summary.push_back({ Cell::createText(PDFTranslationContext::tr("Rates"), PDFXlsxWorkbook::StyleBold) });

    auto addRate = [&summary](const QString& label, PDFReal percent)
    {
        summary.push_back({ Cell::createText(label), Cell::createNumber(percent / 100.0, PDFXlsxWorkbook::StylePercent) });
        return QString("$B$%1").arg(summary.size());
    };

    std::array<QString, size_t(PDFCostCategory::LastCategory)> categoryRates;
    for (size_t i = 0; i < categoryRates.size(); ++i)
    {
        categoryRates[i] = addRate(PDFTranslationContext::tr("Markup on %1").arg(PDFEstimator::getCategoryName(PDFCostCategory(i))), result.categoryMarkupPercents[i]);
    }
    const QString taxRate = addRate(PDFTranslationContext::tr("Sales Tax on Material"), result.materialTaxPercent);
    const QString overheadRate = addRate(PDFTranslationContext::tr("Overhead & Profit"), result.overheadProfitPercent);
    const QString contingencyRate = addRate(PDFTranslationContext::tr("Contingency"), result.contingencyPercent);
    const QString bondRate = addRate(PDFTranslationContext::tr("Bond"), result.bondPercent);

    auto addPart = [&](const QString& partName, const PDFWorksheetTotals& totals, PDFReal sign) -> int
    {
        summary.push_back({ });
        summary.push_back({ Cell::createText(partName, PDFXlsxWorkbook::StyleBold),
                            Cell::createText(PDFTranslationContext::tr("Cost"), PDFXlsxWorkbook::StyleBold),
                            Cell::createText(PDFTranslationContext::tr("Markup"), PDFXlsxWorkbook::StyleBold) });

        const int firstCategoryRow = int(summary.size()) + 1;
        int materialRow = firstCategoryRow;
        for (size_t i = 0; i < totals.categoryCosts.size(); ++i)
        {
            const QString categoryName = PDFEstimator::getCategoryName(PDFCostCategory(i));
            const QString rowName = QString::number(summary.size() + 1);
            if (PDFCostCategory(i) == PDFCostCategory::Material)
            {
                materialRow = int(summary.size()) + 1;
            }
            summary.push_back({ Cell::createText(categoryName),
                                Cell::createFormula(QString("SUMIFS(%1,%2,%3,%4,%5)").arg(getRange("G"), getRange("C"), PDFXlsxWorkbook::getExactCriterion(categoryName),
                                                                                          getRange("J"), PDFXlsxWorkbook::getExactCriterion(partName)),
                                                    totals.categoryCosts[i], PDFXlsxWorkbook::StyleCurrency),
                                Cell::createFormula(QString("B%1*%2").arg(rowName, categoryRates[i]), totals.categoryMarkups[i], PDFXlsxWorkbook::StyleCurrency) });
        }
        const int lastCategoryRow = int(summary.size());

        auto addValue = [&summary](const QString& label, const QString& formula, PDFReal value, bool bold)
        {
            summary.push_back({ Cell::createText(label, bold ? PDFXlsxWorkbook::StyleBold : PDFXlsxWorkbook::StyleDefault),
                                Cell(),
                                Cell::createFormula(formula, value, bold ? PDFXlsxWorkbook::StyleBoldCurrency : PDFXlsxWorkbook::StyleCurrency) });
            return int(summary.size());
        };

        const PDFReal subtotal = totals.cost + totals.categoryMarkup + totals.tax;
        const int costRow = addValue(PDFTranslationContext::tr("Cost with Markups"), QString("SUM(B%1:C%2)").arg(firstCategoryRow).arg(lastCategoryRow), totals.cost + totals.categoryMarkup, false);
        const int taxRow = addValue(PDFTranslationContext::tr("Sales Tax on Material"), QString("B%1*%2").arg(materialRow).arg(taxRate), totals.tax, false);
        const int subtotalRow = addValue(PDFTranslationContext::tr("Subtotal"), QString("C%1+C%2").arg(costRow).arg(taxRow), subtotal, true);
        const int overheadRow = addValue(PDFTranslationContext::tr("Overhead & Profit"), QString("C%1*%2").arg(subtotalRow).arg(overheadRate), totals.overheadProfit, false);
        const int contingencyRow = addValue(PDFTranslationContext::tr("Contingency"), QString("(C%1+C%2)*%3").arg(subtotalRow).arg(overheadRow).arg(contingencyRate), totals.contingency, false);
        const int bondRow = addValue(PDFTranslationContext::tr("Bond"), QString("(C%1+C%2+C%3)*%4").arg(subtotalRow).arg(overheadRow).arg(contingencyRow).arg(bondRate), totals.bond, false);
        return addValue(PDFTranslationContext::tr("Total of %1").arg(partName),
                        QString("%1(C%2+C%3+C%4+C%5)").arg(sign < 0.0 ? QStringLiteral("-") : QString()).arg(subtotalRow).arg(overheadRow).arg(contingencyRow).arg(bondRow),
                        sign * totals.total, true);
    };

    const int baseRow = addPart(PDFTranslationContext::tr("Base Bid"), result.base, 1.0);
    QString totalFormula = QString("C%1").arg(baseRow);
    for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
    {
        const int alternateRow = addPart(alternate.alternate.name, alternate.totals, alternate.alternate.deduct ? -1.0 : 1.0);
        if (alternate.alternate.isInTotal())
        {
            totalFormula += QString("+C%1").arg(alternateRow);
        }
    }

    summary.push_back({ });
    summary.push_back({ Cell::createText(PDFTranslationContext::tr("Bid Total (base bid and accepted alternates)"), PDFXlsxWorkbook::StyleBold),
                        Cell(),
                        Cell::createFormula(totalFormula, result.total, PDFXlsxWorkbook::StyleBoldCurrency) });

    workbook.addSheet(PDFTranslationContext::tr("Bid Summary"), std::move(summary), { 40, 16, 16 });
    return workbook.create(compress);
}

QString PDFWorksheetResult::getPlaceholderError() const
{
    if (!hasPlaceholders())
    {
        return QString();
    }

    constexpr int MAX_LISTED = 8;
    QStringList listed = placeholderItems.mid(0, MAX_LISTED);
    if (placeholderItems.size() > MAX_LISTED)
    {
        listed << PDFTranslationContext::tr("and %1 more").arg(placeholderItems.size() - MAX_LISTED);
    }
    return PDFTranslationContext::tr("The quote uses %n placeholder price(s): %1. Enter the real prices in the price library or in the worksheet first.", nullptr, int(placeholderItems.size())).arg(listed.join(QStringLiteral(", ")));
}

QString PDFEstimateWorksheet::createProposalHtml(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const QDate& date, bool draft)
{
    auto escape = [](const QString& text) { return text.toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")); };
    auto addList = [&escape](QString& html, const QString& title, const QString& text)
    {
        QStringList items;
        for (const QString& line : text.split(QLatin1Char('\n')))
        {
            if (!line.trimmed().isEmpty())
            {
                items << QString("<li>%1</li>").arg(escape(line.trimmed()));
            }
        }
        if (!items.isEmpty())
        {
            html += QString("<h3>%1</h3><ul>%2</ul>").arg(escape(title), items.join(QString()));
        }
    };

    QString html;
    html += QLatin1String("<html><body style=\"font-family: sans-serif; font-size: 10pt;\">");
    if (draft)
    {
        html += QString("<p style=\"font-size: 14pt; font-weight: bold; color: #c00000;\">%1</p>").arg(escape(PDFTranslationContext::tr("DRAFT - not for sending")));
        if (result.hasPlaceholders())
        {
            html += QString("<p style=\"color: #c00000;\">%1</p>").arg(escape(result.getPlaceholderError()));
        }
    }
    if (!job.company.isEmpty())
    {
        html += QString("<p style=\"font-size: 16pt; font-weight: bold;\">%1</p>").arg(escape(job.company));
    }
    if (!job.companyAddress.isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(job.companyAddress));
    }
    html += QString("<p>%1</p>").arg(escape(QLocale().toString(date, QLocale::LongFormat)));

    if (!job.client.isEmpty() || !job.clientAddress.isEmpty())
    {
        html += QString("<p>%1<br>%2</p>").arg(escape(job.client), escape(job.clientAddress));
    }
    if (!job.attention.isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("Attn: %1").arg(job.attention)));
    }

    QString subject = PDFTranslationContext::tr("Proposal");
    if (!job.projectName.isEmpty())
    {
        subject = PDFTranslationContext::tr("Proposal - %1").arg(job.projectName);
    }
    html += QString("<h2>%1</h2>").arg(escape(subject));
    if (!job.projectAddress.isEmpty())
    {
        html += QString("<p>%1</p>").arg(escape(job.projectAddress));
    }

    html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("We propose to furnish the labor and material for the work described below for the following amounts.")));
    if (!job.scope.trimmed().isEmpty())
    {
        html += QString("<h3>%1</h3><p>%2</p>").arg(escape(PDFTranslationContext::tr("Scope of Work")), escape(job.scope.trimmed()));
    }

    html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" style=\"border-collapse: collapse;\" width=\"100%\">");
    auto addAmountRow = [&html, &escape](const QString& label, PDFReal value, bool bold)
    {
        const QString style = bold ? QStringLiteral(" style=\"font-weight: bold;\"") : QString();
        html += QString("<tr><td%1>%2</td><td align=\"right\"%1>%3</td></tr>").arg(style, escape(label), escape(PDFEstimator::formatCurrency(value)));
    };

    if (job.itemizedProposal)
    {
        const PDFWorksheetTotals& base = result.base;
        for (size_t i = 0; i < base.categoryCosts.size(); ++i)
        {
            const PDFReal value = base.categoryCosts[i] + base.categoryMarkups[i];
            if (!qFuzzyIsNull(value))
            {
                addAmountRow(PDFEstimator::getCategoryName(PDFCostCategory(i)), value, false);
            }
        }
        if (!qFuzzyIsNull(base.tax))
        {
            addAmountRow(PDFTranslationContext::tr("Sales Tax"), base.tax, false);
        }
        if (!qFuzzyIsNull(base.overheadProfit))
        {
            addAmountRow(PDFTranslationContext::tr("Overhead & Profit"), base.overheadProfit, false);
        }
        if (!qFuzzyIsNull(base.contingency))
        {
            addAmountRow(PDFTranslationContext::tr("Contingency"), base.contingency, false);
        }
        if (!qFuzzyIsNull(base.bond))
        {
            addAmountRow(PDFTranslationContext::tr("Bond"), base.bond, false);
        }
    }
    addAmountRow(PDFTranslationContext::tr("Base Bid"), result.base.total, true);
    html += QLatin1String("</table>");

    const bool hasAlternates = std::any_of(result.alternates.cbegin(), result.alternates.cend(), [](const PDFWorksheetResult::AlternateTotal& alternate) { return !alternate.alternate.option; });
    const bool hasOptions = std::any_of(result.alternates.cbegin(), result.alternates.cend(), [](const PDFWorksheetResult::AlternateTotal& alternate) { return alternate.alternate.option; });
    if (hasAlternates)
    {
        html += QString("<h3>%1</h3>").arg(escape(PDFTranslationContext::tr("Alternates")));
        html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">");
        int number = 1;
        for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
        {
            if (alternate.alternate.option)
            {
                continue;
            }
            const QString label = alternate.alternate.deduct ? PDFTranslationContext::tr("Alternate %1 - %2 (deduct)").arg(number).arg(alternate.alternate.name)
                                                             : PDFTranslationContext::tr("Alternate %1 - %2 (add)").arg(number).arg(alternate.alternate.name);
            addAmountRow(label, alternate.amount, false);
            ++number;
        }
        html += QLatin1String("</table>");
    }
    if (hasOptions)
    {
        html += QString("<h3>%1</h3>").arg(escape(PDFTranslationContext::tr("Options")));
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("Options are priced separately and are not included in the base bid.")));
        html += QLatin1String("<table cellspacing=\"0\" cellpadding=\"4\" width=\"100%\">");
        int number = 1;
        for (const PDFWorksheetResult::AlternateTotal& alternate : result.alternates)
        {
            if (!alternate.alternate.option)
            {
                continue;
            }
            const QString label = alternate.alternate.deduct ? PDFTranslationContext::tr("Option %1 - %2 (deduct)").arg(number).arg(alternate.alternate.name)
                                                             : PDFTranslationContext::tr("Option %1 - %2 (add)").arg(number).arg(alternate.alternate.name);
            addAmountRow(label, alternate.amount, false);
            ++number;
        }
        html += QLatin1String("</table>");
    }

    addList(html, PDFTranslationContext::tr("Inclusions"), job.inclusions);
    addList(html, PDFTranslationContext::tr("Exclusions"), job.exclusions);

    if (job.validityDays > 0)
    {
        html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("This proposal is valid for %1 days from the date above.").arg(job.validityDays)));
    }

    html += QString("<p>%1</p>").arg(escape(PDFTranslationContext::tr("Respectfully submitted,")));
    html += QString("<p><br><br>______________________________<br>%1</p>").arg(escape(job.estimator.isEmpty() ? job.company : job.estimator));
    html += QString("<p><br>%1<br><br>______________________________&nbsp;&nbsp;&nbsp;%2 ______________</p>")
                .arg(escape(PDFTranslationContext::tr("Accepted by:")), escape(PDFTranslationContext::tr("Date:")));
    html += QLatin1String("</body></html>");
    return html;
}

bool PDFEstimateWorksheet::writeProposal(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job, const QDate& date, QString* errorMessage, bool draft)
{
    if (!draft && result.hasPlaceholders())
    {
        if (errorMessage)
        {
            *errorMessage = result.getPlaceholderError();
        }
        return false;
    }

    QFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    {
        QPdfWriter writer(&file);
        writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Portrait, QMarginsF(54, 54, 54, 54), QPageLayout::Point));
        writer.setResolution(300);
        writer.setTitle(job.projectName.isEmpty() ? PDFTranslationContext::tr("Proposal") : PDFTranslationContext::tr("Proposal - %1").arg(job.projectName));
        writer.setCreator(QStringLiteral("PDF4QT"));

        QTextDocument document;
        document.setHtml(createProposalHtml(result, job, date, draft));
        document.print(&writer);
    }

    file.close();
    if (file.error() != QFile::NoError)
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    return true;
}

bool PDFEstimateWorksheet::writeXlsx(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job, QString* errorMessage)
{
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(createXlsx(result, job)) < 0 || !file.commit())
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
