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

#include "pdfreporttemplate.h"
#include "pdfpricelist.h"
#include "pdfspaces.h"
#include "pdfmarkupcolumns.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QLocale>
#include <QPainter>
#include <QSaveFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QPdfWriter>
#include <QPageLayout>
#include <QFontMetricsF>
#include <QJsonDocument>
#include <QStandardPaths>

#include <algorithm>
#include <map>
#include <numeric>

namespace pdf
{

/// Helper functions of the reports
class PDFReportGeneratorHelper
{
public:
    PDFReportGeneratorHelper() = delete;

    /// Row of the report with all columns of its kind (keyed by the column id)
    struct RowData
    {
        int lineGroupOrder = 0;     ///< Order of the group of PDFReportGrouping::Category
        QString lineGroup;          ///< Group of PDFReportGrouping::Category
        std::map<QString, PDFReportCell> cells;
    };

    /// Creates the rows of the kind for the markups
    static std::vector<RowData> createRows(PDFReportKind kind, const PDFMarkupsListItems& markups, const PDFEstimateLibrary& library);

    /// Returns the key of the markup of a grouping by the markups (empty = no group)
    static QString getGroupKey(const PDFMarkupsListItem& item, PDFReportGrouping grouping, const QString& property);

    /// Returns the name of the group of an empty key
    static QString getEmptyGroupName(PDFReportGrouping grouping, const QString& property);

    /// Returns the folder of a takeoff item path ("Site Lighting/Poles/SL1" -> "Site Lighting/Poles")
    static QString getFolder(const QString& path);

    /// Normalizes a name for a comparison (case and spaces ignored)
    static QString normalizeName(const QString& name);

    /// Returns the index of the column used for the values of the summary lines
    static int getSummaryValueColumn(const PDFReport& report);

