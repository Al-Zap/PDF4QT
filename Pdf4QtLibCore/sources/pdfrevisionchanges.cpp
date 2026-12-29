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


#include "pdfrevisionchanges.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfencoding.h"
#include "pdfestimate.h"
#include "pdfjsonhelper.h"
#include "pdfmarkupcolumns.h"
#include "pdfmarkupslist.h"
#include "pdfrenderer.h"
#include "pdfsheetreplace.h"
#include "pdfexecutionpolicy.h"
#include "pdfoperationcontrol.h"
#include "pdfprogress.h"
#include "pdfstreamfilters.h"
#include "pdfutils.h"

#include <QFile>
#include <QLocale>
#include <QPainter>
#include <QPdfWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFontMetricsF>
#include <QUuid>

#include <algorithm>
#include <numeric>
#include <map>
#include <set>

#include "pdfdbgheap.h"

namespace pdf
{

class PDFRevisionChangesHelper
{
public:
    PDFRevisionChangesHelper() = delete;

    static constexpr PDFReal EPSILON = 0.005;

    /// Renames the sheets of the quantities of the previous document to the names of the
    /// paired sheets of the current document, so the sheets are compared under the names
    /// of the current sheets (the sheets of a drawing of another revision can be named
    /// by the file name of the drawing, see \ref PDFSheetReplace::createPairs)
    static void renameSheets(PDFTakeoffBaseline& baseline, const PDFDocument* previousDocument, const PDFDocument* document, const PDFSheetReplacePairs& pairs)
    {
        const QStringList previousSheetNames = PDFMarkupsList::getSheetNames(previousDocument);
        const QStringList sheetNames = PDFMarkupsList::getSheetNames(document);

        std::map<QString, QString> currentSheetNames;
        for (const PDFSheetReplacePair& pair : pairs)
        {
            const QString previousSheetName = previousSheetNames.value(pair.pageIndex);
            if (previousSheetNames.count(previousSheetName) == 1)
            {
                currentSheetNames[previousSheetName] = sheetNames.value(pair.revisionPageIndex);
            }
        }

        for (PDFRevisionQuantity& quantity : baseline.quantities)
        {
            auto it = currentSheetNames.find(quantity.sheet);
            if (it != currentSheetNames.cend())
            {
                quantity.sheet = it->second;
            }
        }
    }

    static QJsonArray referenceToJson(PDFObjectReference reference)
    {
        return QJsonArray({ QJsonValue(qint64(reference.objectNumber)), QJsonValue(qint64(reference.generation)) });
    }

    static PDFObjectReference referenceFromJson(const QJsonValue& value)
    {
        const QJsonArray array = value.toArray();
        if (array.size() != 2)
        {
            return PDFObjectReference();
        }
        return PDFObjectReference(array[0].toInteger(), array[1].toInteger());
    }

    static QString getKindKey(PDFMarkupKind kind)
    {
        switch (kind)
        {
            case PDFMarkupKind::Length:
                return QStringLiteral("length");
            case PDFMarkupKind::Area:
                return QStringLiteral("area");
            default:
                return QStringLiteral("count");
        }
    }

    static PDFMarkupKind getKindFromKey(const QString& key)
    {
        if (key == QLatin1String("length"))
        {
            return PDFMarkupKind::Length;
        }
        if (key == QLatin1String("area"))
        {
            return PDFMarkupKind::Area;
        }
        return PDFMarkupKind::Count;
    }

    static bool isTakeoffKind(PDFMarkupKind kind)
    {
        return kind == PDFMarkupKind::Count || kind == PDFMarkupKind::Length || kind == PDFMarkupKind::Area;
    }

    static int getKindOrder(PDFMarkupKind kind)
    {
        switch (kind)
        {
            case PDFMarkupKind::Count:
                return 0;
            case PDFMarkupKind::Length:
                return 1;
            default:
                return 2;
        }
    }

    /// Returns the dictionary of the catalog
    static const PDFDictionary* getCatalogDictionary(const PDFObjectStorage* storage)
    {
        const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
        return trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
    }

    /// Returns the references of the streams of the baselines
    static std::vector<PDFObjectReference> getBaselineReferences(const PDFObjectStorage* storage)
    {
        std::vector<PDFObjectReference> references;
        const PDFDictionary* catalogDictionary = getCatalogDictionary(storage);
        const PDFObject& baselinesObject = catalogDictionary ? storage->getObject(catalogDictionary->get(PDFRevisionChanges::BASELINES_KEY)) : PDFObject();
        if (baselinesObject.isArray())
        {
            for (const PDFObject& item : *baselinesObject.getArray())
            {
                if (item.isReference())
                {
                    references.push_back(item.getReference());
                }
            }
        }
        return references;
    }

    /// Sets the references of the streams of the baselines into the catalog
    static void setBaselineReferences(PDFDocumentBuilder* builder, const std::vector<PDFObjectReference>& references)
    {
        const PDFObjectReference catalogReference = builder->getCatalogReference();
        const PDFObjectStorage* storage = builder->getStorage();
        const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(storage->getObject(catalogReference));
        if (!catalogDictionary)
        {
            return;
        }

        PDFDictionaryBuilder catalogBuilder(*catalogDictionary);
        if (references.empty())
        {
            catalogBuilder.removeEntry(PDFRevisionChanges::BASELINES_KEY);
        }
        else
        {
            PDFArrayBuilder arrayBuilder;
            for (const PDFObjectReference& reference : references)
            {
                arrayBuilder.appendItem(PDFObject::createReference(reference));
            }
            catalogBuilder.setEntry(PDFInplaceOrMemoryString(PDFRevisionChanges::BASELINES_KEY), PDFObject::createArray(std::move(arrayBuilder)));
        }
        builder->setObject(catalogReference, PDFObject::createDictionary(std::move(catalogBuilder)));
    }

    /// Creates the stream of the baseline
    static PDFObject createBaselineStream(const PDFTakeoffBaseline& baseline)
    {
        QByteArray compressedData = PDFFlateDecodeFilter::compress(baseline.toJson());

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem("Filter");
        factory << WrapName("FlateDecode");
        factory.endDictionaryItem();
        factory.beginDictionaryItem("Length");
        factory << PDFInteger(compressedData.size());
        factory.endDictionaryItem();
        factory.endDictionary();

        PDFDictionaryBuilder streamDictionary(*factory.takeObject().getDictionary());
        return PDFObject::createStream(PDFStream(std::move(streamDictionary), std::move(compressedData)));
    }

    static QJsonArray propertiesToJson(const PDFTakeoffPropertyList& properties)
    {
        QJsonArray array;
        for (const PDFTakeoffProperty& property : properties)
        {
            array.append(property.toJson());
        }
        return array;
    }

    static PDFTakeoffPropertyList propertiesFromJson(const QJsonValue& value)
    {
        PDFTakeoffPropertyList properties;
        for (const QJsonValue& propertyValue : value.toArray())
        {
            properties.push_back(PDFTakeoffProperty::fromJson(propertyValue.toObject()));
        }
        return properties;
    }

