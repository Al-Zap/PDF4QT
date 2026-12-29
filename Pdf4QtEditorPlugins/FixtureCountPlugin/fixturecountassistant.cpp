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

#include "fixturecountassistant.h"
#include "fixturecount.h"
#include "fixtureschedule.h"
#include "footcandlestats.h"
#include "lightingcodecheck.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <cmath>

namespace pdfplugin
{

/// Texts of the activity shown to the user
class FixtureCountAssistantToolsHelper
{
    Q_DECLARE_TR_FUNCTIONS(pdfplugin::FixtureCountAssistantToolsHelper)

public:
    FixtureCountAssistantToolsHelper() = delete;

    static QJsonObject createProperty(const QString& type, const QString& description)
    {
        QJsonObject property;
        property["type"] = type;
        property["description"] = description;
        return property;
    }

    static QJsonObject createSchema(const QJsonObject& properties, const QStringList& required)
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

    static pdf::PDFReal getNumber(const QJsonObject& object, const QString& key)
    {
        const QJsonValue value = object.value(key);
        if (value.isDouble())
        {
            return value.toDouble();
        }
        if (value.isString())
        {
            bool ok = false;
            const pdf::PDFReal number = value.toString().trimmed().toDouble(&ok);
            if (ok)
            {
                return number;
            }
        }
        return std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    }

    static QString normalizeUnit(const QString& unit)
    {
        const QString lower = unit.trimmed().toLower();
        if (lower == QLatin1String("lx") || lower == QLatin1String("lux"))
        {
            return QStringLiteral("lx");
        }
        return QStringLiteral("fc");
    }