    static QString stringFromKey(const QJsonObject& object, const char* key) { return object.value(QLatin1String(key)).toString(); }
};

QString PDFReportGeneratorHelper::getFolder(const QString& path)
{
    const int index = path.lastIndexOf(QChar('/'));
    return index > 0 ? path.left(index) : QString();
}

QString PDFReportGeneratorHelper::normalizeName(const QString& name)
{
    QString result = name.toCaseFolded();
    result.remove(QChar(' '));
    return result;
}

int PDFReportGeneratorHelper::getSummaryValueColumn(const PDFReport& report)
{
    // The last summed currency column (total), otherwise the last summed column
    for (int i = int(report.columns.size()) - 1; i >= 0; --i)
    {
        if (report.columns[i].summed && report.columns[i].type == PDFReportValueType::Currency)
        {
            return i;
        }
    }
    for (int i = int(report.columns.size()) - 1; i >= 0; --i)
    {
        if (report.columns[i].summed)
        {
            return i;
        }
    }
    return int(report.columns.size()) - 1;
}

QString PDFReportGeneratorHelper::getGroupKey(const PDFMarkupsListItem& item, PDFReportGrouping grouping, const QString& property)
{
    switch (grouping)
    {
        case PDFReportGrouping::Sheet:
            return item.sheet;
        case PDFReportGrouping::Space:
            return item.space;
        case PDFReportGrouping::Layer:
            return item.layer;
        case PDFReportGrouping::TakeoffFolder:
            return getFolder(item.takeoffItemPath);
        case PDFReportGrouping::Property:
            return PDFReportGenerator::getPropertyValue(item, property);
        default:
            break;
    }

    return QString();
}

QString PDFReportGeneratorHelper::getEmptyGroupName(PDFReportGrouping grouping, const QString& property)
{
    switch (grouping)
    {
        case PDFReportGrouping::Space:
            return PDFSpaces::getDisplayName(QString());
        case PDFReportGrouping::Layer:
            return PDFTranslationContext::tr("No layer");
        case PDFReportGrouping::TakeoffFolder:
            return PDFTranslationContext::tr("No folder");
        case PDFReportGrouping::Property:
            return PDFTranslationContext::tr("No %1").arg(property);
        default:
            break;
    }

    return QString();
}

std::vector<PDFReportGeneratorHelper::RowData> PDFReportGeneratorHelper::createRows(PDFReportKind kind, const PDFMarkupsListItems& markups, const PDFEstimateLibrary& library)
{
    std::vector<RowData> rows;

    switch (kind)
    {
        case PDFReportKind::Quantities:
        {
            for (const PDFMarkupsSummaryItem& summaryItem : PDFMarkupsList::summarize(markups))
            {
                RowData row;
                QString path;
                for (size_t index : summaryItem.markupIndices)
                {
                    if (index < markups.size() && !markups[index].takeoffItemPath.isEmpty())
                    {
                        path = markups[index].takeoffItemPath;
                        break;
                    }
                }

                row.cells["item"] = PDFReportCell::createText(summaryItem.label);
                row.cells["folder"] = PDFReportCell::createText(getFolder(path));
                row.cells["kind"] = PDFReportCell::createText(PDFMarkupsList::getKindName(summaryItem.kind));
                row.cells["count"] = PDFReportCell::createValue(summaryItem.count);
                if (summaryItem.hasLength)
                {
                    row.cells["length"] = PDFReportCell::createValue(summaryItem.length);
                    row.cells["lengthUnit"] = PDFReportCell::createText(summaryItem.lengthUnit);
                }
                if (summaryItem.hasArea)
                {
                    row.cells["area"] = PDFReportCell::createValue(summaryItem.area);
                    row.cells["areaUnit"] = PDFReportCell::createText(summaryItem.areaUnit);
                }
                row.cells["properties"] = PDFReportCell::createText(PDFMarkupsList::getPropertyTotalsText(summaryItem));
                rows.push_back(std::move(row));
            }
            break;
        }

        case PDFReportKind::MaterialList:
        {
            const PDFEstimate estimate = PDFEstimator::calculate(library, markups);
            for (const PDFEstimateItemTotal& total : estimate.getItemTotals())
            {
                RowData row;
                row.lineGroupOrder = int(total.category);
                row.lineGroup = PDFEstimator::getCategoryName(total.category);
                row.cells["item"] = PDFReportCell::createText(total.itemName);
                row.cells["category"] = PDFReportCell::createText(PDFEstimator::getCategoryName(total.category));
                row.cells["quantity"] = PDFReportCell::createValue(total.quantity);
                row.cells["unit"] = PDFReportCell::createText(total.unit);
                row.cells["unitCost"] = PDFReportCell::createValue(total.unitCost);
                row.cells["total"] = PDFReportCell::createValue(total.total);
                rows.push_back(std::move(row));
            }
            break;
        }

        case PDFReportKind::LaborSummary:
        {
            const PDFEstimate estimate = PDFEstimator::calculate(library, markups);
            for (const PDFEstimate::CrewTotal& total : estimate.getCrewTotals())
            {
                RowData row;
                row.cells["crew"] = PDFReportCell::createText(total.name);
                row.cells["hours"] = PDFReportCell::createValue(total.hours);
                row.cells["rate"] = PDFReportCell::createValue(total.rate);
                row.cells["total"] = PDFReportCell::createValue(total.total);
                rows.push_back(std::move(row));
            }
            break;
        }

        case PDFReportKind::Estimate:
        {
            const PDFEstimate estimate = PDFEstimator::calculate(library, markups);
            for (const PDFEstimateLine& line : estimate.lines)
            {
                RowData row;
                row.cells["takeoffItem"] = PDFReportCell::createText(line.takeoffLabel);
                row.cells["takeoffQuantity"] = PDFReportCell::createValue(line.takeoffQuantity);
                row.cells["takeoffUnit"] = PDFReportCell::createText(line.takeoffUnit);
                row.cells["assembly"] = PDFReportCell::createText(line.assemblyName);
                row.cells["note"] = PDFReportCell::createText(line.note);

                if (line.priced)
                {
                    row.lineGroupOrder = int(line.category);
                    row.lineGroup = PDFEstimator::getCategoryName(line.category);
                    row.cells["costItem"] = PDFReportCell::createText(line.itemName);
                    row.cells["category"] = PDFReportCell::createText(PDFEstimator::getCategoryName(line.category));
                    row.cells["quantity"] = PDFReportCell::createValue(line.quantity);
                    row.cells["unit"] = PDFReportCell::createText(line.unit);
                    row.cells["unitCost"] = PDFReportCell::createValue(line.unitCost);
                    row.cells["total"] = PDFReportCell::createValue(line.total);
                    if (line.laborHours > 0.0)
                    {
                        row.cells["laborHours"] = PDFReportCell::createValue(line.laborHours);
                    }
                }
                else
                {
                    row.lineGroupOrder = int(PDFCostCategory::LastCategory);
                    row.lineGroup = PDFTranslationContext::tr("Not priced");
                }
                rows.push_back(std::move(row));
            }
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }

    return rows;
}

QJsonObject PDFReportCompany::toJson() const
{
    QJsonObject object;
    object["name"] = name;
    object["address"] = address;
    if (!logo.isEmpty())
    {
        object["logo"] = QString::fromLatin1(logo.toBase64());
    }
    return object;
}

PDFReportCompany PDFReportCompany::fromJson(const QJsonObject& object)
{
    PDFReportCompany company;
    company.name = PDFReportGeneratorHelper::stringFromKey(object, "name");
    company.address = PDFReportGeneratorHelper::stringFromKey(object, "address");
    company.logo = QByteArray::fromBase64(PDFReportGeneratorHelper::stringFromKey(object, "logo").toLatin1());
    return company;
}

std::vector<std::pair<QString, QString>> PDFReportJob::getFields() const
{
    std::vector<std::pair<QString, QString>> fields;
    auto add = [&fields](const QString& title, const QString& value)
    {
        if (!value.trimmed().isEmpty())
        {
            fields.emplace_back(title, value.trimmed());
        }
    };

    add(PDFTranslationContext::tr("Job"), name);
    add(PDFTranslationContext::tr("Job No."), number);
    add(PDFTranslationContext::tr("Client"), client);
    add(PDFTranslationContext::tr("Location"), location);
    add(PDFTranslationContext::tr("Prepared By"), preparedBy);
    add(PDFTranslationContext::tr("Notes"), notes);
    return fields;
}

QJsonObject PDFReportJob::toJson() const
{
    QJsonObject object;
    object["name"] = name;
    object["number"] = number;
    object["client"] = client;
    object["location"] = location;
    object["preparedBy"] = preparedBy;
    object["notes"] = notes;
    return object;
}

PDFReportJob PDFReportJob::fromJson(const QJsonObject& object)
{
    PDFReportJob job;
    job.name = PDFReportGeneratorHelper::stringFromKey(object, "name");
    job.number = PDFReportGeneratorHelper::stringFromKey(object, "number");
    job.client = PDFReportGeneratorHelper::stringFromKey(object, "client");
    job.location = PDFReportGeneratorHelper::stringFromKey(object, "location");
    job.preparedBy = PDFReportGeneratorHelper::stringFromKey(object, "preparedBy");
    job.notes = PDFReportGeneratorHelper::stringFromKey(object, "notes");
    return job;
}

QJsonObject PDFReportTemplate::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    if (!title.isEmpty())
    {
        object["title"] = title;
    }
    object["kind"] = PDFReportGenerator::getKindKey(kind);
    object["grouping"] = PDFReportGenerator::getGroupingKey(grouping);
    if (!groupProperty.isEmpty())
    {
        object["groupProperty"] = groupProperty;
    }
    object["columns"] = QJsonArray::fromStringList(columns);
    object["subtotals"] = subtotals;
    object["landscape"] = landscape;
    return object;
}

PDFReportTemplate PDFReportTemplate::fromJson(const QJsonObject& object)
{
    PDFReportTemplate result;
    result.id = PDFReportGeneratorHelper::stringFromKey(object, "id");
    result.name = PDFReportGeneratorHelper::stringFromKey(object, "name");
    result.title = PDFReportGeneratorHelper::stringFromKey(object, "title");
    result.kind = PDFReportGenerator::getKindFromKey(PDFReportGeneratorHelper::stringFromKey(object, "kind"));
    result.grouping = PDFReportGenerator::getGroupingFromKey(PDFReportGeneratorHelper::stringFromKey(object, "grouping"));
    result.groupProperty = PDFReportGeneratorHelper::stringFromKey(object, "groupProperty");
    for (const QJsonValue& value : object.value("columns").toArray())
    {
        if (value.isString())
        {
            result.columns << value.toString();
        }
    }
    result.subtotals = object.value("subtotals").toBool(true);
    result.landscape = object.value("landscape").toBool(true);

    // A grouping the kind doesn't have (category of a quantity report)
    const std::vector<PDFReportGrouping> groupings = PDFReportGenerator::getAvailableGroupings(result.kind);
    if (std::find(groupings.cbegin(), groupings.cend(), result.grouping) == groupings.cend())
    {
        result.grouping = PDFReportGrouping::None;
    }

    return result;
}

const PDFReportTemplate* PDFReportTemplateLibrary::findTemplate(const QString& id) const
{
    auto it = std::find_if(templates.cbegin(), templates.cend(), [&id](const PDFReportTemplate& reportTemplate) { return reportTemplate.id == id; });
    return it != templates.cend() ? &*it : nullptr;
}

QByteArray PDFReportTemplateLibrary::toJson() const
{
    QJsonArray templatesArray;
    for (const PDFReportTemplate& reportTemplate : templates)
    {
        templatesArray.append(reportTemplate.toJson());
    }

    QJsonObject object;
    object["version"] = 1;
    object["templates"] = templatesArray;
    object["company"] = company.toJson();
    object["job"] = job.toJson();
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFReportTemplateLibrary PDFReportTemplateLibrary::fromJson(const QByteArray& data, bool* ok)
{
    PDFReportTemplateLibrary library;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
    {
        if (ok)
        {
            *ok = false;
        }
        return library;
    }

    const QJsonObject object = document.object();
    for (const QJsonValue& value : object.value("templates").toArray())
    {
        if (!value.isObject())
        {
            continue;
        }

        PDFReportTemplate reportTemplate = PDFReportTemplate::fromJson(value.toObject());
        if (reportTemplate.id.isEmpty() || reportTemplate.name.isEmpty() || library.findTemplate(reportTemplate.id))
        {
            continue;
        }
        library.templates.push_back(std::move(reportTemplate));
    }
    library.company = PDFReportCompany::fromJson(object.value("company").toObject());
    library.job = PDFReportJob::fromJson(object.value("job").toObject());

    if (ok)
    {
        *ok = true;
    }
    return library;
}

QString PDFReportTemplateLibrary::getDefaultFileName()
{
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("report-templates.json"));
}

PDFReportTemplateLibrary PDFReportTemplateLibrary::load(const QString& fileName)
{
    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (!file.open(QFile::ReadOnly))
    {
        PDFReportTemplateLibrary library;
        library.templates = createBuiltInTemplates();
        return library;
    }

    return fromJson(file.readAll());
}

bool PDFReportTemplateLibrary::save(const PDFReportTemplateLibrary& library, const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    QDir().mkpath(QFileInfo(effectiveFileName).absolutePath());

    QSaveFile file(effectiveFileName);
    if (!file.open(QFile::WriteOnly))
    {
        return false;
    }

    file.write(library.toJson());
    return file.commit();
}

std::vector<PDFReportTemplate> PDFReportTemplateLibrary::createBuiltInTemplates()
{
    std::vector<PDFReportTemplate> result;

    auto add = [&result](const char* id, const QString& name, PDFReportKind kind, PDFReportGrouping grouping, const QString& property, bool landscape)
    {
        PDFReportTemplate reportTemplate;
        reportTemplate.id = QString::fromLatin1(id);
        reportTemplate.name = name;
        reportTemplate.kind = kind;
        reportTemplate.grouping = grouping;
        reportTemplate.groupProperty = property;
        reportTemplate.columns = PDFReportGenerator::getDefaultColumns(kind);
        reportTemplate.landscape = landscape;
        result.push_back(std::move(reportTemplate));
    };

    add("material-by-category", PDFTranslationContext::tr("Material List by Category"), PDFReportKind::MaterialList, PDFReportGrouping::Category, QString(), false);
    add("labor-summary", PDFTranslationContext::tr("Labor Summary"), PDFReportKind::LaborSummary, PDFReportGrouping::None, QString(), false);
    add("quantities-by-sheet", PDFTranslationContext::tr("Quantities by Sheet"), PDFReportKind::Quantities, PDFReportGrouping::Sheet, QString(), false);
    add("quantities-by-space", PDFTranslationContext::tr("Quantities by Space"), PDFReportKind::Quantities, PDFReportGrouping::Space, QString(), false);
    add("quantities-by-phase", PDFTranslationContext::tr("Quantities by Phase"), PDFReportKind::Quantities, PDFReportGrouping::Property, PDFTranslationContext::tr("Phase"), false);
    add("estimate", PDFTranslationContext::tr("Estimate"), PDFReportKind::Estimate, PDFReportGrouping::None, QString(), true);
    return result;
}

QString PDFReport::getTotalLabel() const
{
    return summaryLines.empty() ? PDFTranslationContext::tr("Total") : PDFTranslationContext::tr("Subtotal");
}

bool PDFReport::hasTotals() const
{
    return std::any_of(columns.cbegin(), columns.cend(), [](const PDFReportColumn& column) { return column.summed; });
}

size_t PDFReport::getRowCount() const
{
    size_t count = 0;
    for (const PDFReportGroup& group : groups)
    {
        count += group.rows.size();
    }
    return count;
}

std::vector<PDFReportColumn> PDFReportGenerator::getAvailableColumns(PDFReportKind kind)
{
    using Type = PDFReportValueType;
    auto column = [](const char* id, const QString& title, Type type, bool summed, qreal weight)
    {
        return PDFReportColumn{ QString::fromLatin1(id), title, type, summed, weight };
    };

    switch (kind)
    {
        case PDFReportKind::Quantities:
            return { column("item", PDFTranslationContext::tr("Item"), Type::Text, false, 3.0),
                     column("folder", PDFTranslationContext::tr("Folder"), Type::Text, false, 2.0),
                     column("kind", PDFTranslationContext::tr("Type"), Type::Text, false, 1.2),
                     column("count", PDFTranslationContext::tr("Count"), Type::Integer, false, 1.0),
                     column("length", PDFTranslationContext::tr("Length"), Type::Number, false, 1.2),
                     column("lengthUnit", PDFTranslationContext::tr("Unit"), Type::Text, false, 0.8),
                     column("area", PDFTranslationContext::tr("Area"), Type::Number, false, 1.2),
                     column("areaUnit", PDFTranslationContext::tr("Unit"), Type::Text, false, 0.8),
                     column("properties", PDFTranslationContext::tr("Properties"), Type::Text, false, 2.5) };

        case PDFReportKind::MaterialList:
            return { column("item", PDFTranslationContext::tr("Item"), Type::Text, false, 3.5),
                     column("category", PDFTranslationContext::tr("Category"), Type::Text, false, 1.4),
                     column("quantity", PDFTranslationContext::tr("Quantity"), Type::Number, false, 1.2),
                     column("unit", PDFTranslationContext::tr("Unit"), Type::Text, false, 0.8),
                     column("unitCost", PDFTranslationContext::tr("Unit Cost"), Type::Currency, false, 1.3),
                     column("total", PDFTranslationContext::tr("Total"), Type::Currency, true, 1.4) };

        case PDFReportKind::LaborSummary:
            return { column("crew", PDFTranslationContext::tr("Crew / Labor Item"), Type::Text, false, 3.5),
                     column("hours", PDFTranslationContext::tr("Hours"), Type::Number, true, 1.2),
                     column("rate", PDFTranslationContext::tr("Rate"), Type::Currency, false, 1.2),
                     column("total", PDFTranslationContext::tr("Total"), Type::Currency, true, 1.4) };

        case PDFReportKind::Estimate:
            return { column("takeoffItem", PDFTranslationContext::tr("Takeoff Item"), Type::Text, false, 2.4),
                     column("takeoffQuantity", PDFTranslationContext::tr("Takeoff Qty"), Type::Number, false, 1.1),
                     column("takeoffUnit", PDFTranslationContext::tr("Takeoff Unit"), Type::Text, false, 0.9),
                     column("assembly", PDFTranslationContext::tr("Assembly"), Type::Text, false, 2.0),
                     column("costItem", PDFTranslationContext::tr("Cost Item"), Type::Text, false, 2.4),
                     column("category", PDFTranslationContext::tr("Category"), Type::Text, false, 1.2),
                     column("quantity", PDFTranslationContext::tr("Quantity"), Type::Number, false, 1.1),
                     column("unit", PDFTranslationContext::tr("Unit"), Type::Text, false, 0.8),
                     column("unitCost", PDFTranslationContext::tr("Unit Cost"), Type::Currency, false, 1.2),
                     column("laborHours", PDFTranslationContext::tr("Labor Hours"), Type::Number, true, 1.1),
                     column("total", PDFTranslationContext::tr("Total"), Type::Currency, true, 1.3),
                     column("note", PDFTranslationContext::tr("Note"), Type::Text, false, 2.0) };

        default:
            Q_ASSERT(false);
            break;
    }

    return { };
}

QStringList PDFReportGenerator::getDefaultColumns(PDFReportKind kind)
{
    switch (kind)
    {
        case PDFReportKind::Quantities:
            return { "item", "count", "length", "lengthUnit", "area", "areaUnit" };
        case PDFReportKind::MaterialList:
            return { "item", "quantity", "unit", "unitCost", "total" };
        case PDFReportKind::LaborSummary:
            return { "crew", "hours", "rate", "total" };
        case PDFReportKind::Estimate:
            return { "takeoffItem", "takeoffQuantity", "takeoffUnit", "costItem", "quantity", "unit", "unitCost", "total" };
        default:
            Q_ASSERT(false);
            break;
    }

    return { };
}

std::vector<PDFReportGrouping> PDFReportGenerator::getAvailableGroupings(PDFReportKind kind)
{
    std::vector<PDFReportGrouping> groupings = { PDFReportGrouping::None, PDFReportGrouping::Sheet, PDFReportGrouping::Space,
                                                 PDFReportGrouping::Layer, PDFReportGrouping::TakeoffFolder, PDFReportGrouping::Property };
    if (kind == PDFReportKind::MaterialList || kind == PDFReportKind::Estimate)
    {
        groupings.push_back(PDFReportGrouping::Category);
    }
    return groupings;
}

QString PDFReportGenerator::getKindName(PDFReportKind kind)
{
    switch (kind)
    {
        case PDFReportKind::Quantities:
            return PDFTranslationContext::tr("Quantities");
        case PDFReportKind::MaterialList:
            return PDFTranslationContext::tr("Material List");
        case PDFReportKind::LaborSummary:
            return PDFTranslationContext::tr("Labor Summary");
        case PDFReportKind::Estimate:
            return PDFTranslationContext::tr("Estimate");
        default:
            Q_ASSERT(false);
            break;
    }
    return QString();
}

QString PDFReportGenerator::getGroupingName(PDFReportGrouping grouping)
{
    switch (grouping)
    {
        case PDFReportGrouping::None:
            return PDFTranslationContext::tr("None");
        case PDFReportGrouping::Sheet:
            return PDFTranslationContext::tr("Sheet");
        case PDFReportGrouping::Space:
            return PDFTranslationContext::tr("Space");
        case PDFReportGrouping::Layer:
            return PDFTranslationContext::tr("Layer");
        case PDFReportGrouping::TakeoffFolder:
            return PDFTranslationContext::tr("Takeoff Folder");
        case PDFReportGrouping::Property:
            return PDFTranslationContext::tr("Property (Phase, Building...)");
        case PDFReportGrouping::Category:
            return PDFTranslationContext::tr("Cost Category");
        default:
            Q_ASSERT(false);
            break;
    }
    return QString();
}

QString PDFReportGenerator::getKindKey(PDFReportKind kind)
{
    switch (kind)
    {
        case PDFReportKind::MaterialList:
            return QStringLiteral("material");
        case PDFReportKind::LaborSummary:
            return QStringLiteral("labor");
        case PDFReportKind::Estimate:
            return QStringLiteral("estimate");
        default:
            return QStringLiteral("quantities");
    }
}

PDFReportKind PDFReportGenerator::getKindFromKey(const QString& key)
{
    for (int i = 0; i < int(PDFReportKind::LastKind); ++i)
    {
        if (getKindKey(PDFReportKind(i)) == key)
        {
            return PDFReportKind(i);
        }
    }
    return PDFReportKind::Quantities;
}

QString PDFReportGenerator::getGroupingKey(PDFReportGrouping grouping)
{
    switch (grouping)
    {
        case PDFReportGrouping::Sheet:
            return QStringLiteral("sheet");
        case PDFReportGrouping::Space:
            return QStringLiteral("space");
        case PDFReportGrouping::Layer:
            return QStringLiteral("layer");
        case PDFReportGrouping::TakeoffFolder:
            return QStringLiteral("folder");
        case PDFReportGrouping::Property:
            return QStringLiteral("property");
        case PDFReportGrouping::Category:
            return QStringLiteral("category");
        default:
            return QStringLiteral("none");
    }
}

PDFReportGrouping PDFReportGenerator::getGroupingFromKey(const QString& key)
{
    for (int i = 0; i < int(PDFReportGrouping::LastGrouping); ++i)
    {
        if (getGroupingKey(PDFReportGrouping(i)) == key)
        {
            return PDFReportGrouping(i);
        }
    }
    return PDFReportGrouping::None;
}

QString PDFReportGenerator::getPropertyValue(const PDFMarkupsListItem& item, const QString& property)
{
    const QString key = PDFReportGeneratorHelper::normalizeName(property);
    if (key.isEmpty())
    {
        return QString();
    }

    auto findValue = [&key](const PDFTakeoffPropertyList& properties, QString& value)
    {
        for (const PDFTakeoffProperty& takeoffProperty : properties)
        {
            if (PDFReportGeneratorHelper::normalizeName(takeoffProperty.name) == key)
            {
                value = takeoffProperty.isFormula() ? QString() : takeoffProperty.value.trimmed();
                return true;
            }
        }
        return false;
    };

    QString value;
    if (findValue(item.takeoffInputs, value) && !value.isEmpty())
    {
        return value;
    }
    if (findValue(item.takeoffProperties, value) && !value.isEmpty())
    {
        return value;
    }

    // Custom column of the markups list (Bluebeam columns too)
    if (item.columns)
    {
        for (size_t i = 0; i < item.columns->size() && i < item.columnValues.size(); ++i)
        {
            if (PDFReportGeneratorHelper::normalizeName((*item.columns)[i].name) == key && item.columnValues[i].applies)
            {
                return item.columnValues[i].text.trimmed();
            }
        }
    }

    return QString();
}

PDFReport PDFReportGenerator::create(const PDFReportTemplate& reportTemplate,
                                     const PDFReportCompany& company,
                                     const PDFReportJob& job,
                                     const PDFMarkupsListItems& markups,
                                     const PDFEstimateLibrary& library,
                                     const QString& documentTitle)
{
    PDFReport report;
    report.title = reportTemplate.getTitle();
    report.company = company;
    report.job = job;
    if (!report.job.date.isValid())
    {
        report.job.date = QDate::currentDate();
    }
    report.documentTitle = documentTitle;
    report.landscape = reportTemplate.landscape;
    report.subtotals = reportTemplate.subtotals;

    // Columns of the template in their order (unknown columns skipped)
    const std::vector<PDFReportColumn> availableColumns = getAvailableColumns(reportTemplate.kind);
    QStringList columnIds = reportTemplate.columns;
    columnIds.removeDuplicates();
    for (const QString& id : columnIds)
    {
        auto it = std::find_if(availableColumns.cbegin(), availableColumns.cend(), [&id](const PDFReportColumn& column) { return column.id == id; });
        if (it != availableColumns.cend())
        {
            report.columns.push_back(*it);
        }
    }
    if (report.columns.empty())
    {
        for (const QString& id : getDefaultColumns(reportTemplate.kind))
        {
            auto it = std::find_if(availableColumns.cbegin(), availableColumns.cend(), [&id](const PDFReportColumn& column) { return column.id == id; });
            report.columns.push_back(*it);
        }
    }

    PDFReportGrouping grouping = reportTemplate.grouping;
    const std::vector<PDFReportGrouping> groupings = getAvailableGroupings(reportTemplate.kind);
    if (std::find(groupings.cbegin(), groupings.cend(), grouping) == groupings.cend() ||
        (grouping == PDFReportGrouping::Property && reportTemplate.groupProperty.trimmed().isEmpty()))
    {
        grouping = PDFReportGrouping::None;
    }

    if (grouping != PDFReportGrouping::None)
    {
        report.groupingTitle = grouping == PDFReportGrouping::Property ? reportTemplate.groupProperty.trimmed() : getGroupingName(grouping);
    }

    auto addGroup = [&report](const QString& name, const std::vector<PDFReportGeneratorHelper::RowData>& rows)
    {
        if (rows.empty())
        {
            return;
        }

        PDFReportGroup group;
        group.name = name;
        for (const PDFReportGeneratorHelper::RowData& rowData : rows)
        {
            PDFReportRow row;
            for (const PDFReportColumn& column : report.columns)
            {
                auto it = rowData.cells.find(column.id);
                row.push_back(it != rowData.cells.cend() ? it->second : PDFReportCell());
            }
            group.rows.push_back(std::move(row));
        }
        report.groups.push_back(std::move(group));
    };

    switch (grouping)
    {
        case PDFReportGrouping::None:
            addGroup(QString(), PDFReportGeneratorHelper::createRows(reportTemplate.kind, markups, library));
            break;

        case PDFReportGrouping::Category:
        {
            std::vector<PDFReportGeneratorHelper::RowData> rows = PDFReportGeneratorHelper::createRows(reportTemplate.kind, markups, library);
            std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right) { return left.lineGroupOrder < right.lineGroupOrder; });

            auto it = rows.cbegin();
            while (it != rows.cend())
            {
                auto groupEnd = std::find_if(it, rows.cend(), [it](const auto& row) { return row.lineGroupOrder != it->lineGroupOrder; });
                addGroup(it->lineGroup, std::vector<PDFReportGeneratorHelper::RowData>(it, groupEnd));
                it = groupEnd;
            }
            break;
        }