    /// Values of the markup, by which the estimate prices it. The label, the kind and the
    /// takeoff item are the values of the row, the properties of the takeoff item are
    /// written only when they differ from the previous markup of the row.
    static QJsonObject markupToJson(const PDFMarkupsListItem& markup, const PDFMarkupsListItem* previousMarkup)
    {
        QJsonObject object;
        auto writeNumber = [&object](const char* key, PDFReal value)
        {
            if (!std::isnan(value))
            {
                object[QLatin1String(key)] = value;
            }
        };
        writeNumber("length", markup.length);
        writeNumber("area", markup.area);
        writeNumber("angle", markup.angle);
        writeNumber("planLength", markup.planLength);
        writeNumber("planArea", markup.planArea);

        auto writeInteger = [&object](const char* key, int value, int defaultValue)
        {
            if (value != defaultValue)
            {
                object[QLatin1String(key)] = value;
            }
        };
        writeInteger("members", markup.layoutMembers, 0);
        writeInteger("tiles", markup.layoutTiles, 0);
        writeInteger("multiplier", markup.multiplier, 1);
        writeInteger("drops", markup.drops, 0);
        if (markup.slopeGrade != 0.0)
        {
            object["grade"] = markup.slopeGrade;
        }
        if (markup.takeoffRun)
        {
            object["run"] = true;
        }
        if (!markup.takeoffAssemblyId.isEmpty())
        {
            object["assembly"] = markup.takeoffAssemblyId;
        }
        if (previousMarkup ? previousMarkup->takeoffProperties != markup.takeoffProperties : !markup.takeoffProperties.empty())
        {
            object["properties"] = propertiesToJson(markup.takeoffProperties);
        }
        if (!markup.takeoffInputs.empty())
        {
            object["inputs"] = propertiesToJson(markup.takeoffInputs);
        }

        // Values of the custom columns: number, or the text; null = not used for the markup
        if (markup.columns && !markup.columnValues.empty())
        {
            QJsonArray valuesArray;
            for (const PDFMarkupColumnValue& value : markup.columnValues)
            {
                if (!value.applies)
                {
                    valuesArray.append(QJsonValue());
                }
                else if (!value.error.isEmpty())
                {
                    valuesArray.append(QJsonObject{ { "error", value.error } });
                }
                else if (value.hasNumber())
                {
                    valuesArray.append(value.number);
                }
                else
                {
                    valuesArray.append(value.raw.isEmpty() ? value.text : value.raw);
                }
            }
            object["columns"] = valuesArray;
        }
        return object;
    }

    static PDFMarkupsListItem markupFromJson(const QJsonObject& object,
                                             const PDFRevisionQuantity& quantity,
                                             const PDFMarkupsListItem* previousMarkup,
                                             const PDFMarkupColumnsPtr& columns)
    {
        PDFMarkupsListItem markup;
        markup.sheet = quantity.sheet;
        markup.kind = quantity.kind;
        markup.subject = quantity.label;
        markup.takeoffItemId = quantity.takeoffItemId;
        markup.length = object["length"].toDouble(qQNaN());
        markup.area = object["area"].toDouble(qQNaN());
        markup.lengthUnit = markup.hasLength() ? quantity.lengthUnit : QString();
        markup.areaUnit = markup.hasArea() ? quantity.areaUnit : QString();
        markup.angle = object["angle"].toDouble(qQNaN());
        markup.planLength = object["planLength"].toDouble(qQNaN());
        markup.planArea = object["planArea"].toDouble(qQNaN());
        markup.slopeGrade = object["grade"].toDouble();
        markup.layoutMembers = object["members"].toInt();
        markup.layoutTiles = object["tiles"].toInt();
        markup.multiplier = qMax(object["multiplier"].toInt(1), 1);
        markup.drops = object["drops"].toInt();
        markup.takeoffRun = object["run"].toBool();
        markup.takeoffAssemblyId = object["assembly"].toString();
        markup.takeoffInputs = propertiesFromJson(object["inputs"]);
        if (object.contains("properties"))
        {
            markup.takeoffProperties = propertiesFromJson(object["properties"]);
        }
        else if (previousMarkup)
        {
            markup.takeoffProperties = previousMarkup->takeoffProperties;
        }

        if (columns && object.contains("columns"))
        {
            const QJsonArray valuesArray = object["columns"].toArray();
            markup.columns = columns;
            for (qsizetype i = 0; i < valuesArray.size() && i < qsizetype(columns->size()); ++i)
            {
                const QJsonValue columnValue = valuesArray[i];
                PDFMarkupColumnValue value;
                value.applies = !columnValue.isNull();
                value.error = columnValue.toObject()["error"].toString();
                if (columnValue.isDouble())
                {
                    value.number = columnValue.toDouble();
                    value.raw = QString::number(value.number, 'g', QLocale::FloatingPointShortest);
                }
                else
                {
                    value.raw = columnValue.toString();
                }
                value.text = value.raw;
                markup.columnValues.push_back(std::move(value));
            }
        }
        return markup;
    }

    /// Text of a quantity with its unit
    static QString formatQuantity(PDFReal value, const QString& unit)
    {
        return PDFMarkupsList::formatValue(value, unit);
    }
};

/// Keys of the rows of the comparison. Markups get their takeoff item often after the baseline
/// (or lose it), so the quantity without an item belongs to the item of the same label, kind
/// and unit of the other takeoff, if there is just one such item.
class PDFRevisionRowKeys
{
public:
    explicit PDFRevisionRowKeys(const PDFRevisionQuantities& previous, const PDFRevisionQuantities& current)
    {
        std::set<QString> currentItems;
        for (const PDFRevisionQuantity& quantity : current)
        {
            if (!quantity.takeoffItemId.isEmpty())
            {
                currentItems.insert(quantity.takeoffItemId);
                m_itemKeys[getLabelKey(quantity)].insert(quantity.getKey());
            }
        }
        for (const PDFRevisionQuantity& quantity : previous)
        {
            // An item renamed since the baseline is paired by its identifier, its
            // former label can be used by something else now
            if (!quantity.takeoffItemId.isEmpty() && !currentItems.count(quantity.takeoffItemId))
            {
                m_itemKeys[getLabelKey(quantity)].insert(quantity.getKey());
            }
        }
    }

    QString getKey(const PDFRevisionQuantity& quantity) const
    {
        if (quantity.takeoffItemId.isEmpty())
        {
            auto it = m_itemKeys.find(quantity.getKey());
            if (it != m_itemKeys.cend() && it->second.size() == 1)
            {
                return *it->second.cbegin();
            }
        }
        return quantity.getKey();
    }

private:
    static QString getLabelKey(PDFRevisionQuantity quantity)
    {
        quantity.takeoffItemId.clear();
        return quantity.getKey();
    }

    /// Keys of the takeoff items by the key of the label
    std::map<QString, std::set<QString>> m_itemKeys;
};

PDFReal PDFRevisionQuantity::getQuantity() const
{
    switch (kind)
    {
        case PDFMarkupKind::Length:
            return length;
        case PDFMarkupKind::Area:
            return area;
        default:
            return count;
    }
}

QString PDFRevisionQuantity::getUnit() const
{
    switch (kind)
    {
        case PDFMarkupKind::Length:
            return lengthUnit;
        case PDFMarkupKind::Area:
            return areaUnit;
        default:
            return QStringLiteral("ea");
    }
}

QString PDFRevisionQuantity::getKey() const
{
    const QString itemKey = !takeoffItemId.isEmpty() ? QStringLiteral("item:") + takeoffItemId : QStringLiteral("label:") + label.simplified().toCaseFolded();
    return QString("%1|%2|%3").arg(itemKey, PDFRevisionChangesHelper::getKindKey(kind), getUnit().simplified().toCaseFolded());
}

PDFMarkupsSummaryItem PDFRevisionQuantity::toSummaryItem() const
{
    PDFMarkupsSummaryItem item;
    item.label = label;
    item.kind = kind;
    item.count = count;
    item.length = length;
    item.lengthUnit = lengthUnit;
    item.area = area;
    item.areaUnit = areaUnit;
    item.hasLength = hasLength;
    item.hasArea = hasArea;
    item.takeoffItemId = takeoffItemId;
    item.assemblyId = assemblyId;
    return item;
}

int PDFTakeoffBaseline::getChangedAreaCount() const
{
    int count = 0;
    for (const PDFRevisionChangedSheet& sheet : sheets)
    {
        count += int(sheet.changedAreas.size());
    }
    return count;
}

QByteArray PDFTakeoffBaseline::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["created"] = PDFJsonHelper::dateTimeToJson(created);
    object["revision"] = revision;

