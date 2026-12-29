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


#include "lightingcodecheck.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>

namespace pdfplugin
{

/// Helper functions of the code check
class LightingCodeCheckHelper
{
public:
    LightingCodeCheckHelper() = delete;

    enum class Column
    {
        Label,
        Average,
        Maximum,
        Minimum,
        AverageToMinimum,
        MaximumToMinimum,
        Units,
        Other
    };

    /// Returns the kind of the column by the text of its header
    static Column getColumn(const QString& header);

    /// Returns true, if the header is a ratio written the other way round
    /// ("Min/Avg", "Min/Max"), whose values are lower than one
    static bool isInvertedRatio(const QString& header);

    /// Returns the limit with one decimal, or with two decimals, if it needs them (0.25)
    static QString formatLimit(pdf::PDFReal limit);

    /// Returns the ratio of a failed check, with two decimals, if it would
    /// look the same as the limit with one decimal (4.04:1 > 4.0:1)
    static QString formatFailedRatio(pdf::PDFReal ratio, pdf::PDFReal limit);

    /// Returns the unit written in the text ("fc", "lx" or empty)
    static QString getUnit(const QString& text);

    /// Returns a ratio of the values (infinity for a zero denominator, NaN for missing values)
    static pdf::PDFReal getRatio(pdf::PDFReal numerator, pdf::PDFReal denominator);

    /// Short name of the criterion used in the results ("Avg:Min")
    static QString getShortName(LightingCriterion criterion);