        default:
        {
            // Markups of each group are summarized and priced separately
            struct MarkupGroup
            {
                QString key;
                PDFInteger firstPage = 0;
                PDFMarkupsListItems markups;
            };
            std::vector<MarkupGroup> markupGroups;
            for (const PDFMarkupsListItem& item : markups)
            {
                const QString key = PDFReportGeneratorHelper::getGroupKey(item, grouping, reportTemplate.groupProperty);
                auto it = std::find_if(markupGroups.begin(), markupGroups.end(), [&key](const MarkupGroup& group) { return group.key == key; });
                if (it == markupGroups.end())
                {
                    markupGroups.push_back(MarkupGroup{ key, item.pageIndex, { } });
                    it = std::prev(markupGroups.end());
                }
                it->firstPage = qMin(it->firstPage, item.pageIndex);
                it->markups.push_back(item);
            }

            std::stable_sort(markupGroups.begin(), markupGroups.end(), [grouping](const MarkupGroup& left, const MarkupGroup& right)
            {
                // Markups without a group are the last
                if (left.key.isEmpty() != right.key.isEmpty())
                {
                    return right.key.isEmpty();
                }
                if (grouping == PDFReportGrouping::Sheet && left.firstPage != right.firstPage)
                {
                    return left.firstPage < right.firstPage;
                }
                return PDFStringUtils::isNaturallyLess(left.key, right.key);
            });

            for (const MarkupGroup& markupGroup : markupGroups)
            {
                const QString name = markupGroup.key.isEmpty() ? PDFReportGeneratorHelper::getEmptyGroupName(grouping, report.groupingTitle) : markupGroup.key;
                addGroup(name, PDFReportGeneratorHelper::createRows(reportTemplate.kind, markupGroup.markups, library));
            }
            break;
        }
    }

    // Subtotals and totals of the summed columns
    report.totals.assign(report.columns.size(), qQNaN());
    for (PDFReportGroup& group : report.groups)
    {
        group.subtotals.assign(report.columns.size(), qQNaN());
        for (size_t i = 0; i < report.columns.size(); ++i)
        {
            if (!report.columns[i].summed)
            {
                continue;
            }

            PDFReal sum = 0.0;
            for (const PDFReportRow& row : group.rows)
            {
                if (row[i].hasValue())
                {
                    sum += row[i].value;
                }
            }
            group.subtotals[i] = sum;
            report.totals[i] = (std::isnan(report.totals[i]) ? 0.0 : report.totals[i]) + sum;
        }
    }
    for (size_t i = 0; i < report.columns.size(); ++i)
    {
        if (report.columns[i].summed && std::isnan(report.totals[i]))
        {
            report.totals[i] = 0.0;
        }
    }

    // Tax and markup of the estimate, unpriced rows
    if (reportTemplate.kind != PDFReportKind::Quantities)
    {
        const PDFEstimate estimate = PDFEstimator::calculate(library, markups);
        if (reportTemplate.kind == PDFReportKind::Estimate)
        {
            // The total row of the table is the subtotal of the estimate
            if (estimate.tax != 0.0)
            {
                report.summaryLines.emplace_back(PDFTranslationContext::tr("Material tax (%1 %)").arg(PDFEstimator::formatPercent(estimate.materialTaxPercent)), estimate.tax);
            }
            if (estimate.markup != 0.0)
            {
                report.summaryLines.emplace_back(PDFTranslationContext::tr("Overhead and profit (%1 %)").arg(PDFEstimator::formatPercent(estimate.markupPercent)), estimate.markup);
            }
            report.summaryLines.emplace_back(PDFTranslationContext::tr("Total"), estimate.total);
        }
        if (reportTemplate.kind == PDFReportKind::LaborSummary && !qFuzzyCompare(estimate.laborMultiplier, 1.0))
        {
            report.notes << PDFTranslationContext::tr("Labor factors of the whole job: x %1").arg(PDFMarkupsList::formatValue(estimate.laborMultiplier));
        }
        if (estimate.unpricedCount > 0)
        {
            report.notes << PDFTranslationContext::tr("%n takeoff row(s) have no price in the price library.", nullptr, estimate.unpricedCount);
        }
        if (estimate.formulaErrorCount > 0)
        {
            report.notes << PDFTranslationContext::tr("The quantity formula of %n line(s) failed, so their quantities and costs are missing or too small.", nullptr, estimate.formulaErrorCount);
        }
    }

    return report;
}