    // Definitions of the custom columns are the same for all markups
    QJsonArray quantitiesArray;
    PDFMarkupColumnsPtr columns;
    for (const PDFRevisionQuantity& quantity : quantities)
    {
        QJsonObject quantityObject;
        quantityObject["sheet"] = quantity.sheet;
        quantityObject["page"] = PDFRevisionChangesHelper::referenceToJson(quantity.page);
        quantityObject["label"] = quantity.label;
        quantityObject["kind"] = PDFRevisionChangesHelper::getKindKey(quantity.kind);
        if (!quantity.takeoffItemId.isEmpty())
        {
            quantityObject["item"] = quantity.takeoffItemId;
        }
        if (!quantity.assemblyId.isEmpty())
        {
            quantityObject["assembly"] = quantity.assemblyId;
        }
        quantityObject["count"] = quantity.count;
        if (quantity.hasLength)
        {
            quantityObject["length"] = quantity.length;
            quantityObject["lengthUnit"] = quantity.lengthUnit;
        }
        if (quantity.hasArea)
        {
            quantityObject["area"] = quantity.area;
            quantityObject["areaUnit"] = quantity.areaUnit;
        }
        if (!quantity.markups.empty())
        {
            QJsonArray markupsArray;
            const PDFMarkupsListItem* previousMarkup = nullptr;
            for (const PDFMarkupsListItem& markup : quantity.markups)
            {
                markupsArray.append(PDFRevisionChangesHelper::markupToJson(markup, previousMarkup));
                previousMarkup = &markup;
                if (!columns)
                {
                    columns = markup.columns;
                }
            }
            quantityObject["markups"] = markupsArray;
        }
        quantitiesArray.append(quantityObject);
    }
    object["quantities"] = quantitiesArray;
    if (columns && !columns->empty())
    {
        QJsonArray columnsArray;
        for (const PDFMarkupColumn& column : *columns)
        {
            columnsArray.append(column.toJson());
        }
        object["columns"] = columnsArray;
    }

    QJsonArray sheetsArray;
    for (const PDFRevisionChangedSheet& sheet : sheets)
    {
        QJsonObject sheetObject;
        sheetObject["page"] = PDFRevisionChangesHelper::referenceToJson(sheet.page);
        sheetObject["sheet"] = sheet.sheet;
        sheetObject["revisionSheet"] = sheet.revisionSheet;
        QJsonArray areasArray;
        for (const QRectF& area : sheet.changedAreas)
        {
            areasArray.append(PDFJsonHelper::rectToJson(area));
        }
        sheetObject["changedAreas"] = areasArray;
        sheetsArray.append(sheetObject);
    }
    object["sheets"] = sheetsArray;

    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

PDFTakeoffBaseline PDFTakeoffBaseline::fromJson(const QByteArray& data, bool* ok)
{
    PDFTakeoffBaseline baseline;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (ok)
    {
        *ok = error.error == QJsonParseError::NoError && document.isObject();
    }
    if (!document.isObject())
    {
        return baseline;
    }

    const QJsonObject object = document.object();
    baseline.id = object["id"].toString();
    baseline.name = object["name"].toString();
    baseline.created = PDFJsonHelper::dateTimeFromJson(object["created"]);
    baseline.revision = object["revision"].toString();

    PDFMarkupColumnsPtr columns;
    if (object.contains("columns"))
    {
        PDFMarkupColumns columnDefinitions;
        for (const QJsonValue& value : object["columns"].toArray())
        {
            columnDefinitions.push_back(PDFMarkupColumn::fromJson(value.toObject()));
        }
        columns = std::make_shared<const PDFMarkupColumns>(std::move(columnDefinitions));
    }

    for (const QJsonValue& value : object["quantities"].toArray())
    {
        const QJsonObject quantityObject = value.toObject();
        PDFRevisionQuantity quantity;
        quantity.sheet = quantityObject["sheet"].toString();
        quantity.page = PDFRevisionChangesHelper::referenceFromJson(quantityObject["page"]);
        quantity.label = quantityObject["label"].toString();
        quantity.kind = PDFRevisionChangesHelper::getKindFromKey(quantityObject["kind"].toString());
        quantity.takeoffItemId = quantityObject["item"].toString();
        quantity.assemblyId = quantityObject["assembly"].toString();
        quantity.count = quantityObject["count"].toInt();
        quantity.hasLength = quantityObject.contains("length");
        quantity.length = quantityObject["length"].toDouble();
        quantity.lengthUnit = quantityObject["lengthUnit"].toString();
        quantity.hasArea = quantityObject.contains("area");
        quantity.area = quantityObject["area"].toDouble();
        quantity.areaUnit = quantityObject["areaUnit"].toString();
        if (quantity.label.isEmpty())
        {
            continue;
        }
        const QJsonArray markupsArray = quantityObject["markups"].toArray();
        quantity.markups.reserve(size_t(markupsArray.size()));
        for (const QJsonValue& markupValue : markupsArray)
        {
            const PDFMarkupsListItem* previousMarkup = !quantity.markups.empty() ? &quantity.markups.back() : nullptr;
            PDFMarkupsListItem markup = PDFRevisionChangesHelper::markupFromJson(markupValue.toObject(), quantity, previousMarkup, columns);
            quantity.markups.push_back(std::move(markup));
        }
        baseline.quantities.push_back(std::move(quantity));
    }

    for (const QJsonValue& value : object["sheets"].toArray())
    {
        const QJsonObject sheetObject = value.toObject();
        PDFRevisionChangedSheet sheet;
        sheet.page = PDFRevisionChangesHelper::referenceFromJson(sheetObject["page"]);
        sheet.sheet = sheetObject["sheet"].toString();
        sheet.revisionSheet = sheetObject["revisionSheet"].toString();
        for (const QJsonValue& areaValue : sheetObject["changedAreas"].toArray())
        {
            const QRectF area = PDFJsonHelper::rectFromJson(areaValue);
            if (area.isValid())
            {
                sheet.changedAreas.push_back(area);
            }
        }
        baseline.sheets.push_back(std::move(sheet));
    }

    return baseline;
}

PDFReal PDFRevisionChangeRow::getCostDifference() const
{
    const PDFReal previous = std::isnan(previousCost) ? 0.0 : previousCost;
    const PDFReal current = std::isnan(currentCost) ? 0.0 : currentCost;
    return current - previous;
}

int PDFRevisionComparison::getChangedCount() const
{
    return int(std::count_if(totals.cbegin(), totals.cend(), [](const PDFRevisionChangeRow& row) { return row.isChanged(); }));
}

PDFRevisionQuantities PDFRevisionChanges::getQuantities(const PDFDocument* document, const PDFMarkupsListItems& items)
{
    PDFRevisionQuantities quantities;

    // Markups of each page, in the order of the pages. A rejected markup is not priced,
    // so rejecting it is a change of the quantity.
    std::map<PDFInteger, PDFMarkupsListItems> pageItems;
    for (const PDFMarkupsListItem& item : items)
    {
        if (PDFRevisionChangesHelper::isTakeoffKind(item.kind) && PDFEstimator::isPriced(item))
        {
            pageItems[item.pageIndex].push_back(item);
        }
    }

    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    for (const auto& [pageIndex, markups] : pageItems)
    {
        const PDFPage* page = catalog && pageIndex >= 0 && pageIndex < PDFInteger(catalog->getPageCount()) ? catalog->getPage(pageIndex) : nullptr;
        for (const PDFMarkupsSummaryItem& summaryItem : PDFMarkupsList::summarize(markups))
        {
            if (!PDFRevisionChangesHelper::isTakeoffKind(summaryItem.kind))
            {
                continue;
            }

            PDFRevisionQuantity quantity;
            quantity.sheet = markups.front().sheet;
            quantity.page = page ? page->getPageReference() : PDFObjectReference();
            quantity.label = summaryItem.label;
            quantity.kind = summaryItem.kind;
            quantity.takeoffItemId = summaryItem.takeoffItemId;
            quantity.assemblyId = summaryItem.assemblyId;
            quantity.count = summaryItem.count;
            quantity.length = summaryItem.length;
            quantity.lengthUnit = summaryItem.lengthUnit;
            quantity.hasLength = summaryItem.hasLength;
            quantity.area = summaryItem.area;
            quantity.areaUnit = summaryItem.areaUnit;
            quantity.hasArea = summaryItem.hasArea;
            quantity.markups.reserve(summaryItem.markupIndices.size());
            for (const size_t index : summaryItem.markupIndices)
            {
                quantity.markups.push_back(markups[index]);
            }
            quantities.push_back(std::move(quantity));
        }
    }

    return quantities;
}

PDFTakeoffBaseline PDFRevisionChanges::createBaseline(const PDFDocument* document, const QString& name)
{
    PDFTakeoffBaseline baseline;
    baseline.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    baseline.created = QDateTime::currentDateTime();
    baseline.name = !name.trimmed().isEmpty() ? name.trimmed() : PDFTranslationContext::tr("Takeoff of %1").arg(QLocale().toString(baseline.created, QLocale::ShortFormat));
    baseline.quantities = getQuantities(document, PDFMarkupsList::collect(document));
    return baseline;
}

PDFTakeoffBaseline PDFRevisionChanges::createBaseline(const PDFDocument* previousDocument,
                                                      const PDFDocument* document,
                                                      const QString& name,
                                                      bool findChangedAreas,
                                                      const PDFOperationControl* operationControl,
                                                      PDFProgress* progress)
{
    PDFTakeoffBaseline baseline = createBaseline(previousDocument, name);
    baseline.revision.clear();
    if (!findChangedAreas || !previousDocument || !document)
    {
        if (previousDocument && document)
        {
            PDFRevisionChangesHelper::renameSheets(baseline, previousDocument, document, PDFSheetReplace::createPairs(previousDocument, document));
        }
        return baseline;
    }

    // The previous document is the "old" document, the current document is the
    // revision, so the changed areas are in the page coordinates of the current sheets
    PDFSheetReplaceSettings settings;
    settings.recordBaseline = false;
    PDFSheetReplace sheetReplace(previousDocument, document, settings);
    sheetReplace.setOperationControl(operationControl);
    const PDFSheetReplacePairs pairs = PDFSheetReplace::createPairs(previousDocument, document);

    std::vector<std::vector<QRectF>> changedAreas(pairs.size());
    if (progress)
    {
        ProgressStartupInfo info;
        info.showDialog = true;
        info.text = PDFTranslationContext::tr("Comparing sheets...");
        progress->start(pairs.size(), std::move(info));
    }

    // Each comparison renders two sheets, they are processed in batches,
    // so only a few large images are in the memory at once
    PDFVisualCompareSettings compareSettings;
    compareSettings.resolution = settings.resolution;
    const PDFVisualCompare visualCompare(previousDocument, document, compareSettings);
    PDFVisualCompare::PagePairs pagePairs;
    for (const PDFSheetReplacePair& pair : pairs)
    {
        pagePairs.emplace_back(pair.pageIndex, pair.revisionPageIndex);
    }

    size_t batchSize = 0;
    for (size_t batchStart = 0; batchStart < pairs.size(); batchStart += batchSize)
    {
        if (PDFOperationControl::isOperationCancelled(operationControl))
        {
            break;
        }

        batchSize = visualCompare.getBatchSize(pagePairs, batchStart);
        std::vector<size_t> indices(batchSize);
        std::iota(indices.begin(), indices.end(), batchStart);
        auto compareSheets = [&](size_t index)
        {
            QString errorMessage;
            sheetReplace.findShift(pairs[index], &errorMessage, &changedAreas[index]);
            if (progress)
            {
                progress->step();
            }
        };
        PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, indices.begin(), indices.end(), compareSheets);
    }