    static QString formatNumber(pdf::PDFReal value)
    {
        if (std::isnan(value))
        {
            return QStringLiteral("-");
        }
        if (std::isinf(value))
        {
            return QStringLiteral("infinite");
        }
        return QString::number(value, 'f', 2);
    }
};

pdf::PDFAssistantTools FixtureCountAssistantTools::createTools()
{
    using Helper = FixtureCountAssistantToolsHelper;
    using DocumentTools = pdf::PDFAssistantDocumentTools;

    pdf::PDFAssistantTools tools;

    {
        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("get_fixture_counts");
        tool.description = QStringLiteral("Returns the fixture count of the user: fixture types (name, description) and the count of their markers on each sheet and in total. "
                                          "Markers are placed by the fixture count tool and by Find Similar of the Lighting tab.");
        tool.inputSchema = Helper::createSchema(QJsonObject(), QStringList());
        tool.handler = &FixtureCountAssistantTools::getFixtureCounts;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["page"] = DocumentTools::getPageSchema(QStringLiteral("1-based page number of the photometric plan"));
        properties["region"] = DocumentTools::getRegionSchema(QStringLiteral("Calculation area (the grid of one area), the whole page when omitted"));
        properties["ignore_zeros"] = Helper::createProperty(QStringLiteral("boolean"), QStringLiteral("Leave out the values 0.0 (points outside of the paved area), default true"));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("read_calculation_points");
        tool.description = QStringLiteral("Reads the calculation point values (footcandles or lux) written as text on a photometric plan in a region and returns "
                                          "their count, average, maximum, minimum, Avg:Min and Max:Min. Labels, mounting heights and fixture tags are ignored. "
                                          "Choose the region of one calculation area, a region over several areas mixes them.");
        tool.inputSchema = Helper::createSchema(properties, { QStringLiteral("page") });
        tool.handler = &FixtureCountAssistantTools::readCalculationPoints;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject properties;
        properties["page"] = DocumentTools::getPageSchema(QStringLiteral("1-based page number"));
        properties["region"] = DocumentTools::getRegionSchema(QStringLiteral("Region of the table (required, a table needs its own region)"));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("read_table");
        tool.description = QStringLiteral("Reads a table drawn as text on a sheet (luminaire schedule, calculation summary / statistics table, panel schedule) "
                                          "into rows and columns. For a statistics table of AGi32 or Visual the parsed areas (Avg, Max, Min, ratios) are added. "
                                          "Find the region first by search_text or view_page.");
        tool.inputSchema = Helper::createSchema(properties, { QStringLiteral("page"), QStringLiteral("region") });
        tool.handler = &FixtureCountAssistantTools::readTable;
        tools.push_back(std::move(tool));
    }

    {
        QJsonObject area;
        QJsonObject areaProperties;
        areaProperties["label"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("Name of the calculation area"));
        areaProperties["average"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Average illuminance"));
        areaProperties["maximum"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Maximum illuminance"));
        areaProperties["minimum"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Minimum illuminance"));
        areaProperties["avg_to_min"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Avg:Min ratio, when the table states it"));
        areaProperties["max_to_min"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Max:Min ratio, when the table states it"));
        areaProperties["unit"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("fc or lx (default fc)"));
        area = Helper::createSchema(areaProperties, { QStringLiteral("label") });

        QJsonObject areas;
        areas["type"] = "array";
        areas["items"] = area;
        areas["description"] = QStringLiteral("Calculation areas to check");

        QJsonObject targetProperties;
        targetProperties["name"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("Name of the code or requirement"));
        targetProperties["unit"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("fc or lx of the illuminance limits (default fc)"));
        targetProperties["min_average"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Average at least"));
        targetProperties["max_average"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Average at most"));
        targetProperties["min_minimum"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Minimum at least"));
        targetProperties["max_maximum"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Maximum at most (light trespass)"));
        targetProperties["max_avg_to_min"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Avg:Min at most"));
        targetProperties["max_max_to_min"] = Helper::createProperty(QStringLiteral("number"), QStringLiteral("Max:Min at most"));
        QJsonObject targets = Helper::createSchema(targetProperties, QStringList());
        targets["description"] = QStringLiteral("Targets of the code; a limit, which is not given, is not checked");

        QStringList presetNames;
        for (const LightingCriteria& criteria : LightingCodeCheck::getPresets())
        {
            presetNames << criteria.name;
        }

        QJsonObject properties;
        properties["areas"] = areas;
        properties["targets"] = targets;
        properties["preset"] = Helper::createProperty(QStringLiteral("string"), QStringLiteral("Name of a preset used instead of the targets: ") + presetNames.join(QStringLiteral("; ")));

        pdf::PDFAssistantTool tool;
        tool.name = QStringLiteral("check_lighting_code");
        tool.description = QStringLiteral("Checks the illuminance of calculation areas against the targets of a lighting code (the same check as Code Check of the Lighting tab). "
                                          "Returns pass / fail / missing for every target of every area. Give either targets or a preset.");
        tool.inputSchema = Helper::createSchema(properties, { QStringLiteral("areas") });
        tool.handler = &FixtureCountAssistantTools::checkLightingCode;
        tools.push_back(std::move(tool));
    }

    return tools;
}

pdf::PDFAssistantToolResult FixtureCountAssistantTools::getFixtureCounts(pdf::PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(input);

    using Helper = FixtureCountAssistantToolsHelper;

    const pdf::PDFDocument* document = context.getDocument();
    if (!document)
    {
        return pdf::PDFAssistantToolResult::createError(Helper::tr("No document is open."));
    }

    const FixtureCountData data = FixtureCountData::scan(document);
    pdf::PDFAssistantToolResult result;
    result.activity = Helper::tr("Sent the fixture count (%1 markers)").arg(data.getTotalCount());
    if (data.getMarkers().empty())
    {
        result.text = QStringLiteral("There are no fixture count markers in the document.");
        return result;
    }

    QStringList sheetNames;
    for (pdf::PDFInteger pageIndex = 0; pageIndex < context.getPageCount(); ++pageIndex)
    {
        sheetNames << QStringLiteral("p%1 %2").arg(pageIndex + 1).arg(context.getSheetName(pageIndex));
    }

    const std::vector<QStringList> table = FixtureCountReport::createTable(data.getTypes(), data, sheetNames);
    QStringList lines;
    lines << QStringLiteral("Fixture count markers: %1 in total.").arg(data.getTotalCount());
    for (const QStringList& row : table)
    {
        lines << row.join(QStringLiteral(" | "));
    }
    result.text = lines.join('\n');
    return result;
}

pdf::PDFAssistantToolResult FixtureCountAssistantTools::readCalculationPoints(pdf::PDFAssistantToolContext& context, const QJsonObject& input)
{
    using Helper = FixtureCountAssistantToolsHelper;
    using DocumentTools = pdf::PDFAssistantDocumentTools;

    QString errorMessage;
    const pdf::PDFInteger pageIndex = DocumentTools::getPageIndex(context, input, &errorMessage);
    QRectF region;
    if (pageIndex < 0 || !DocumentTools::getRegion(input, &region, &errorMessage))
    {
        return pdf::PDFAssistantToolResult::createError(errorMessage);
    }

    const bool ignoreZeros = input.value("ignore_zeros").toBool(true);
    const FootcandleValues values = FootcandleGrid::collectValues(context.getTextLayout(pageIndex), context.toPage(pageIndex, region));
    const FootcandleStatistics statistics = FootcandleStatistics::compute(values, ignoreZeros);

    QStringList lines;
    lines << QStringLiteral("Page %1, sheet %2, region %3").arg(pageIndex + 1).arg(context.getSheetName(pageIndex), DocumentTools::formatRegion(region));
    lines << QStringLiteral("Values found: %1, used: %2 (%3)").arg(values.size()).arg(statistics.count).arg(ignoreZeros ? QStringLiteral("zeros left out") : QStringLiteral("zeros included"));
    if (statistics.isValid())
    {
        lines << QStringLiteral("Average: %1").arg(LightingCodeCheck::formatValue(statistics.average, statistics.decimals + 1));
        lines << QStringLiteral("Maximum: %1").arg(LightingCodeCheck::formatValue(statistics.maximum, statistics.decimals));
        lines << QStringLiteral("Minimum: %1").arg(LightingCodeCheck::formatValue(statistics.minimum, statistics.decimals));
        if (statistics.hasRatios())
        {
            lines << QStringLiteral("Avg:Min: %1").arg(Helper::formatNumber(statistics.getAverageToMinimum()));
            lines << QStringLiteral("Max:Min: %1").arg(Helper::formatNumber(statistics.getMaximumToMinimum()));
        }
        else
        {
            lines << QStringLiteral("Avg:Min and Max:Min are not defined, the minimum is 0.");
        }
    }
    else
    {
        lines << QStringLiteral("No calculation point values were found in the region (the values may be drawn as lines, look at the page with view_page).");
    }

    pdf::PDFAssistantToolResult result;
    result.text = lines.join('\n');
    result.activity = Helper::tr("Sent the statistics of %1 calculation points of %2").arg(statistics.count).arg(DocumentTools::formatPage(context, pageIndex));
    return result;
}

pdf::PDFAssistantToolResult FixtureCountAssistantTools::readTable(pdf::PDFAssistantToolContext& context, const QJsonObject& input)
{
    using Helper = FixtureCountAssistantToolsHelper;
    using DocumentTools = pdf::PDFAssistantDocumentTools;

    QString errorMessage;
    const pdf::PDFInteger pageIndex = DocumentTools::getPageIndex(context, input, &errorMessage);
    QRectF region;
    if (pageIndex < 0 || !DocumentTools::getRegion(input, &region, &errorMessage))
    {
        return pdf::PDFAssistantToolResult::createError(errorMessage);
    }

    const FixtureScheduleTable table = FixtureSchedule::readTable(context.getTextLayout(pageIndex), context.toPage(pageIndex, region));
    QStringList lines;
    lines << QStringLiteral("Page %1, sheet %2, region %3, %4 rows").arg(pageIndex + 1).arg(context.getSheetName(pageIndex), DocumentTools::formatRegion(region)).arg(table.size());
    for (const QStringList& row : table)
    {
        lines << row.join(QStringLiteral(" | "));
    }

    const LightingCalcAreas areas = LightingCodeCheck::readSummaryTable(table);
    if (!areas.empty())
    {
        lines << QString() << QStringLiteral("Statistics areas parsed from the table (label | unit | Avg | Max | Min | Avg:Min | Max:Min):");
        for (const LightingCalcArea& area : areas)
        {
            lines << QStringLiteral("%1 | %2 | %3 | %4 | %5 | %6 | %7").arg(area.label, area.unit, Helper::formatNumber(area.average), Helper::formatNumber(area.maximum),
                                                                         Helper::formatNumber(area.minimum), Helper::formatNumber(area.getAverageToMinimum()),
                                                                         Helper::formatNumber(area.getMaximumToMinimum()));
        }
    }

    QString text = lines.join('\n');
    if (text.size() > DocumentTools::MAXIMAL_TEXT_LENGTH)
    {
        text.truncate(DocumentTools::MAXIMAL_TEXT_LENGTH);
        text += QStringLiteral("\n[... truncated, use a smaller region ...]");
    }

    pdf::PDFAssistantToolResult result;
    result.text = text;
    result.activity = Helper::tr("Sent a table of %1 rows from %2").arg(table.size()).arg(DocumentTools::formatPage(context, pageIndex));
    return result;
}

pdf::PDFAssistantToolResult FixtureCountAssistantTools::checkLightingCode(pdf::PDFAssistantToolContext& context, const QJsonObject& input)
{
    Q_UNUSED(context);

    using Helper = FixtureCountAssistantToolsHelper;

    LightingCriteria criteria;
    const QString preset = input.value("preset").toString().trimmed();
    if (!preset.isEmpty())
    {
        bool found = false;
        for (const LightingCriteria& presetCriteria : LightingCodeCheck::getPresets())
        {
            if (presetCriteria.name.compare(preset, Qt::CaseInsensitive) == 0 || presetCriteria.name.startsWith(preset, Qt::CaseInsensitive))
            {
                criteria = presetCriteria;
                found = true;
                break;
            }
        }

        if (!found)
        {
            return pdf::PDFAssistantToolResult::createError(QStringLiteral("Unknown preset \"%1\".").arg(preset));
        }
    }
    else
    {
        const QJsonObject targets = input.value("targets").toObject();
        criteria.name = targets.value("name").toString(QStringLiteral("Targets"));
        criteria.unit = Helper::normalizeUnit(targets.value("unit").toString());
        auto setLimit = [&](LightingCriterion criterion, const QString& key)
        {
            const pdf::PDFReal value = Helper::getNumber(targets, key);
            if (value > 0.0)
            {
                criteria.setLimit(criterion, value);
            }
        };
        setLimit(LightingCriterion::MinimumAverage, QStringLiteral("min_average"));
        setLimit(LightingCriterion::MaximumAverage, QStringLiteral("max_average"));
        setLimit(LightingCriterion::MinimumMinimum, QStringLiteral("min_minimum"));
        setLimit(LightingCriterion::MaximumMaximum, QStringLiteral("max_maximum"));
        setLimit(LightingCriterion::MaximumAverageToMinimum, QStringLiteral("max_avg_to_min"));
        setLimit(LightingCriterion::MaximumMaximumToMinimum, QStringLiteral("max_max_to_min"));
    }

    if (!criteria.hasLimits())
    {
        return pdf::PDFAssistantToolResult::createError(QStringLiteral("No targets were given. Give the targets or a preset."));
    }

    const QJsonArray areas = input.value("areas").toArray();
    if (areas.isEmpty())
    {
        return pdf::PDFAssistantToolResult::createError(QStringLiteral("No areas were given."));
    }

    QStringList lines;
    lines << QStringLiteral("Targets: %1").arg(criteria.name);
    for (size_t i = 0; i < criteria.limits.size(); ++i)
    {
        if (criteria.limits[i] > 0.0)
        {
            lines << QStringLiteral("- %1").arg(LightingCodeCheck::formatRequirement(LightingCriterion(i), criteria.limits[i], criteria.unit));
        }
    }

    int passCount = 0;
    int failCount = 0;
    int missingCount = 0;
    lines << QString() << QStringLiteral("area | result | details");
    for (const QJsonValue& value : areas)
    {
        const QJsonObject object = value.toObject();
        LightingCalcArea area;
        area.label = object.value("label").toString();
        area.unit = Helper::normalizeUnit(object.value("unit").toString());
        area.average = Helper::getNumber(object, QStringLiteral("average"));
        area.maximum = Helper::getNumber(object, QStringLiteral("maximum"));
        area.minimum = Helper::getNumber(object, QStringLiteral("minimum"));
        area.averageToMinimum = Helper::getNumber(object, QStringLiteral("avg_to_min"));
        area.maximumToMinimum = Helper::getNumber(object, QStringLiteral("max_to_min"));
        area.decimals = 2;

        const LightingAreaCheck check = LightingCodeCheck::check(area, criteria);
        QStringList details;
        for (const LightingCheckItem& item : check.items)
        {
            const QString actual = LightingCodeCheck::isRatio(item.criterion) ? Helper::formatNumber(item.actual) : (Helper::formatNumber(item.actual) + QStringLiteral(" ") + criteria.unit);
            details << QStringLiteral("%1: %2 (%3)").arg(LightingCodeCheck::getCriterionName(item.criterion), LightingCodeCheck::formatStatus(item.status), actual);
        }

        const LightingCheckStatus status = check.getStatus();
        switch (status)
        {
            case LightingCheckStatus::Pass:
                ++passCount;
                break;
            case LightingCheckStatus::Fail:
                ++failCount;
                break;
            case LightingCheckStatus::Missing:
                ++missingCount;
                break;
        }

        lines << QStringLiteral("%1 | %2 | %3").arg(area.label, LightingCodeCheck::formatStatus(status), details.join(QStringLiteral("; ")));
    }

    lines << QString() << QStringLiteral("Passed: %1, failed: %2, missing values: %3").arg(passCount).arg(failCount).arg(missingCount);

    pdf::PDFAssistantToolResult result;
    result.text = lines.join('\n');
    result.activity = Helper::tr("Checked %1 areas against %2").arg(areas.size()).arg(criteria.name);
    return result;
}

}   // namespace pdfplugin