QString PDFReportGenerator::formatValue(PDFReal value, const PDFReportColumn& column)
{
    if (std::isnan(value))
    {
        return QString();
    }

    switch (column.type)
    {
        case PDFReportValueType::Integer:
            return QLocale().toString(qRound64(value));
        case PDFReportValueType::Currency:
            // Prices of one unit are not summed, they can have fractions of a cent
            return column.summed ? PDFEstimator::formatCurrency(value) : PDFPriceListImport::formatUnitCost(value);
        case PDFReportValueType::Number:
            return PDFMarkupsList::formatValue(value);
        default:
            break;
    }

    return PDFMarkupsList::formatValue(value);
}

QString PDFReportGenerator::formatCell(const PDFReportCell& cell, const PDFReportColumn& column)
{
    return column.isNumeric() ? formatValue(cell.value, column) : cell.text;
}

std::vector<QStringList> PDFReportGenerator::createTable(const PDFReport& report)
{
    std::vector<QStringList> table;

    QStringList header;
    for (const PDFReportColumn& column : report.columns)
    {
        header << column.title;
    }
    table.push_back(header);

    const int columnCount = int(report.columns.size());
    auto createTotalRow = [&report, columnCount](const QString& label, const std::vector<PDFReal>& values)
    {
        QStringList row;
        for (int i = 0; i < columnCount; ++i)
        {
            row << (std::isnan(values[i]) ? QString() : formatValue(values[i], report.columns[i]));
        }
        if (!report.columns.front().summed)
        {
            row[0] = label;
        }
        return row;
    };

    for (const PDFReportGroup& group : report.groups)
    {
        if (report.isGrouped())
        {
            table.push_back(QStringList() << QString("%1: %2").arg(report.groupingTitle, group.name));
        }

        for (const PDFReportRow& row : group.rows)
        {
            QStringList rowTexts;
            for (int i = 0; i < columnCount; ++i)
            {
                rowTexts << formatCell(row[i], report.columns[i]);
            }
            table.push_back(rowTexts);
        }

        if (report.isGrouped() && report.subtotals && report.hasTotals())
        {
            table.push_back(createTotalRow(PDFTranslationContext::tr("Subtotal - %1").arg(group.name), group.subtotals));
        }
    }

    if (report.hasTotals())
    {
        table.push_back(createTotalRow(report.getTotalLabel(), report.totals));
    }

    const int valueColumn = PDFReportGeneratorHelper::getSummaryValueColumn(report);
    for (const auto& [label, value] : report.summaryLines)
    {
        QStringList row;
        for (int i = 0; i < columnCount; ++i)
        {
            row << QString();
        }
        row[0] = label;
        if (valueColumn > 0)
        {
            row[valueColumn] = PDFEstimator::formatCurrency(value);
        }
        else
        {
            row << PDFEstimator::formatCurrency(value);
        }
        table.push_back(row);
    }

    for (const QString& note : report.notes)
    {
        table.push_back(QStringList() << note);
    }

    return table;
}