    if (progress)
    {
        progress->finish();
    }

    const QStringList previousSheetNames = PDFMarkupsList::getSheetNames(previousDocument);
    const QStringList sheetNames = PDFMarkupsList::getSheetNames(document);
    for (size_t i = 0; i < pairs.size(); ++i)
    {
        PDFRevisionChangedSheet sheet;
        sheet.page = document->getCatalog()->getPage(pairs[i].revisionPageIndex)->getPageReference();
        sheet.sheet = sheetNames.value(pairs[i].revisionPageIndex);
        sheet.revisionSheet = previousSheetNames.value(pairs[i].pageIndex);
        sheet.changedAreas = std::move(changedAreas[i]);
        baseline.sheets.push_back(std::move(sheet));
    }

    PDFRevisionChangesHelper::renameSheets(baseline, previousDocument, document, pairs);
    return baseline;
}

PDFTakeoffBaselines PDFRevisionChanges::getBaselines(const PDFDocument* document)
{
    PDFTakeoffBaselines baselines;
    if (!document)
    {
        return baselines;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    std::set<QString> ids;
    for (const PDFObjectReference& reference : PDFRevisionChangesHelper::getBaselineReferences(storage))
    {
        const PDFObject& object = storage->getObject(reference);
        if (!object.isStream())
        {
            continue;
        }

        bool ok = false;
        PDFTakeoffBaseline baseline = PDFTakeoffBaseline::fromJson(storage->getDecodedStream(object.getStream()), &ok);
        if (!ok || baseline.id.isEmpty() || !ids.insert(baseline.id).second)
        {
            continue;
        }
        baseline.reference = reference;
        baselines.push_back(std::move(baseline));
    }

    return baselines;
}

PDFObjectReference PDFRevisionChanges::addBaseline(PDFDocumentBuilder* builder, const PDFTakeoffBaseline& baseline)
{
    const PDFObjectReference reference = builder->addObject(PDFRevisionChangesHelper::createBaselineStream(baseline));

    std::vector<PDFObjectReference> references = PDFRevisionChangesHelper::getBaselineReferences(builder->getStorage());
    references.push_back(reference);
    PDFRevisionChangesHelper::setBaselineReferences(builder, references);
    return reference;
}

bool PDFRevisionChanges::removeBaseline(PDFDocumentBuilder* builder, const QString& id)
{
    const PDFObjectStorage* storage = builder->getStorage();
    std::vector<PDFObjectReference> references = PDFRevisionChangesHelper::getBaselineReferences(storage);
    std::vector<PDFObjectReference> keptReferences;
    bool removed = false;
    for (const PDFObjectReference& reference : references)
    {
        const PDFObject& object = storage->getObject(reference);
        if (object.isStream())
        {
            const PDFTakeoffBaseline baseline = PDFTakeoffBaseline::fromJson(storage->getDecodedStream(object.getStream()));
            if (baseline.id == id)
            {
                builder->setObject(reference, PDFObject::createNull());
                removed = true;
                continue;
            }
        }
        keptReferences.push_back(reference);
    }

    if (removed)
    {
        PDFRevisionChangesHelper::setBaselineReferences(builder, keptReferences);
    }
    return removed;
}

void PDFRevisionChanges::transformChangedAreas(PDFDocumentBuilder* builder, const std::map<PDFObjectReference, QTransform>& transforms)
{
    if (transforms.empty())
    {
        return;
    }

    const PDFObjectStorage* storage = builder->getStorage();
    for (const PDFObjectReference& reference : PDFRevisionChangesHelper::getBaselineReferences(storage))
    {
        const PDFObject& object = storage->getObject(reference);
        if (!object.isStream())
        {
            continue;
        }

        bool ok = false;
        PDFTakeoffBaseline baseline = PDFTakeoffBaseline::fromJson(storage->getDecodedStream(object.getStream()), &ok);
        bool changed = false;
        for (PDFRevisionChangedSheet& sheet : baseline.sheets)
        {
            auto it = transforms.find(sheet.page);
            if (it == transforms.cend())
            {
                continue;
            }

            for (QRectF& area : sheet.changedAreas)
            {
                area = it->second.mapRect(area);
                changed = true;
            }
        }

        if (ok && changed)
        {
            builder->setObject(reference, PDFRevisionChangesHelper::createBaselineStream(baseline));
        }
    }
}

PDFRevisionChangeRows PDFRevisionChanges::compare(const PDFRevisionQuantities& previous,
                                                  const PDFRevisionQuantities& current,
                                                  bool bySheet,
                                                  const QStringList& sheetOrder)
{
    struct Accumulator
    {
        PDFRevisionChangeRow row;
        bool hasPrevious = false;
        bool hasCurrent = false;
    };

    std::map<QString, Accumulator> rows;
    const PDFRevisionRowKeys rowKeys(previous, current);
    auto getKey = [bySheet, &rowKeys](const PDFRevisionQuantity& quantity)
    {
        const QString key = rowKeys.getKey(quantity);
        return bySheet ? quantity.sheet + QChar('\n') + key : key;
    };

    auto add = [&](const PDFRevisionQuantity& quantity, bool isCurrent)
    {
        Accumulator& accumulator = rows[getKey(quantity)];
        PDFRevisionChangeRow& row = accumulator.row;
        if (!accumulator.hasPrevious && !accumulator.hasCurrent)
        {
            row.sheet = bySheet ? quantity.sheet : QString();
            row.kind = quantity.kind;
            row.unit = quantity.getUnit();
        }
        if (row.takeoffItemId.isEmpty())
        {
            row.takeoffItemId = quantity.takeoffItemId;
        }

        // The current label wins (an item can be renamed)
        if (isCurrent || row.label.isEmpty())
        {
            row.label = quantity.label;
        }

        if (isCurrent)
        {
            accumulator.hasCurrent = true;
            row.currentQuantity += quantity.getQuantity();
            row.currentMarkups += quantity.count;
        }
        else
        {
            accumulator.hasPrevious = true;
            row.previousQuantity += quantity.getQuantity();
            row.previousMarkups += quantity.count;
        }
    };

    for (const PDFRevisionQuantity& quantity : previous)
    {
        add(quantity, false);
    }
    for (const PDFRevisionQuantity& quantity : current)
    {
        add(quantity, true);
    }

    PDFRevisionChangeRows result;
    result.reserve(rows.size());
    for (auto& [key, accumulator] : rows)
    {
        PDFRevisionChangeRow& row = accumulator.row;
        if (!accumulator.hasPrevious)
        {
            row.status = PDFRevisionChangeRow::Status::Added;
        }
        else if (!accumulator.hasCurrent)
        {
            row.status = PDFRevisionChangeRow::Status::Removed;
        }
        else if (std::abs(row.getDifference()) >= PDFRevisionChangesHelper::EPSILON)
        {
            row.status = PDFRevisionChangeRow::Status::Changed;
        }
        result.push_back(std::move(row));
    }

    auto getSheetOrder = [&sheetOrder](const QString& sheet)
    {
        const qsizetype index = sheetOrder.indexOf(sheet);
        return index >= 0 ? index : sheetOrder.size();
    };

    std::stable_sort(result.begin(), result.end(), [&](const PDFRevisionChangeRow& left, const PDFRevisionChangeRow& right)
    {
        if (left.sheet != right.sheet)
        {
            const qsizetype leftOrder = getSheetOrder(left.sheet);
            const qsizetype rightOrder = getSheetOrder(right.sheet);
            if (leftOrder != rightOrder)
            {
                return leftOrder < rightOrder;
            }
            return PDFStringUtils::isNaturallyLess(left.sheet, right.sheet);
        }

        const int leftKind = PDFRevisionChangesHelper::getKindOrder(left.kind);
        const int rightKind = PDFRevisionChangesHelper::getKindOrder(right.kind);
        if (leftKind != rightKind)
        {
            return leftKind < rightKind;
        }

        if (left.label.compare(right.label, Qt::CaseInsensitive) != 0)
        {
            return PDFStringUtils::isNaturallyLess(left.label, right.label);
        }
        return left.unit < right.unit;
    });

    return result;
}

PDFRevisionReviewMarkups PDFRevisionChanges::findReviewMarkups(const PDFDocument* document,
                                                               const PDFMarkupsListItems& items,
                                                               const std::vector<PDFRevisionChangedSheet>& sheets,
                                                               PDFReal margin)
{
    PDFRevisionReviewMarkups result;
    if (!document)
    {
        return result;
    }

    std::map<PDFObjectReference, std::vector<QRectF>> pageAreas;
    for (const PDFRevisionChangedSheet& sheet : sheets)
    {
        std::vector<QRectF>& areas = pageAreas[sheet.page];
        for (const QRectF& area : sheet.changedAreas)
        {
            areas.push_back(area.normalized().adjusted(-margin, -margin, margin, margin));
        }
    }

    const PDFCatalog* catalog = document->getCatalog();
    const PDFObjectStorage* storage = &document->getStorage();
    for (const PDFMarkupsListItem& item : items)
    {
        if (item.pageIndex < 0 || item.pageIndex >= PDFInteger(catalog->getPageCount()))
        {
            continue;
        }

        const PDFPage* page = catalog->getPage(item.pageIndex);
        auto it = pageAreas.find(page->getPageReference());
        if (it == pageAreas.cend())
        {
            continue;
        }

        // Clouds of the changed areas are not markups to review
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(item.annotation));
        if (dictionary && dictionary->hasKey(CHANGE_CLOUD_KEY))
        {
            continue;
        }

        QRectF rectangle = item.rectangle.normalized();
        if (rectangle.isEmpty())
        {
            // Points (count markers without a size) are still placed somewhere
            rectangle = rectangle.adjusted(-0.5, -0.5, 0.5, 0.5);
        }

        for (const QRectF& area : it->second)
        {
            if (area.intersects(rectangle))
            {
                PDFRevisionReviewMarkup markup;
                markup.item = item;
                markup.changedArea = area.adjusted(margin, margin, -margin, -margin);
                result.push_back(std::move(markup));
                break;
            }
        }
    }

    return result;
}