    static QString tr(const char* text) { return QCoreApplication::translate("pdfplugin::LightingCodeCheck", text); }
};

LightingCodeCheckHelper::Column LightingCodeCheckHelper::getColumn(const QString& header)
{
    // Words of the header ("Avg/Min" has the words "avg" and "min"; "Illuminance" has no word "min")
    const QString text = header.toLower();
    const QStringList words = text.split(QRegularExpression(QStringLiteral("[^a-z]+")), Qt::SkipEmptyParts);
    auto hasWord = [&words](std::initializer_list<const char*> names)
    {
        return std::any_of(names.begin(), names.end(), [&words](const char* name) { return words.contains(QLatin1String(name)); });
    };

    const bool hasAverage = hasWord({ "avg", "average", "ave", "mean", "avgmin" });
    const bool hasMaximum = hasWord({ "max", "maximum", "maxmin" });
    const bool hasMinimum = hasWord({ "min", "minimum", "avgmin", "maxmin" });

    if (hasAverage && hasMinimum)
    {
        return Column::AverageToMinimum;
    }
    if (hasMaximum && hasMinimum)
    {
        return Column::MaximumToMinimum;
    }
    if (hasAverage && !hasMaximum)
    {
        return Column::Average;
    }
    if (hasMaximum && !hasAverage)
    {
        return Column::Maximum;
    }
    if (hasMinimum)
    {
        return Column::Minimum;
    }
    const QString first = words.isEmpty() ? QString() : words.front();
    if (first.startsWith(QLatin1String("unit")))
    {
        return Column::Units;
    }
    if (first == QLatin1String("label") || first == QLatin1String("description") || first == QLatin1String("area") ||
        first == QLatin1String("name") || first == QLatin1String("zone") || first == QLatin1String("location"))
    {
        return Column::Label;
    }

    return Column::Other;
}

bool LightingCodeCheckHelper::isInvertedRatio(const QString& header)
{
    static const QRegularExpression expression(QStringLiteral("(^|[^a-z])min(imum)?[^a-z]*(to[^a-z]+)?(avg|average|ave|mean|max|maximum)([^a-z]|$)"), QRegularExpression::CaseInsensitiveOption);
    return expression.match(header).hasMatch();
}

QString LightingCodeCheckHelper::formatLimit(pdf::PDFReal limit)
{
    const QString text = QString::number(limit, 'f', 2);
    return text.endsWith(QChar('0')) ? text.chopped(1) : text;
}

QString LightingCodeCheckHelper::formatFailedRatio(pdf::PDFReal ratio, pdf::PDFReal limit)
{
    const QString text = LightingCodeCheck::formatRatio(ratio);
    if (std::isfinite(ratio) && text == LightingCodeCheck::formatRatio(limit))
    {
        // Rounded up, so a ratio over the limit never looks like the limit
        return QString("%1:1").arg(std::ceil(ratio * 100.0 - 1e-6) / 100.0, 0, 'f', 2);
    }
    return text;
}

QString LightingCodeCheckHelper::getUnit(const QString& text)
{
    static const QRegularExpression footcandles(QStringLiteral("(^|[^a-z])(fc|f\\.c\\.|footcandles?)([^a-z]|$)"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression lux(QStringLiteral("(^|[^a-z])(lx|lux)([^a-z]|$)"), QRegularExpression::CaseInsensitiveOption);

    if (footcandles.match(text).hasMatch())
    {
        return QStringLiteral("fc");
    }
    if (lux.match(text).hasMatch())
    {
        return QStringLiteral("lx");
    }
    return QString();
}

pdf::PDFReal LightingCodeCheckHelper::getRatio(pdf::PDFReal numerator, pdf::PDFReal denominator)
{
    if (std::isnan(numerator) || std::isnan(denominator))
    {
        return std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    }
    if (denominator <= 0.0)
    {
        return std::numeric_limits<pdf::PDFReal>::infinity();
    }
    return numerator / denominator;
}

QString LightingCodeCheckHelper::getShortName(LightingCriterion criterion)
{
    switch (criterion)
    {
        case LightingCriterion::MinimumAverage:
        case LightingCriterion::MaximumAverage:
            return tr("Avg");
        case LightingCriterion::MinimumMinimum:
            return tr("Min");
        case LightingCriterion::MaximumMaximum:
            return tr("Max");
        case LightingCriterion::MaximumAverageToMinimum:
            return tr("Avg:Min");
        case LightingCriterion::MaximumMaximumToMinimum:
            return tr("Max:Min");
        default:
            break;
    }
    return QString();
}

pdf::PDFReal LightingCalcArea::getAverageToMinimum() const
{
    if (!std::isnan(averageToMinimum))
    {
        return averageToMinimum;
    }
    return LightingCodeCheckHelper::getRatio(average, minimum);
}

pdf::PDFReal LightingCalcArea::getMaximumToMinimum() const
{
    if (!std::isnan(maximumToMinimum))
    {
        return maximumToMinimum;
    }
    return LightingCodeCheckHelper::getRatio(maximum, minimum);
}

LightingCalcArea LightingCalcArea::fromStatistics(const FootcandleStatistics& statistics, const QString& label, const QString& unit)
{
    LightingCalcArea area;
    area.label = label;
    area.unit = unit;
    area.decimals = statistics.decimals;
    if (statistics.isValid())
    {
        area.average = statistics.average;
        area.maximum = statistics.maximum;
        area.minimum = statistics.minimum;
    }
    return area;
}

bool LightingCriteria::hasLimits() const
{
    return std::any_of(limits.cbegin(), limits.cend(), [](pdf::PDFReal limit) { return limit > 0.0; });
}

QJsonObject LightingCriteria::toJson() const
{
    QJsonObject object;
    object["name"] = name;
    object["unit"] = unit;
    object["minAverage"] = getLimit(LightingCriterion::MinimumAverage);
    object["maxAverage"] = getLimit(LightingCriterion::MaximumAverage);
    object["minMinimum"] = getLimit(LightingCriterion::MinimumMinimum);
    object["maxMaximum"] = getLimit(LightingCriterion::MaximumMaximum);
    object["maxAvgToMin"] = getLimit(LightingCriterion::MaximumAverageToMinimum);
    object["maxMaxToMin"] = getLimit(LightingCriterion::MaximumMaximumToMinimum);
    return object;
}

LightingCriteria LightingCriteria::fromJson(const QJsonObject& object)
{
    LightingCriteria criteria;
    criteria.name = object["name"].toString();
    criteria.unit = object["unit"].toString() == QLatin1String("lx") ? QStringLiteral("lx") : QStringLiteral("fc");

    auto read = [&object](const char* key)
    {
        const pdf::PDFReal value = object[key].toDouble(0.0);
        return (std::isfinite(value) && value > 0.0) ? value : 0.0;
    };
    criteria.setLimit(LightingCriterion::MinimumAverage, read("minAverage"));
    criteria.setLimit(LightingCriterion::MaximumAverage, read("maxAverage"));
    criteria.setLimit(LightingCriterion::MinimumMinimum, read("minMinimum"));
    criteria.setLimit(LightingCriterion::MaximumMaximum, read("maxMaximum"));
    criteria.setLimit(LightingCriterion::MaximumAverageToMinimum, read("maxAvgToMin"));
    criteria.setLimit(LightingCriterion::MaximumMaximumToMinimum, read("maxMaxToMin"));
    return criteria;
}

LightingCheckStatus LightingAreaCheck::getStatus() const
{
    if (items.empty())
    {
        return LightingCheckStatus::Missing;
    }

    bool missing = false;
    for (const LightingCheckItem& item : items)
    {
        if (item.status == LightingCheckStatus::Fail)
        {
            return LightingCheckStatus::Fail;
        }
        missing = missing || item.status == LightingCheckStatus::Missing;
    }

    return missing ? LightingCheckStatus::Missing : LightingCheckStatus::Pass;
}

pdf::PDFReal LightingCodeCheck::convertIlluminance(pdf::PDFReal value, const QString& fromUnit, const QString& toUnit)
{
    if (fromUnit == toUnit)
    {
        return value;
    }
    if (fromUnit == QLatin1String("fc") && toUnit == QLatin1String("lx"))
    {
        return value * LUX_PER_FOOTCANDLE;
    }
    if (fromUnit == QLatin1String("lx") && toUnit == QLatin1String("fc"))
    {
        return value / LUX_PER_FOOTCANDLE;
    }
    return value;
}

LightingAreaCheck LightingCodeCheck::check(const LightingCalcArea& area, const LightingCriteria& criteria)
{
    LightingAreaCheck result;

    for (size_t i = 0; i < criteria.limits.size(); ++i)
    {
        const LightingCriterion criterion = LightingCriterion(i);
        pdf::PDFReal limit = criteria.limits[i];
        if (!(limit > 0.0))
        {
            continue;
        }

        LightingCheckItem item;
        item.criterion = criterion;
        item.limit = limit;

        if (!isRatio(criterion))
        {
            // Illuminance limits are compared in the unit of the area
            limit = convertIlluminance(limit, criteria.unit, area.unit);
        }

        switch (criterion)
        {
            case LightingCriterion::MinimumAverage:
            case LightingCriterion::MaximumAverage:
                item.actual = area.average;
                break;
            case LightingCriterion::MinimumMinimum:
                item.actual = area.minimum;
                break;
            case LightingCriterion::MaximumMaximum:
                item.actual = area.maximum;
                break;
            case LightingCriterion::MaximumAverageToMinimum:
                item.actual = area.getAverageToMinimum();
                break;
            case LightingCriterion::MaximumMaximumToMinimum:
                item.actual = area.getMaximumToMinimum();
                break;
            default:
                Q_ASSERT(false);
                break;
        }

        if (std::isnan(item.actual))
        {
            item.status = LightingCheckStatus::Missing;
        }
        else
        {
            // Values of the tables are rounded, a value equal to the limit passes
            const pdf::PDFReal tolerance = 1e-9 * qMax(1.0, std::abs(limit));
            const bool passed = isLowerLimit(criterion) ? (item.actual >= limit - tolerance) : (item.actual <= limit + tolerance);
            item.status = passed ? LightingCheckStatus::Pass : LightingCheckStatus::Fail;

            if (!isRatio(criterion))
            {
                item.actual = convertIlluminance(item.actual, area.unit, criteria.unit);
            }
        }

        result.items.push_back(item);
    }

    return result;
}

bool LightingCodeCheck::parseValue(const QString& text, pdf::PDFReal* value, int* decimals, QString* unit)
{
    static const QRegularExpression expression(QStringLiteral("^\\+?([0-9]*)(\\.([0-9]*))?\\s*(fc|f\\.c\\.|lx|lux)?\\s*(:\\s*1)?$"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = expression.match(text.trimmed());
    if (!match.hasMatch() || (match.captured(1).isEmpty() && match.captured(3).isEmpty()))
    {
        return false;
    }

    bool ok = false;
    const pdf::PDFReal parsedValue = (match.captured(1) + QChar('.') + match.captured(3)).toDouble(&ok);
    if (!ok || !std::isfinite(parsedValue))
    {
        return false;
    }

    if (value)
    {
        *value = parsedValue;
    }
    if (decimals)
    {
        *decimals = int(match.captured(3).size());
    }
    if (unit)
    {
        *unit = LightingCodeCheckHelper::getUnit(match.captured(4));
    }
    return true;
}

LightingCalcAreas LightingCodeCheck::readSummaryTable(const FixtureScheduleTable& table)
{
    using Helper = LightingCodeCheckHelper;
    using Column = Helper::Column;

    LightingCalcAreas areas;

    // Header row: the first row with the average, the maximum and the minimum
    int headerRow = -1;
    std::vector<Column> columns;
    for (int i = 0; i < int(table.size()) && headerRow == -1; ++i)
    {
        std::vector<Column> rowColumns;
        bool hasAverage = false;
        bool hasMinimum = false;
        bool hasMaximum = false;
        for (const QString& cell : table[i])
        {
            const Column column = Helper::getColumn(cell);
            rowColumns.push_back(column);
            hasAverage = hasAverage || column == Column::Average;
            hasMinimum = hasMinimum || column == Column::Minimum;
            hasMaximum = hasMaximum || column == Column::Maximum;
        }

        if (hasAverage && hasMinimum && hasMaximum)
        {
            headerRow = i;
            columns = std::move(rowColumns);
        }
    }

    if (headerRow == -1)
    {
        return areas;
    }

    // Unit written in the headers ("Avg (fc)")
    QString headerUnit;
    for (const QString& cell : table[headerRow])
    {
        if (headerUnit.isEmpty())
        {
            headerUnit = Helper::getUnit(cell);
        }
    }

    // The label is in the column with the header of a label, otherwise in the first other column
    int labelColumn = int(std::find(columns.cbegin(), columns.cend(), Column::Label) - columns.cbegin());
    if (labelColumn == int(columns.size()))
    {
        labelColumn = int(std::find(columns.cbegin(), columns.cend(), Column::Other) - columns.cbegin());
    }

    for (int i = headerRow + 1; i < int(table.size()); ++i)
    {
        const QStringList& row = table[i];

        LightingCalcArea area;
        QString rowUnit;
        int decimals = 0;
        for (int j = 0; j < int(row.size()) && j < int(columns.size()); ++j)
        {
            const QString& cell = row[j];
            if (columns[j] == Column::Units)
            {
                rowUnit = Helper::getUnit(cell);
                continue;
            }

            pdf::PDFReal value = 0.0;
            int valueDecimals = 0;
            QString valueUnit;
            if (!parseValue(cell, &value, &valueDecimals, &valueUnit))
            {
                continue;
            }

            // Min/Avg 0.25 is Avg:Min 4:1
            if ((columns[j] == Column::AverageToMinimum || columns[j] == Column::MaximumToMinimum) && Helper::isInvertedRatio(table[headerRow][j]) && value <= 1.0)
            {
                value = Helper::getRatio(1.0, value);
            }

            switch (columns[j])
            {
                case Column::Average:
                    area.average = value;
                    break;
                case Column::Maximum:
                    area.maximum = value;
                    break;
                case Column::Minimum:
                    area.minimum = value;
                    break;
                case Column::AverageToMinimum:
                    area.averageToMinimum = value;
                    continue;
                case Column::MaximumToMinimum:
                    area.maximumToMinimum = value;
                    continue;
                default:
                    continue;
            }

            decimals = qMax(decimals, valueDecimals);
            if (rowUnit.isEmpty() && !valueUnit.isEmpty())
            {
                rowUnit = valueUnit;
            }
        }

        if (std::isnan(area.average) && std::isnan(area.maximum) && std::isnan(area.minimum))
        {
            // A wrapped label, a row of "N.A." values or other text
            continue;
        }

        if (labelColumn < row.size())
        {
            area.label = row[labelColumn].trimmed();
        }
        if (area.label.isEmpty())
        {
            area.label = Helper::tr("Area %1").arg(areas.size() + 1);
        }

        area.unit = !rowUnit.isEmpty() ? rowUnit : (!headerUnit.isEmpty() ? headerUnit : QStringLiteral("fc"));
        area.decimals = qBound(1, decimals, 2);
        areas.push_back(std::move(area));
    }

    return areas;
}

LightingCriteriaList LightingCodeCheck::getPresets()
{
    using Helper = LightingCodeCheckHelper;

    LightingCriteriaList presets;

    auto add = [&presets](const QString& name, std::initializer_list<std::pair<LightingCriterion, pdf::PDFReal>> limits)
    {
        LightingCriteria criteria;
        criteria.name = name;
        for (const auto& limit : limits)
        {
            criteria.setLimit(limit.first, limit.second);
        }
        presets.push_back(std::move(criteria));
    };

    add(Helper::tr("IES RP-20 parking, basic (Min 0.2 fc, Max:Min 20:1)"),
        { { LightingCriterion::MinimumMinimum, 0.2 }, { LightingCriterion::MaximumMaximumToMinimum, 20.0 } });
    add(Helper::tr("IES RP-20 parking, enhanced security (Min 0.5 fc, Max:Min 15:1)"),
        { { LightingCriterion::MinimumMinimum, 0.5 }, { LightingCriterion::MaximumMaximumToMinimum, 15.0 } });
    add(Helper::tr("Ordinance uniformity (Avg:Min 4:1, Max:Min 20:1)"),
        { { LightingCriterion::MaximumAverageToMinimum, 4.0 }, { LightingCriterion::MaximumMaximumToMinimum, 20.0 } });
    add(Helper::tr("Ordinance parking (Avg 1.0 fc, Avg:Min 4:1)"),
        { { LightingCriterion::MinimumAverage, 1.0 }, { LightingCriterion::MaximumAverageToMinimum, 4.0 } });
    add(Helper::tr("Light trespass at the property line (Max 0.5 fc)"),
        { { LightingCriterion::MaximumMaximum, 0.5 } });

    return presets;
}

QJsonArray LightingCodeCheck::toJson(const LightingCriteriaList& list)
{
    QJsonArray array;
    for (const LightingCriteria& criteria : list)
    {
        array.append(criteria.toJson());
    }
    return array;
}

LightingCriteriaList LightingCodeCheck::fromJson(const QJsonArray& array)
{
    LightingCriteriaList list;
    for (const QJsonValue& value : array)
    {
        if (!value.isObject())
        {
            continue;
        }

        LightingCriteria criteria = LightingCriteria::fromJson(value.toObject());
        if (!criteria.name.trimmed().isEmpty())
        {
            list.push_back(std::move(criteria));
        }
    }
    return list;
}

QString LightingCodeCheck::getCriterionName(LightingCriterion criterion)
{
    using Helper = LightingCodeCheckHelper;

    switch (criterion)
    {
        case LightingCriterion::MinimumAverage:
            return Helper::tr("Average at least");
        case LightingCriterion::MaximumAverage:
            return Helper::tr("Average at most");
        case LightingCriterion::MinimumMinimum:
            return Helper::tr("Minimum at least");
        case LightingCriterion::MaximumMaximum:
            return Helper::tr("Maximum at most");
        case LightingCriterion::MaximumAverageToMinimum:
            return Helper::tr("Avg:Min at most");
        case LightingCriterion::MaximumMaximumToMinimum:
            return Helper::tr("Max:Min at most");
        default:
            break;
    }
    return QString();
}

bool LightingCodeCheck::isRatio(LightingCriterion criterion)
{
    return criterion == LightingCriterion::MaximumAverageToMinimum || criterion == LightingCriterion::MaximumMaximumToMinimum;
}

bool LightingCodeCheck::isLowerLimit(LightingCriterion criterion)
{
    return criterion == LightingCriterion::MinimumAverage || criterion == LightingCriterion::MinimumMinimum;
}

QString LightingCodeCheck::formatRequirement(LightingCriterion criterion, pdf::PDFReal limit, const QString& unit)
{
    using Helper = LightingCodeCheckHelper;

    const QString value = isRatio(criterion) ? Helper::formatLimit(limit) + QStringLiteral(":1") : QString("%1 %2").arg(Helper::formatLimit(limit), unit);
    return (isLowerLimit(criterion) ? Helper::tr("%1 at least %2") : Helper::tr("%1 at most %2")).arg(Helper::getShortName(criterion), value);
}

QString LightingCodeCheck::formatStatus(LightingCheckStatus status)
{
    using Helper = LightingCodeCheckHelper;

    switch (status)
    {
        case LightingCheckStatus::Pass:
            return Helper::tr("PASS");
        case LightingCheckStatus::Fail:
            return Helper::tr("FAIL");
        case LightingCheckStatus::Missing:
            return Helper::tr("CHECK");
    }
    return QString();
}

QString LightingCodeCheck::formatResult(const LightingAreaCheck& check, const QString& unit)
{
    using Helper = LightingCodeCheckHelper;

    const LightingCheckStatus status = check.getStatus();
    if (check.items.empty())
    {
        return Helper::tr("No targets");
    }
    if (status == LightingCheckStatus::Pass)
    {
        return formatStatus(status);
    }

    QStringList details;
    for (const LightingCheckItem& item : check.items)
    {
        if (item.status != status)
        {
            continue;
        }

        const QString name = Helper::getShortName(item.criterion);
        if (item.status == LightingCheckStatus::Missing)
        {
            details << Helper::tr("%1 missing").arg(name);
            continue;
        }

        const QString sign = isLowerLimit(item.criterion) ? QStringLiteral("<") : QStringLiteral(">");
        if (isRatio(item.criterion))
        {
            details << QString("%1 %2 %3 %4").arg(name, Helper::formatFailedRatio(item.actual, item.limit), sign, Helper::formatLimit(item.limit) + QStringLiteral(":1"));
        }
        else
        {
            details << QString("%1 %2 %3 %4 %5").arg(name, QString::number(item.actual, 'f', 2), sign, Helper::formatLimit(item.limit), unit);
        }
    }

    return QString("%1: %2").arg(formatStatus(status), details.join(QLatin1String(", ")));
}

QString LightingCodeCheck::formatValue(pdf::PDFReal value, int decimals)
{
    if (!std::isfinite(value))
    {
        return QStringLiteral("-");
    }
    return QString::number(value, 'f', decimals);
}

QString LightingCodeCheck::formatRatio(pdf::PDFReal ratio)
{
    if (std::isnan(ratio))
    {
        return QStringLiteral("-");
    }
    if (std::isinf(ratio))
    {
        return LightingCodeCheckHelper::tr("Min 0");
    }
    return QString("%1:1").arg(ratio, 0, 'f', 1);
}

QColor LightingCodeCheck::getStatusColor(LightingCheckStatus status)
{
    switch (status)
    {
        case LightingCheckStatus::Pass:
            return getPassColor();
        case LightingCheckStatus::Fail:
            return getFailColor();
        case LightingCheckStatus::Missing:
            return getMissingColor();
    }
    return QColor();
}

LightingTable LightingCodeCheck::createTable(const LightingCalcAreas& areas, const LightingCriteria& criteria)
{
    using Helper = LightingCodeCheckHelper;

    LightingTable table;
    table.title = criteria.name.isEmpty() ? Helper::tr("LIGHTING CODE CHECK") : Helper::tr("LIGHTING CODE CHECK - %1").arg(criteria.name);

    const QString& unit = criteria.unit;

    LightingTableRow header;
    header.bold = true;
    header.cells << Helper::tr("Area")
                 << Helper::tr("Avg (%1)").arg(unit)
                 << Helper::tr("Max (%1)").arg(unit)
                 << Helper::tr("Min (%1)").arg(unit)
                 << Helper::tr("Avg:Min")
                 << Helper::tr("Max:Min")
                 << Helper::tr("Result");
    table.rows.push_back(header);

    // Row of the targets
    auto requirement = [&criteria](LightingCriterion criterion) -> QString
    {
        const pdf::PDFReal limit = criteria.getLimit(criterion);
        if (!(limit > 0.0))
        {
            return QString();
        }
        const QString value = isRatio(criterion) ? Helper::formatLimit(limit) + QStringLiteral(":1") : Helper::formatLimit(limit);
        return (isLowerLimit(criterion) ? Helper::tr("min %1") : Helper::tr("max %1")).arg(value);
    };

    QString averageRequirement = requirement(LightingCriterion::MinimumAverage);
    const QString maximumAverageRequirement = requirement(LightingCriterion::MaximumAverage);
    if (!maximumAverageRequirement.isEmpty())
    {
        averageRequirement = averageRequirement.isEmpty() ? maximumAverageRequirement : averageRequirement + QStringLiteral(", ") + maximumAverageRequirement;
    }

    LightingTableRow targets;
    targets.cells << Helper::tr("Required")
                  << averageRequirement
                  << requirement(LightingCriterion::MaximumMaximum)
                  << requirement(LightingCriterion::MinimumMinimum)
                  << requirement(LightingCriterion::MaximumAverageToMinimum)
                  << requirement(LightingCriterion::MaximumMaximumToMinimum)
                  << QString();
    table.rows.push_back(targets);

    for (const LightingCalcArea& area : areas)
    {
        const LightingAreaCheck areaCheck = check(area, criteria);
        const LightingCheckStatus status = areaCheck.getStatus();

        QString result = formatStatus(status);
        if (status != LightingCheckStatus::Pass && !areaCheck.items.empty())
        {
            QStringList names;
            for (const LightingCheckItem& item : areaCheck.items)
            {
                const QString name = Helper::getShortName(item.criterion);
                if (item.status == status && !names.contains(name))
                {
                    names << name;
                }
            }
            result = QString("%1 (%2)").arg(result, names.join(QLatin1String(", ")));
        }
        else if (areaCheck.items.empty())
        {
            result = formatResult(areaCheck, unit);
        }

        LightingTableRow row;
        row.cells << area.label
                  << formatValue(convertIlluminance(area.average, area.unit, unit), area.decimals)
                  << formatValue(convertIlluminance(area.maximum, area.unit, unit), area.decimals)
                  << formatValue(convertIlluminance(area.minimum, area.unit, unit), area.decimals)
                  << formatRatio(area.getAverageToMinimum())
                  << formatRatio(area.getMaximumToMinimum())
                  << result;
        row.cellColors.resize(row.cells.size());
        row.cellColors.back() = getStatusColor(status);
        table.rows.push_back(row);
    }

    return table;
}

}   // namespace pdfplugin