PDFXlsxWorkbook PDFReportGenerator::createWorkbook(const PDFReport& report)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    std::vector<Row> rows;

    // Header of the company and of the job
    if (!report.company.name.isEmpty())
    {
        rows.push_back({ Cell::createText(report.company.name, PDFXlsxWorkbook::StyleBold) });
    }
    for (const QString& line : report.company.address.split(QChar('\n'), Qt::SkipEmptyParts))
    {
        rows.push_back({ Cell::createText(line.trimmed()) });
    }
    if (!rows.empty())
    {
        rows.push_back({ });
    }

    rows.push_back({ Cell::createText(report.title, PDFXlsxWorkbook::StyleTitle) });
    for (const auto& [title, value] : report.job.getFields())
    {
        rows.push_back({ Cell::createText(title, PDFXlsxWorkbook::StyleBold), Cell::createText(value) });
    }
    if (!report.documentTitle.isEmpty())
    {
        rows.push_back({ Cell::createText(PDFTranslationContext::tr("Drawings"), PDFXlsxWorkbook::StyleBold), Cell::createText(report.documentTitle) });
    }
    rows.push_back({ Cell::createText(PDFTranslationContext::tr("Date"), PDFXlsxWorkbook::StyleBold), Cell::createText(QLocale().toString(report.job.date, QLocale::ShortFormat)) });
    rows.push_back({ });

    // Table
    Row header;
    std::vector<int> columnWidths;
    for (const PDFReportColumn& column : report.columns)
    {
        header.push_back(Cell::createText(column.title, PDFXlsxWorkbook::StyleBold));
        columnWidths.push_back(qMax(8, qRound(column.weight * 10.0)));
    }
    rows.push_back(header);
    const int frozenRows = int(rows.size());
    const int firstDataRow = int(rows.size());     // zero based index of the first row after the header

    auto getStyle = [](const PDFReportColumn& column, bool bold)
    {
        switch (column.type)
        {
            case PDFReportValueType::Integer:
                return bold ? int(PDFXlsxWorkbook::StyleBoldNumber) : int(PDFXlsxWorkbook::StyleInteger);
            case PDFReportValueType::Currency:
                if (!column.summed && !bold)
                {
                    return int(PDFXlsxWorkbook::StyleUnitPrice);
                }
                return bold ? int(PDFXlsxWorkbook::StyleBoldCurrency) : int(PDFXlsxWorkbook::StyleCurrency);
            case PDFReportValueType::Number:
                return bold ? int(PDFXlsxWorkbook::StyleBoldNumber) : int(PDFXlsxWorkbook::StyleNumber);
            default:
                return bold ? int(PDFXlsxWorkbook::StyleBold) : int(PDFXlsxWorkbook::StyleDefault);
        }
    };

    // Totals use SUBTOTAL(9, ...), which skips the subtotals of the groups in its range
    auto createTotalRow = [&](const QString& label, const std::vector<PDFReal>& values, int firstRow, int lastRow)
    {
        Row row;
        for (size_t i = 0; i < report.columns.size(); ++i)
        {
            const PDFReportColumn& column = report.columns[i];
            if (column.summed)
            {
                const QString formula = QString("SUBTOTAL(9,%1:%2)").arg(PDFXlsxWorkbook::getCellReference(firstRow, int(i)), PDFXlsxWorkbook::getCellReference(qMax(firstRow, lastRow), int(i)));
                row.push_back(Cell::createFormula(formula, values[i], getStyle(column, true)));
            }
            else if (i == 0)
            {
                row.push_back(Cell::createText(label, PDFXlsxWorkbook::StyleBold));
            }
            else
            {
                row.push_back(Cell());
            }
        }
        return row;
    };

    for (const PDFReportGroup& group : report.groups)
    {
        if (report.isGrouped())
        {
            rows.push_back({ Cell::createText(QString("%1: %2").arg(report.groupingTitle, group.name), PDFXlsxWorkbook::StyleBold) });
        }

        const int firstGroupRow = int(rows.size());
        for (const PDFReportRow& reportRow : group.rows)
        {
            Row row;
            for (size_t i = 0; i < report.columns.size(); ++i)
            {
                const PDFReportColumn& column = report.columns[i];
                const PDFReportCell& cell = reportRow[i];
                if (column.isNumeric())
                {
                    row.push_back(cell.hasValue() ? Cell::createNumber(cell.value, getStyle(column, false)) : Cell());
                }
                else
                {
                    row.push_back(Cell::createText(cell.text));
                }
            }
            rows.push_back(std::move(row));
        }

        if (report.isGrouped() && report.subtotals && report.hasTotals())
        {
            Row subtotalRow = createTotalRow(PDFTranslationContext::tr("Subtotal - %1").arg(group.name), group.subtotals, firstGroupRow, int(rows.size()) - 1);
            rows.push_back(std::move(subtotalRow));
        }
    }

    int totalRowIndex = -1;
    if (report.hasTotals())
    {
        Row totalRow = createTotalRow(report.getTotalLabel(), report.totals, firstDataRow, int(rows.size()) - 1);
        totalRowIndex = int(rows.size());
        rows.push_back(std::move(totalRow));
    }
    // Tax, markup and total of the estimate (the total is the sum of the lines above it)
    if (!report.summaryLines.empty())
    {
        rows.push_back({ });
        const int valueColumn = qMax(1, PDFReportGeneratorHelper::getSummaryValueColumn(report));
        const int firstSummaryRow = int(rows.size());

        // The total is a formula only when the table shows, what it is the sum of. Without
        // the column Total the value column can be a different one (labor hours).
        PDFReal expectedTotal = valueColumn < int(report.totals.size()) ? report.totals[valueColumn] : 0.0;
        for (size_t i = 0; i + 1 < report.summaryLines.size(); ++i)
        {
            expectedTotal += report.summaryLines[i].second;
        }
        const bool isTotalInTable = qAbs(expectedTotal - report.summaryLines.back().second) < 0.005;

        for (size_t i = 0; i < report.summaryLines.size(); ++i)
        {
            const auto& [label, value] = report.summaryLines[i];
            Row row(size_t(valueColumn + 1));
            row[0] = Cell::createText(label, PDFXlsxWorkbook::StyleBold);
            const bool isLast = i + 1 == report.summaryLines.size() && i > 0;
            if (isLast || (i + 1 == report.summaryLines.size() && totalRowIndex >= 0))
            {
                // Total = subtotal of the table + tax and markup above
                QStringList terms;
                if (isTotalInTable && totalRowIndex >= 0 && valueColumn < int(report.columns.size()) && report.columns[valueColumn].summed)
                {
                    terms << PDFXlsxWorkbook::getCellReference(totalRowIndex, valueColumn);
                }
                if (!terms.isEmpty() && int(rows.size()) > firstSummaryRow)
                {
                    terms << QString("SUM(%1:%2)").arg(PDFXlsxWorkbook::getCellReference(firstSummaryRow, valueColumn), PDFXlsxWorkbook::getCellReference(int(rows.size()) - 1, valueColumn));
                }
                row[valueColumn] = terms.isEmpty() ? Cell::createNumber(value, PDFXlsxWorkbook::StyleBoldCurrency)
                                                   : Cell::createFormula(terms.join(QChar('+')), value, PDFXlsxWorkbook::StyleBoldCurrency);
            }
            else
            {
                row[valueColumn] = Cell::createNumber(value, PDFXlsxWorkbook::StyleCurrency);
            }
            rows.push_back(std::move(row));
        }
    }

    if (!report.notes.isEmpty())
    {
        rows.push_back({ });
        for (const QString& note : report.notes)
        {
            rows.push_back({ Cell::createText(note) });
        }
    }

    PDFXlsxWorkbook workbook;
    workbook.addSheet(report.title.isEmpty() ? PDFTranslationContext::tr("Report") : report.title, std::move(rows), std::move(columnWidths), frozenRows);
    return workbook;
}