PDFRevisionComparison PDFRevisionChanges::compare(const PDFDocument* document, const PDFTakeoffBaseline& baseline, const PDFEstimateLibrary* library)
{
    PDFRevisionComparison comparison;
    comparison.baselineName = baseline.name;
    comparison.baselineDate = baseline.created;
    comparison.revision = baseline.revision;
    comparison.changedSheetCount = int(baseline.sheets.size());
    comparison.changedAreaCount = baseline.getChangedAreaCount();

    if (!document)
    {
        return comparison;
    }

    const PDFMarkupsListItems items = PDFMarkupsList::collect(document);
    const PDFRevisionQuantities current = getQuantities(document, items);
    const QStringList sheetOrder = PDFMarkupsList::getSheetNames(document);
    comparison.totals = compare(baseline.quantities, current, false, sheetOrder);
    comparison.sheets = compare(baseline.quantities, current, true, sheetOrder);
    comparison.reviewMarkups = findReviewMarkups(document, items, baseline.sheets);

    if (library)
    {
        priceRows(comparison, baseline.quantities, current, *library);
    }

    return comparison;
}

void PDFRevisionChanges::priceRows(PDFRevisionComparison& comparison,
                                   const PDFRevisionQuantities& previous,
                                   const PDFRevisionQuantities& current,
                                   const PDFEstimateLibrary& library)
{
    // Quantities are priced by their markups, as the estimate prices them (the formulas of the
    // assemblies use the properties of the takeoff items and are evaluated for each markup).
    // The rows of the baselines of the older versions have no markups, only their totals.
    auto calculateEstimate = [&library](const PDFRevisionQuantities& quantities)
    {
        PDFMarkupsListItems markups;
        std::map<QString, PDFMarkupsSummaryItem> rows;
        std::vector<QString> order;
        for (const PDFRevisionQuantity& quantity : quantities)
        {
            if (!quantity.markups.empty())
            {
                markups.insert(markups.end(), quantity.markups.cbegin(), quantity.markups.cend());
                continue;
            }

            const QString key = quantity.getKey();
            auto it = rows.find(key);
            if (it == rows.end())
            {
                rows[key] = quantity.toSummaryItem();
                order.push_back(key);
                continue;
            }

            PDFMarkupsSummaryItem& item = it->second;
            item.count += quantity.count;
            item.length += quantity.length;
            item.area += quantity.area;
            item.hasLength = item.hasLength || quantity.hasLength;
            item.hasArea = item.hasArea || quantity.hasArea;
        }

        PDFMarkupsSummaryItems takeoff = PDFMarkupsList::summarize(markups);
        for (const QString& key : order)
        {
            takeoff.push_back(rows[key]);
        }
        return PDFEstimator::calculate(library, takeoff, &markups);
    };

    const PDFEstimate previousEstimate = calculateEstimate(previous);
    const PDFEstimate currentEstimate = calculateEstimate(current);

    // Each row is priced from its own quantities. The lines of an estimate have only the
    // label, which can be the same for more rows (other units or takeoff items).
    const PDFRevisionRowKeys rowKeys(previous, current);
    auto calculateCosts = [&](const PDFRevisionQuantities& quantities)
    {
        std::map<QString, PDFRevisionQuantities> rowQuantities;
        for (const PDFRevisionQuantity& quantity : quantities)
        {
            rowQuantities[rowKeys.getKey(quantity)].push_back(quantity);
        }

        std::map<QString, PDFReal> costs;
        for (const auto& [key, quantitiesOfRow] : rowQuantities)
        {
            for (const PDFEstimateLine& line : calculateEstimate(quantitiesOfRow).lines)
            {
                if (line.priced)
                {
                    costs[key] += line.total;
                }
            }
        }
        return costs;
    };
    const std::map<QString, PDFReal> previousCosts = calculateCosts(previous);
    const std::map<QString, PDFReal> currentCosts = calculateCosts(current);
    auto getCost = [](const std::map<QString, PDFReal>& costs, const QString& key)
    {
        auto it = costs.find(key);
        return it != costs.cend() ? it->second : qQNaN();
    };

    for (PDFRevisionChangeRow& row : comparison.totals)
    {
        PDFRevisionQuantity keyQuantity;
        keyQuantity.label = row.label;
        keyQuantity.kind = row.kind;
        keyQuantity.takeoffItemId = row.takeoffItemId;
        keyQuantity.lengthUnit = row.unit;
        keyQuantity.areaUnit = row.unit;

        const QString key = rowKeys.getKey(keyQuantity);
        row.previousCost = getCost(previousCosts, key);
        row.currentCost = getCost(currentCosts, key);
    }

    comparison.priced = true;
    comparison.previousTotalCost = previousEstimate.total;
    comparison.currentTotalCost = currentEstimate.total;
}