/// Writer of the PDF report. The report is laid out twice: first without
/// drawing to get the page count, then drawn with "Page X of N".
class PDFReportPdfWriter
{
public:
    PDFReportPdfWriter(const PDFReport& report, QPdfWriter* writer);

    /// Lays out the report; draws it, if the painter is given. Returns the page count.
    int render(QPainter* painter, int pageCount);

private:
    enum class RowType
    {
        Header,
        Group,
        Data,
        Subtotal,
        Total,
        Summary,
        Note
    };

    struct TableRow
    {
        RowType type = RowType::Data;
        QStringList texts;
    };

    qreal getRowHeight(const TableRow& row) const;
    void drawRow(QPainter* painter, const TableRow& row, qreal y, qreal height, int dataIndex) const;
    qreal drawHeader(QPainter* painter) const;
    void drawFooter(QPainter* painter, int page, int pageCount) const;
    QFont getRowFont(RowType type) const;

    const PDFReport& m_report;
    QPdfWriter* m_writer;
    QRectF m_pageRect;
    qreal m_footerHeight = 0.0;
    qreal m_padding = 0.0;
    std::vector<qreal> m_columnWidths;
    std::vector<TableRow> m_rows;
    TableRow m_header;
    QFont m_tableFont;
    QFont m_textFont;
};