QRectF PDFRevisionChanges::getChangedArea(const PDFDocument* document, PDFInteger pageIndex, const QRectF& reportRect)
{
    const PDFCatalog* catalog = document ? document->getCatalog() : nullptr;
    if (!catalog || pageIndex < 0 || pageIndex >= PDFInteger(catalog->getPageCount()))
    {
        return QRectF();
    }

    const PDFPage* page = catalog->getPage(pageIndex);
    const QRectF cropBox = page->getCropBox().isValid() ? page->getCropBox() : page->getMediaBox();
    const PageRotation rotation = page->getPageRotation();
    const QRectF rotatedBox = PDFPage::getRotatedBox(cropBox, rotation);
    const QTransform pageToDisplay = PDFRenderer::createMediaBoxToDevicePointMatrix(rotatedBox, QRectF(QPointF(0.0, 0.0), rotatedBox.size()), rotation);

    bool isInvertible = false;
    const QTransform displayToPage = pageToDisplay.inverted(&isInvertible);
    if (!isInvertible)
    {
        return QRectF();
    }

    // The rectangle of the report has its origin at the bottom left corner of the
    // displayed page, the displayed page has it at the top left corner
    const QRectF displayRect(reportRect.left(), rotatedBox.height() - reportRect.bottom(), reportRect.width(), reportRect.height());
    return displayToPage.mapRect(displayRect.normalized());
}

int PDFRevisionChanges::addChangeClouds(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFTakeoffBaseline& baseline, const QString& author)
{
    removeChangeClouds(builder, document, baseline.id);

    const QString contents = !baseline.revision.isEmpty() ? PDFTranslationContext::tr("Changed by the revision %1 - review the takeoff here.").arg(baseline.revision)
                                                          : PDFTranslationContext::tr("Changed drawing - review the takeoff here.");
    const QString idText = baseline.id;

    int count = 0;
    for (const PDFRevisionChangedSheet& sheet : baseline.sheets)
    {
        if (!sheet.page.isValid() || !document->getStorage().getObject(sheet.page).isDictionary())
        {
            continue;
        }

        for (const QRectF& area : sheet.changedAreas)
        {
            // Margin around the change, so the cloud does not cover it, and a minimal size
            QRectF rectangle = area.normalized().adjusted(-9.0, -9.0, 9.0, 9.0);
            const qreal minimalSize = 24.0;
            if (rectangle.width() < minimalSize)
            {
                rectangle.adjust(-(minimalSize - rectangle.width()) * 0.5, 0.0, (minimalSize - rectangle.width()) * 0.5, 0.0);
            }
            if (rectangle.height() < minimalSize)
            {
                rectangle.adjust(0.0, -(minimalSize - rectangle.height()) * 0.5, 0.0, (minimalSize - rectangle.height()) * 0.5);
            }

            const PDFObjectReference annotation = builder->createAnnotationSquare(sheet.page, rectangle, 1.5, QColor(), QColor(255, 120, 0), author, getCloudSubject(), contents);
            builder->setAnnotationCloudyBorder(annotation, 1.0);

            PDFObjectFactory factory;
            factory.beginDictionary();
            factory.beginDictionaryItem(CHANGE_CLOUD_KEY);
            factory << idText;
            factory.endDictionaryItem();
            factory.endDictionary();
            builder->mergeTo(annotation, factory.takeObject());
            builder->updateAnnotationAppearanceStreams(annotation);
            ++count;
        }
    }

    return count;
}

int PDFRevisionChanges::removeChangeClouds(PDFDocumentBuilder* builder, const PDFDocument* document, const QString& baselineId)
{
    if (!document)
    {
        return 0;
    }

    int count = 0;
    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0; pageIndex < catalog->getPageCount(); ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        for (const PDFObjectReference& annotation : page->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            if (!dictionary || !dictionary->hasKey(CHANGE_CLOUD_KEY))
            {
                continue;
            }

            const PDFObject& idObject = storage->getObject(dictionary->get(CHANGE_CLOUD_KEY));
            const QString id = idObject.isString() ? PDFEncoding::convertTextString(idObject.getString()) : QString();
            if (baselineId.isEmpty() || id == baselineId)
            {
                builder->removeAnnotation(page->getPageReference(), annotation);
                ++count;
            }
        }
    }
    return count;
}

QString PDFRevisionChanges::getCloudSubject()
{
    return PDFTranslationContext::tr("Revision Change");
}

QString PDFRevisionChanges::getStatusName(PDFRevisionChangeRow::Status status)
{
    switch (status)
    {
        case PDFRevisionChangeRow::Status::Unchanged:
            return PDFTranslationContext::tr("Unchanged");
        case PDFRevisionChangeRow::Status::Changed:
            return PDFTranslationContext::tr("Changed");
        case PDFRevisionChangeRow::Status::Added:
            return PDFTranslationContext::tr("Added");
        case PDFRevisionChangeRow::Status::Removed:
            return PDFTranslationContext::tr("Removed");
    }

    Q_ASSERT(false);
    return QString();
}

QString PDFRevisionChanges::formatDifference(PDFReal difference, const QString& unit)
{
    if (std::abs(difference) < PDFRevisionChangesHelper::EPSILON)
    {
        return QStringLiteral("0");
    }
    const QString text = PDFMarkupsList::formatValue(std::abs(difference), unit);
    return (difference > 0.0 ? QStringLiteral("+") : QStringLiteral("-")) + text;
}

std::vector<QStringList> PDFRevisionChanges::createTable(const PDFRevisionChangeRows& rows, bool withSheet, bool withCost, bool changedOnly)
{
    std::vector<QStringList> table;

    QStringList header;
    if (withSheet)
    {
        header << PDFTranslationContext::tr("Sheet");
    }
    header << PDFTranslationContext::tr("Item") << PDFTranslationContext::tr("Kind") << PDFTranslationContext::tr("Unit")
           << PDFTranslationContext::tr("Previous") << PDFTranslationContext::tr("Current") << PDFTranslationContext::tr("Change")
           << PDFTranslationContext::tr("Status");
    if (withCost)
    {
        header << PDFTranslationContext::tr("Previous Cost") << PDFTranslationContext::tr("Current Cost") << PDFTranslationContext::tr("Cost Change");
    }
    table.push_back(header);

    for (const PDFRevisionChangeRow& row : rows)
    {
        if (changedOnly && !row.isChanged())
        {
            continue;
        }

        QStringList cells;
        if (withSheet)
        {
            cells << row.sheet;
        }
        cells << row.label
              << PDFMarkupsList::getKindName(row.kind)
              << row.unit
              << (row.status == PDFRevisionChangeRow::Status::Added ? QString() : PDFRevisionChangesHelper::formatQuantity(row.previousQuantity, row.unit))
              << (row.status == PDFRevisionChangeRow::Status::Removed ? QString() : PDFRevisionChangesHelper::formatQuantity(row.currentQuantity, row.unit))
              << formatDifference(row.getDifference(), row.unit)
              << getStatusName(row.status);
        if (withCost)
        {
            cells << (std::isnan(row.previousCost) ? QString() : PDFEstimator::formatCurrency(row.previousCost))
                  << (std::isnan(row.currentCost) ? QString() : PDFEstimator::formatCurrency(row.currentCost))
                  << (row.isPriced() ? PDFEstimator::formatCurrency(row.getCostDifference()) : QString());
        }
        table.push_back(cells);
    }

    return table;
}