PDFReportPdfWriter::PDFReportPdfWriter(const PDFReport& report, QPdfWriter* writer) :
    m_report(report),
    m_writer(writer),
    m_tableFont(QStringLiteral("Helvetica")),
    m_textFont(QStringLiteral("Helvetica"))
{
    m_tableFont.setPointSizeF(8);
    m_textFont.setPointSizeF(9);

    m_pageRect = QRectF(QPointF(0, 0), QSizeF(writer->width(), writer->height()));
    m_padding = writer->resolution() * 0.03;
    m_footerHeight = writer->resolution() * 0.3;

    qreal totalWeight = 0.0;
    for (const PDFReportColumn& column : report.columns)
    {
        totalWeight += column.weight;
    }
    for (const PDFReportColumn& column : report.columns)
    {
        m_columnWidths.push_back(m_pageRect.width() * column.weight / qMax(totalWeight, 0.001));
    }

    // Rows of the table, as texts (createTable), with their types
    const std::vector<QStringList> table = PDFReportGenerator::createTable(report);
    m_header.type = RowType::Header;
    m_header.texts = table.front();

    size_t index = 1;
    auto take = [&](RowType type)
    {
        m_rows.push_back(TableRow{ type, table[index++] });
    };

    for (const PDFReportGroup& group : report.groups)
    {
        if (report.isGrouped())
        {
            take(RowType::Group);
        }
        for (size_t i = 0; i < group.rows.size(); ++i)
        {
            take(RowType::Data);
        }
        if (report.isGrouped() && report.subtotals && report.hasTotals())
        {
            take(RowType::Subtotal);
        }
    }
    if (report.hasTotals())
    {
        take(RowType::Total);
    }
    for (size_t i = 0; i < report.summaryLines.size(); ++i)
    {
        take(RowType::Summary);
    }
    while (index < table.size())
    {
        take(RowType::Note);
    }
}

QFont PDFReportPdfWriter::getRowFont(RowType type) const
{
    QFont font = m_tableFont;
    switch (type)
    {
        case RowType::Header:
        case RowType::Group:
        case RowType::Subtotal:
        case RowType::Total:
            font.setBold(true);
            break;
        case RowType::Summary:
            font.setBold(true);
            break;
        case RowType::Note:
            font.setItalic(true);
            break;
        default:
            break;
    }
    return font;
}

qreal PDFReportPdfWriter::getRowHeight(const TableRow& row) const
{
    const QFont font = getRowFont(row.type);
    QFontMetricsF metrics(font, m_writer);
    const qreal lineHeight = metrics.height();
    const int maximalLines = 4;

    if (row.type == RowType::Group || row.type == RowType::Note)
    {
        return lineHeight + 2 * m_padding;
    }

    qreal height = lineHeight;
    for (int i = 0; i < row.texts.size() && i < int(m_columnWidths.size()); ++i)
    {
        const QRectF bounds = metrics.boundingRect(QRectF(0, 0, m_columnWidths[i] - 2 * m_padding, lineHeight * maximalLines), Qt::TextWordWrap, row.texts[i]);
        height = qMax(height, qMin(bounds.height(), lineHeight * maximalLines));
    }
    return height + 2 * m_padding;
}

void PDFReportPdfWriter::drawRow(QPainter* painter, const TableRow& row, qreal y, qreal height, int dataIndex) const
{
    const QRectF rowRect(m_pageRect.left(), y, m_pageRect.width(), height);
    painter->setFont(getRowFont(row.type));

    switch (row.type)
    {
        case RowType::Header:
        case RowType::Total:
            painter->fillRect(rowRect, QColor(220, 226, 235));
            break;
        case RowType::Group:
            painter->fillRect(rowRect, QColor(236, 239, 244));
            break;
        case RowType::Data:
            if (dataIndex % 2 == 1)
            {
                painter->fillRect(rowRect, QColor(247, 248, 250));
            }
            break;
        default:
            break;
    }

    if (row.type == RowType::Group || row.type == RowType::Note)
    {
        const QRectF cell = rowRect.adjusted(m_padding, m_padding, -m_padding, -m_padding);
        painter->drawText(cell, Qt::AlignLeft | Qt::AlignVCenter, row.texts.value(0));
    }
    else
    {
        // Label of the summary lines is right aligned in front of the value
        int summaryValueColumn = -1;
        if (row.type == RowType::Summary)
        {
            for (int i = 1; i < row.texts.size(); ++i)
            {
                if (!row.texts[i].isEmpty())
                {
                    summaryValueColumn = i;
                }
            }
        }

        qreal x = m_pageRect.left();
        for (int i = 0; i < int(m_columnWidths.size()); ++i)
        {
            const QRectF cell(x + m_padding, y + m_padding, m_columnWidths[i] - 2 * m_padding, height - 2 * m_padding);
            if (row.type == RowType::Summary && i == 0 && summaryValueColumn > 0)
            {
                const QRectF labelRect(m_pageRect.left() + m_padding, cell.top(), x - m_pageRect.left() + std::accumulate(m_columnWidths.cbegin(), m_columnWidths.cbegin() + summaryValueColumn, 0.0) - x - 2 * m_padding, cell.height());
                painter->drawText(labelRect, Qt::AlignRight | Qt::AlignTop, row.texts.value(0));
            }
            else if (i < row.texts.size() && !(row.type == RowType::Summary && i == 0))
            {
                const bool numeric = i < int(m_report.columns.size()) && m_report.columns[i].isNumeric() && row.type != RowType::Header;
                const bool label = (row.type == RowType::Subtotal || row.type == RowType::Total) && i == 0;
                painter->save();
                if (!label)
                {
                    painter->setClipRect(cell);
                }
                const Qt::Alignment alignment = (numeric || (row.type == RowType::Header && i < int(m_report.columns.size()) && m_report.columns[i].isNumeric())) ? Qt::AlignRight : Qt::AlignLeft;
                painter->drawText(label ? QRectF(cell.topLeft(), QSizeF(m_pageRect.right() - cell.left(), cell.height())) : cell,
                                  (label ? 0 : int(Qt::TextWordWrap)) | alignment | Qt::AlignTop, row.texts[i]);
                painter->restore();
            }
            x += m_columnWidths[i];
        }
    }

    if (row.type == RowType::Subtotal || row.type == RowType::Total)
    {
        painter->setPen(QPen(QColor(90, 90, 90), m_writer->resolution() / 144.0));
        painter->drawLine(rowRect.topLeft(), rowRect.topRight());
    }
    else if (row.type != RowType::Summary && row.type != RowType::Note)
    {
        painter->setPen(QPen(QColor(205, 205, 205), 0));
        painter->drawLine(rowRect.bottomLeft(), rowRect.bottomRight());
    }
    painter->setPen(Qt::black);
}