std::vector<QStringList> PDFRevisionChanges::createReviewTable(const PDFRevisionReviewMarkups& markups)
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Sheet"), PDFTranslationContext::tr("Kind"), PDFTranslationContext::tr("Item"),
                      PDFTranslationContext::tr("Measurement"), PDFTranslationContext::tr("Comment"), PDFTranslationContext::tr("Author") });
    for (const PDFRevisionReviewMarkup& markup : markups)
    {
        table.push_back({ markup.item.sheet,
                          PDFMarkupsList::getKindName(markup.item.kind),
                          markup.item.getLabel(),
                          PDFMarkupsList::getMeasurementText(markup.item),
                          markup.item.contents,
                          markup.item.author });
    }
    return table;
}

QString PDFRevisionChanges::createCsv(const PDFRevisionComparison& comparison)
{
    // Changes are written as plain numbers ("+2" would be escaped as a formula)
    auto removePlusSigns = [](std::vector<QStringList>& rows, int column)
    {
        for (size_t i = 1; i < rows.size(); ++i)
        {
            if (column < rows[i].size() && rows[i][column].startsWith(QChar('+')))
            {
                rows[i][column].remove(0, 1);
            }
        }
    };

    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Takeoff changes since %1").arg(comparison.baselineName) });
    table.push_back({ });

    std::vector<QStringList> totals = createTable(comparison.totals, false, comparison.priced, false);
    removePlusSigns(totals, 5);
    table.insert(table.end(), totals.cbegin(), totals.cend());
    table.push_back({ });

    table.push_back({ PDFTranslationContext::tr("Changes by sheet") });
    std::vector<QStringList> sheets = createTable(comparison.sheets, true, false, true);
    removePlusSigns(sheets, 6);
    table.insert(table.end(), sheets.cbegin(), sheets.cend());
    table.push_back({ });

    table.push_back({ PDFTranslationContext::tr("Markups in changed areas") });
    const std::vector<QStringList> review = createReviewTable(comparison.reviewMarkups);
    table.insert(table.end(), review.cbegin(), review.cend());

    return PDFMarkupsList::createCsv(table);
}

PDFXlsxWorkbook PDFRevisionChanges::createWorkbook(const PDFRevisionComparison& comparison, const QString& title)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    PDFXlsxWorkbook workbook;

    // Rows of the quantities, the change is a formula of the quantities
    auto createRows = [&](const PDFRevisionChangeRows& rows, bool withSheet, bool withCost, bool changedOnly, std::vector<Row>& sheetRows)
    {
        const std::vector<QStringList> table = createTable(rows, withSheet, withCost, changedOnly);
        const int headerRow = int(sheetRows.size());
        Row header;
        for (const QString& text : table.front())
        {
            header.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
        }
        sheetRows.push_back(std::move(header));

        const int offset = withSheet ? 1 : 0;
        for (const PDFRevisionChangeRow& row : rows)
        {
            if (changedOnly && !row.isChanged())
            {
                continue;
            }

            const int rowIndex = int(sheetRows.size());
            const QString previousCell = PDFXlsxWorkbook::getCellReference(rowIndex, offset + 3);
            const QString currentCell = PDFXlsxWorkbook::getCellReference(rowIndex, offset + 4);

            Row cells;
            if (withSheet)
            {
                cells.push_back(Cell::createText(row.sheet));
            }
            cells.push_back(Cell::createText(row.label));
            cells.push_back(Cell::createText(PDFMarkupsList::getKindName(row.kind)));
            cells.push_back(Cell::createText(row.unit));
            cells.push_back(Cell::createNumber(row.previousQuantity, PDFXlsxWorkbook::StyleNumber));
            cells.push_back(Cell::createNumber(row.currentQuantity, PDFXlsxWorkbook::StyleNumber));
            cells.push_back(Cell::createFormula(QString("%1-%2").arg(currentCell, previousCell), row.getDifference(), PDFXlsxWorkbook::StyleNumber));
            cells.push_back(Cell::createText(getStatusName(row.status)));
            if (withCost)
            {
                if (row.isPriced())
                {
                    const PDFReal previousCost = std::isnan(row.previousCost) ? 0.0 : row.previousCost;
                    const PDFReal currentCost = std::isnan(row.currentCost) ? 0.0 : row.currentCost;
                    cells.push_back(Cell::createNumber(previousCost, PDFXlsxWorkbook::StyleCurrency));
                    cells.push_back(Cell::createNumber(currentCost, PDFXlsxWorkbook::StyleCurrency));
                    const QString previousCostCell = PDFXlsxWorkbook::getCellReference(rowIndex, offset + 7);
                    const QString currentCostCell = PDFXlsxWorkbook::getCellReference(rowIndex, offset + 8);
                    cells.push_back(Cell::createFormula(QString("%1-%2").arg(currentCostCell, previousCostCell), row.getCostDifference(), PDFXlsxWorkbook::StyleCurrency));
                }
            }
            sheetRows.push_back(std::move(cells));
        }
        return headerRow;
    };

    // Change summary
    std::vector<Row> summaryRows;
    summaryRows.push_back({ Cell::createText(PDFTranslationContext::tr("Takeoff Changes"), PDFXlsxWorkbook::StyleTitle) });
    summaryRows.push_back({ Cell::createText(title) });
    summaryRows.push_back({ Cell::createText(PDFTranslationContext::tr("Compared with")), Cell::createText(comparison.baselineName) });
    if (!comparison.revision.isEmpty())
    {
        summaryRows.push_back({ Cell::createText(PDFTranslationContext::tr("Revision")), Cell::createText(comparison.revision) });
    }
    summaryRows.push_back({ });
    const int headerRow = createRows(comparison.totals, false, comparison.priced, false, summaryRows);
    const int lastRow = int(summaryRows.size()) - 1;
    if (comparison.priced)
    {
        summaryRows.push_back({ });
        Row totalRow(size_t(7), Cell());
        totalRow[0] = Cell::createText(PDFTranslationContext::tr("Total of the priced items"), PDFXlsxWorkbook::StyleBold);
        for (int column = 7; column < 10; ++column)
        {
            PDFReal value = 0.0;
            for (const PDFRevisionChangeRow& row : comparison.totals)
            {
                if (row.isPriced())
                {
                    const PDFReal previousCost = std::isnan(row.previousCost) ? 0.0 : row.previousCost;
                    const PDFReal currentCost = std::isnan(row.currentCost) ? 0.0 : row.currentCost;
                    value += column == 7 ? previousCost : (column == 8 ? currentCost : currentCost - previousCost);
                }
            }
            const QString formula = lastRow > headerRow ? QString("SUM(%1:%2)").arg(PDFXlsxWorkbook::getCellReference(headerRow + 1, column), PDFXlsxWorkbook::getCellReference(lastRow, column)) : QStringLiteral("0");
            totalRow.push_back(Cell::createFormula(formula, value, PDFXlsxWorkbook::StyleBoldCurrency));
        }
        summaryRows.push_back(std::move(totalRow));

        Row estimateRow(size_t(7), Cell());
        estimateRow[0] = Cell::createText(PDFTranslationContext::tr("Estimate total (tax and markup included)"), PDFXlsxWorkbook::StyleBold);
        estimateRow.push_back(Cell::createNumber(comparison.previousTotalCost, PDFXlsxWorkbook::StyleBoldCurrency));
        estimateRow.push_back(Cell::createNumber(comparison.currentTotalCost, PDFXlsxWorkbook::StyleBoldCurrency));
        const int estimateRowIndex = int(summaryRows.size());
        estimateRow.push_back(Cell::createFormula(QString("%1-%2").arg(PDFXlsxWorkbook::getCellReference(estimateRowIndex, 8), PDFXlsxWorkbook::getCellReference(estimateRowIndex, 7)),
                                                  comparison.currentTotalCost - comparison.previousTotalCost, PDFXlsxWorkbook::StyleBoldCurrency));
        summaryRows.push_back(std::move(estimateRow));
    }
    workbook.addSheet(PDFTranslationContext::tr("Change Summary"), std::move(summaryRows), { 32, 12, 8, 14, 14, 14, 12, 16, 16, 16 }, headerRow + 1);

    // Changes of each sheet
    std::vector<Row> sheetRows;
    createRows(comparison.sheets, true, false, true, sheetRows);
    workbook.addSheet(PDFTranslationContext::tr("Changes by Sheet"), std::move(sheetRows), { 24, 32, 12, 8, 14, 14, 14, 12 }, 1);

    // Markups to review
    std::vector<Row> reviewRows;
    const std::vector<QStringList> reviewTable = createReviewTable(comparison.reviewMarkups);
    for (size_t i = 0; i < reviewTable.size(); ++i)
    {
        Row cells;
        for (const QString& text : reviewTable[i])
        {
            cells.push_back(Cell::createText(text, i == 0 ? PDFXlsxWorkbook::StyleBold : PDFXlsxWorkbook::StyleDefault));
        }
        reviewRows.push_back(std::move(cells));
    }
    workbook.addSheet(PDFTranslationContext::tr("Markups to Review"), std::move(reviewRows), { 24, 14, 28, 24, 40, 16 }, 1);

    return workbook;
}