qreal PDFReportPdfWriter::drawHeader(QPainter* painter) const
{
    const qreal resolution = m_writer->resolution();
    const qreal gap = resolution * 0.12;
    qreal leftBottom = m_pageRect.top();
    qreal x = m_pageRect.left();

    // Logo
    QImage logo;
    if (!m_report.company.logo.isEmpty())
    {
        logo = QImage::fromData(m_report.company.logo);
    }
    if (!logo.isNull())
    {
        const QSizeF maximalSize(resolution * 2.5, resolution * 0.8);
        QSizeF size = QSizeF(logo.size()).scaled(maximalSize, Qt::KeepAspectRatio);
        const QRectF logoRect(QPointF(x, m_pageRect.top()), size);
        if (painter)
        {
            painter->drawImage(logoRect, logo);
        }
        x = logoRect.right() + gap;
        leftBottom = logoRect.bottom();
    }

    // Company
    QFont companyFont(QStringLiteral("Helvetica"));
    companyFont.setPointSizeF(13);
    companyFont.setBold(true);
    // Title and date on the right, the company takes the rest of the width
    QFont titleFont(QStringLiteral("Helvetica"));
    titleFont.setPointSizeF(16);
    titleFont.setBold(true);
    const qreal textHeight = QFontMetricsF(m_textFont, m_writer).height();
    const QString dateText = QLocale().toString(m_report.job.date, QLocale::LongFormat);
    const qreal titleWidth = qMin(m_pageRect.width() * 0.6, qMax(QFontMetricsF(titleFont, m_writer).horizontalAdvance(m_report.title),
                                                                 QFontMetricsF(m_textFont, m_writer).horizontalAdvance(dateText)) + gap);

    // Width of the texts of the company; when they don't fit next to the title,
    // the title is placed below them
    qreal companyTextWidth = QFontMetricsF(companyFont, m_writer).horizontalAdvance(m_report.company.name);
    for (const QString& line : m_report.company.address.split(QChar('\n'), Qt::SkipEmptyParts))
    {
        companyTextWidth = qMax(companyTextWidth, QFontMetricsF(m_textFont, m_writer).horizontalAdvance(line.trimmed()));
    }
    const bool titleBelow = x + companyTextWidth + gap > m_pageRect.right() - titleWidth;

    qreal y = m_pageRect.top();
    const qreal companyWidth = titleBelow ? m_pageRect.right() - x : m_pageRect.right() - titleWidth - gap - x;
    if (!m_report.company.name.isEmpty())
    {
        const qreal height = QFontMetricsF(companyFont, m_writer).height();
        if (painter)
        {
            painter->setFont(companyFont);
            painter->drawText(QRectF(x, y, companyWidth, height), Qt::AlignLeft | Qt::AlignVCenter, QFontMetricsF(companyFont, m_writer).elidedText(m_report.company.name, Qt::ElideRight, companyWidth));
        }
        y += height;
    }
    for (const QString& line : m_report.company.address.split(QChar('\n'), Qt::SkipEmptyParts))
    {
        if (painter)
        {
            painter->setFont(m_textFont);
            painter->drawText(QRectF(x, y, companyWidth, textHeight), Qt::AlignLeft | Qt::AlignVCenter, QFontMetricsF(m_textFont, m_writer).elidedText(line.trimmed(), Qt::ElideRight, companyWidth));
        }
        y += textHeight;
    }
    leftBottom = qMax(leftBottom, y);

    const qreal titleHeight = QFontMetricsF(titleFont, m_writer).height();
    const QRectF titleRect(m_pageRect.right() - titleWidth, titleBelow ? leftBottom + gap * 0.5 : m_pageRect.top(), titleWidth, titleHeight);
    const QRectF dateRect(titleRect.left(), titleRect.bottom(), titleRect.width(), textHeight);
    if (painter)
    {
        painter->setFont(titleFont);
        painter->drawText(titleRect, Qt::AlignRight | Qt::AlignVCenter, m_report.title);
        painter->setFont(m_textFont);
        painter->drawText(dateRect, Qt::AlignRight | Qt::AlignVCenter, dateText);
    }

    y = qMax(leftBottom, dateRect.bottom()) + gap;

    // Job fields in two columns
    std::vector<std::pair<QString, QString>> fields = m_report.job.getFields();
    if (!m_report.documentTitle.isEmpty())
    {
        fields.emplace_back(PDFTranslationContext::tr("Drawings"), m_report.documentTitle);
    }

    QFont labelFont = m_textFont;
    labelFont.setBold(true);
    const qreal columnWidth = m_pageRect.width() * 0.5;
    const qreal labelWidth = resolution * 1.0;
    const size_t rowsPerColumn = (fields.size() + 1) / 2;
    for (size_t i = 0; i < fields.size(); ++i)
    {
        const qreal fieldX = m_pageRect.left() + (i < rowsPerColumn ? 0.0 : columnWidth);
        const qreal fieldY = y + textHeight * (i % qMax<size_t>(rowsPerColumn, 1));
        if (painter)
        {
            painter->setFont(labelFont);
            painter->drawText(QRectF(fieldX, fieldY, labelWidth, textHeight), Qt::AlignLeft | Qt::AlignVCenter, fields[i].first);
            painter->setFont(m_textFont);
            painter->drawText(QRectF(fieldX + labelWidth, fieldY, columnWidth - labelWidth - gap, textHeight), Qt::AlignLeft | Qt::AlignVCenter, QString(fields[i].second).replace(QChar('\n'), QChar(' ')));
        }
    }
    y += textHeight * qreal(rowsPerColumn) + gap * 0.5;

    if (painter)
    {
        painter->setPen(QPen(QColor(60, 60, 60), resolution / 72.0));
        painter->drawLine(QPointF(m_pageRect.left(), y), QPointF(m_pageRect.right(), y));
        painter->setPen(Qt::black);
    }

    return y + gap;
}

void PDFReportPdfWriter::drawFooter(QPainter* painter, int page, int pageCount) const
{
    QFont font(QStringLiteral("Helvetica"));
    font.setPointSizeF(7);
    painter->setFont(font);
    painter->setPen(QColor(100, 100, 100));

    const QRectF footerRect(m_pageRect.left(), m_pageRect.bottom() - m_footerHeight * 0.6, m_pageRect.width(), m_footerHeight * 0.6);
    QStringList left;
    if (!m_report.company.name.isEmpty())
    {
        left << m_report.company.name;
    }
    if (!m_report.job.name.isEmpty())
    {
        left << m_report.job.name;
    }
    left << m_report.title;
    painter->drawText(footerRect, Qt::AlignLeft | Qt::AlignBottom, left.join(QStringLiteral(" - ")));
    painter->drawText(footerRect, Qt::AlignRight | Qt::AlignBottom, PDFTranslationContext::tr("Page %1 of %2").arg(page).arg(pageCount));
    painter->setPen(Qt::black);
}

int PDFReportPdfWriter::render(QPainter* painter, int pageCount)
{
    int page = 1;
    const qreal bottom = m_pageRect.bottom() - m_footerHeight;

    qreal y = drawHeader(painter);

    auto newPage = [&]()
    {
        if (painter)
        {
            drawFooter(painter, page, pageCount);
            m_writer->newPage();
        }
        ++page;
        y = m_pageRect.top();
    };

    const qreal headerHeight = getRowHeight(m_header);
    if (painter)
    {
        drawRow(painter, m_header, y, headerHeight, 0);
    }
    y += headerHeight;

    int dataIndex = 0;
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
        const TableRow& row = m_rows[i];
        const qreal height = getRowHeight(row);

        // A group heading is not left alone at the bottom of a page
        qreal neededHeight = height;
        if (row.type == RowType::Group && i + 1 < m_rows.size())
        {
            neededHeight += getRowHeight(m_rows[i + 1]);
        }

        if (y + neededHeight > bottom)
        {
            newPage();
            if (row.type != RowType::Summary && row.type != RowType::Note)
            {
                if (painter)
                {
                    drawRow(painter, m_header, y, headerHeight, 0);
                }
                y += headerHeight;
            }
        }

        if (row.type == RowType::Group)
        {
            dataIndex = 0;
        }

        if (painter)
        {
            drawRow(painter, row, y, height, dataIndex);
        }
        if (row.type == RowType::Data)
        {
            ++dataIndex;
        }
        y += height;
    }

    if (painter)
    {
        drawFooter(painter, page, pageCount);
    }

    return page;
}

bool PDFReportGenerator::writePdf(const QString& fileName, const PDFReport& report, QString* errorMessage)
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
    writer.setPageLayout(QPageLayout(QPageSize(QPageSize::Letter), report.landscape ? QPageLayout::Landscape : QPageLayout::Portrait, QMarginsF(12.7, 12.7, 12.7, 12.7), QPageLayout::Millimeter));
    writer.setResolution(300);
    writer.setTitle(report.job.name.isEmpty() ? report.title : QString("%1 - %2").arg(report.title, report.job.name));
    writer.setCreator(QStringLiteral("PDF4QT"));

    PDFReportPdfWriter reportWriter(report, &writer);
    const int pageCount = reportWriter.render(nullptr, 0);

    QPainter painter;
    if (!painter.begin(&writer))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1'.").arg(fileName);
        }
        return false;
    }

    reportWriter.render(&painter, pageCount);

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

bool PDFReportGenerator::writeFile(const QString& fileName, const PDFReport& report, QString* errorMessage)
{
    if (fileName.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
    {
        return writePdf(fileName, report, errorMessage);
    }

    if (fileName.endsWith(QLatin1String(".xlsx"), Qt::CaseInsensitive))
    {
        return createWorkbook(report).writeFile(fileName, false, errorMessage);
    }

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly))
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("Can't write the file '%1': %2").arg(fileName, file.errorString());
        }
        return false;
    }

    // UTF-8 with BOM, so Excel reads the characters correctly
    file.write("\xEF\xBB\xBF");
    file.write(PDFMarkupsList::createCsv(PDFReportGenerator::createTable(report)).toUtf8());
    if (!file.commit())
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