bool PDFRevisionChanges::writePdfReport(const QString& fileName, const QString& title, const PDFRevisionComparison& comparison, QString* errorMessage)
{
    // QPdfWriter doesn't report the reason, why the file can't be written
    {
        QFile file(fileName);
        if (!file.open(QFile::WriteOnly | QFile::Truncate))
        {
            if (errorMessage)
            {
                *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
            }
            return false;
        }
    }

    QPdfWriter writer(fileName);
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), QPageLayout::Landscape, QMarginsF(12.7, 12.7, 12.7, 12.7), QPageLayout::Millimeter));
    writer.setResolution(300);
    writer.setTitle(PDFTranslationContext::tr("Change Order - %1").arg(title));
    writer.setCreator(QStringLiteral("PDF4QT"));

    QPainter painter;
    if (!painter.begin(&writer))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1'.").arg(fileName);
        }
        return false;
    }

    const QRectF pageRect(QPointF(0, 0), QSizeF(writer.width(), writer.height()));

    QFont titleFont(QStringLiteral("Helvetica"));
    titleFont.setPointSizeF(16);
    titleFont.setBold(true);
    QFont headingFont(QStringLiteral("Helvetica"));
    headingFont.setPointSizeF(12);
    headingFont.setBold(true);
    QFont textFont(QStringLiteral("Helvetica"));
    textFont.setPointSizeF(8);

    qreal y = pageRect.top();
    auto drawLine = [&](const QString& text, const QFont& font, qreal spaceAfter)
    {
        painter.setFont(font);
        const qreal height = QFontMetricsF(font, &writer).height();
        painter.drawText(QRectF(pageRect.left(), y, pageRect.width(), height), Qt::AlignLeft | Qt::AlignVCenter, text);
        y += height + spaceAfter;
    };
    auto startSection = [&](const QString& heading)
    {
        const qreal headingHeight = QFontMetricsF(headingFont, &writer).height() + QFontMetricsF(textFont, &writer).height() * 3;
        if (y + headingHeight > pageRect.bottom())
        {
            writer.newPage();
            y = pageRect.top();
        }
        drawLine(heading, headingFont, writer.resolution() * 0.03);
        painter.setFont(textFont);
    };

    const qreal gap = writer.resolution() * 0.12;
    drawLine(PDFTranslationContext::tr("Change Order - Takeoff Quantities"), titleFont, gap * 0.25);
    drawLine(title, textFont, 0);
    QString baselineText = PDFTranslationContext::tr("Compared with: %1").arg(comparison.baselineName);
    if (comparison.baselineDate.isValid())
    {
        baselineText += QString(" (%1)").arg(QLocale().toString(comparison.baselineDate, QLocale::ShortFormat));
    }
    drawLine(baselineText, textFont, 0);
    if (!comparison.revision.isEmpty())
    {
        drawLine(PDFTranslationContext::tr("Revision: %1, sheets replaced: %2, changed areas of the drawings: %3").arg(comparison.revision).arg(comparison.changedSheetCount).arg(comparison.changedAreaCount), textFont, 0);
    }
    drawLine(PDFTranslationContext::tr("Created %1, %2 of %3 items changed, markups in the changed areas: %4")
                 .arg(QLocale().toString(QDateTime::currentDateTime(), QLocale::ShortFormat))
                 .arg(comparison.getChangedCount())
                 .arg(comparison.totals.size())
                 .arg(comparison.reviewMarkups.size()), textFont, 0);
    if (comparison.priced)
    {
        drawLine(PDFTranslationContext::tr("Estimate total: %1 -> %2 (%3)")
                     .arg(PDFEstimator::formatCurrency(comparison.previousTotalCost),
                          PDFEstimator::formatCurrency(comparison.currentTotalCost),
                          PDFEstimator::formatCurrency(comparison.currentTotalCost - comparison.previousTotalCost)), textFont, 0);
    }
    y += gap;

    // Changed items first, then the unchanged items
    startSection(PDFTranslationContext::tr("Changed Items"));
    std::vector<qreal> weights = { 3.0, 1.0, 0.7, 1.0, 1.0, 1.0, 0.9 };
    if (comparison.priced)
    {
        weights.insert(weights.end(), { 1.2, 1.2, 1.2 });
    }
    std::vector<QStringList> changedTable = createTable(comparison.totals, false, comparison.priced, true);
    if (changedTable.size() == 1)
    {
        drawLine(PDFTranslationContext::tr("No quantity changed."), textFont, 0);
    }
    else
    {
        y = PDFMarkupsList::drawReportTable(&writer, &painter, changedTable, weights, y, pageRect);
    }
    y += gap;

    // Changes of each sheet
    const std::vector<QStringList> sheetTable = createTable(comparison.sheets, true, false, true);
    if (sheetTable.size() > 1)
    {
        startSection(PDFTranslationContext::tr("Changes by Sheet"));
        y = PDFMarkupsList::drawReportTable(&writer, &painter, sheetTable, { 2.0, 3.0, 1.0, 0.7, 1.0, 1.0, 1.0, 0.9 }, y, pageRect);
        y += gap;
    }

    // Markups to review
    if (!comparison.reviewMarkups.empty())
    {
        startSection(PDFTranslationContext::tr("Markups in Changed Areas (review)"));
        y = PDFMarkupsList::drawReportTable(&writer, &painter, createReviewTable(comparison.reviewMarkups), { 2.0, 1.0, 2.0, 1.6, 3.0, 1.2 }, y, pageRect);
        y += gap;
    }

    // Unchanged items
    std::vector<QStringList> unchangedTable;
    const std::vector<QStringList> allTable = createTable(comparison.totals, false, comparison.priced, false);
    unchangedTable.push_back(allTable.front());
    for (size_t i = 0; i < comparison.totals.size(); ++i)
    {
        if (!comparison.totals[i].isChanged())
        {
            unchangedTable.push_back(allTable[i + 1]);
        }
    }
    if (unchangedTable.size() > 1)
    {
        startSection(PDFTranslationContext::tr("Unchanged Items"));
        PDFMarkupsList::drawReportTable(&writer, &painter, unchangedTable, weights, y, pageRect);
    }

    if (!painter.end())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1'.").arg(fileName);
        }
        return false;
    }

    return true;
}

}   // namespace pdf
