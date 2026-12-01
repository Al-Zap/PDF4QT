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


#ifndef LIGHTINGCODECHECK_H
#define LIGHTINGCODECHECK_H

#include "fixtureschedule.h"
#include "footcandlestats.h"
#include "lightingtable.h"

#include <QJsonArray>
#include <QJsonObject>

#include <array>
#include <limits>

namespace pdfplugin
{

/// Photometric values of one calculation area: a row of the statistics table
/// printed on the plan by the lighting software (AGi32 "Calculation Summary",
/// Visual "Statistics"), the statistics of the calculation points of an area,
/// or values typed by the user. Missing values are NaN.
struct LightingCalcArea
{
    QString label;
    pdf::PDFReal average = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    pdf::PDFReal maximum = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    pdf::PDFReal minimum = std::numeric_limits<pdf::PDFReal>::quiet_NaN();

    /// Ratios written in the table (NaN when the table has none, then they
    /// are computed from the average, the maximum and the minimum)
    pdf::PDFReal averageToMinimum = std::numeric_limits<pdf::PDFReal>::quiet_NaN();
    pdf::PDFReal maximumToMinimum = std::numeric_limits<pdf::PDFReal>::quiet_NaN();

    /// Unit of the illuminance values ("fc" or "lx")
    QString unit = QStringLiteral("fc");

    /// Count of the decimal places used to display the values
    int decimals = 1;

    bool operator==(const LightingCalcArea&) const = default;

    /// Returns the ratio Avg:Min. It is the value of the table, if it has one,
    /// otherwise it is computed. A zero minimum gives an infinite ratio, NaN
    /// is returned, when the values are missing.
    pdf::PDFReal getAverageToMinimum() const;

    /// Returns the ratio Max:Min (see getAverageToMinimum)
    pdf::PDFReal getMaximumToMinimum() const;

    /// Creates the area from the statistics of the calculation points
    static LightingCalcArea fromStatistics(const FootcandleStatistics& statistics, const QString& label, const QString& unit);
};

using LightingCalcAreas = std::vector<LightingCalcArea>;

/// Requirement of a lighting code (an IES recommendation, an ordinance)
enum class LightingCriterion
{
    MinimumAverage,             ///< Average at least the limit
    MaximumAverage,             ///< Average at most the limit
    MinimumMinimum,             ///< Minimum at least the limit
    MaximumMaximum,             ///< Maximum at most the limit
    MaximumAverageToMinimum,    ///< Avg:Min at most the limit
    MaximumMaximumToMinimum,    ///< Max:Min at most the limit
    Count
};

/// Targets of a lighting code. A limit equal to zero is not checked.
struct LightingCriteria
{
    QString name;

    /// Unit of the illuminance limits ("fc" or "lx")
    QString unit = QStringLiteral("fc");

    std::array<pdf::PDFReal, size_t(LightingCriterion::Count)> limits = { };

    bool operator==(const LightingCriteria&) const = default;

    pdf::PDFReal getLimit(LightingCriterion criterion) const { return limits[size_t(criterion)]; }
    void setLimit(LightingCriterion criterion, pdf::PDFReal limit) { limits[size_t(criterion)] = limit; }

    /// Returns true, if at least one limit is checked
    bool hasLimits() const;

    QJsonObject toJson() const;
    static LightingCriteria fromJson(const QJsonObject& object);
};

using LightingCriteriaList = std::vector<LightingCriteria>;

/// Result of a single criterion or of an area
enum class LightingCheckStatus
{
    Pass,
    Fail,
    Missing     ///< The value is not known (not in the table), it can't be checked
};

/// Result of a single criterion of an area
struct LightingCheckItem
{
    LightingCriterion criterion = LightingCriterion::MinimumAverage;
    LightingCheckStatus status = LightingCheckStatus::Missing;

    /// Value of the area (in the unit of the criteria for the illuminance)
    pdf::PDFReal actual = 0.0;
    pdf::PDFReal limit = 0.0;
};

/// Result of an area
struct LightingAreaCheck
{
    std::vector<LightingCheckItem> items;

    /// Fail, if any criterion fails, Missing, if a criterion can't be checked
    /// (or there are no criteria), otherwise Pass
    LightingCheckStatus getStatus() const;
};

/// Checks the photometric values of the calculation areas against the targets
/// of a lighting code and reads the statistics tables printed on the plans
class LightingCodeCheck
{
public:
    LightingCodeCheck() = delete;

    /// Checks the area. Illuminance limits are converted to the unit of the area.
    static LightingAreaCheck check(const LightingCalcArea& area, const LightingCriteria& criteria);

    /// Reads the calculation areas of a statistics table read from the sheet
    /// (by FixtureSchedule::readTable). The header row has the columns Avg,
    /// Max and Min (and optionally Avg/Min, Max/Min and the units), the label
    /// of an area is in the first other column. Rows without values ("N.A.")
    /// are skipped. Returns nothing, if there is no such header.
    static LightingCalcAreas readSummaryTable(const FixtureScheduleTable& table);

    /// Parses a value of the statistics table: "2.7", "2.7 fc", "12.8:1", "4".
    /// \param text Text of the cell
    /// \param value Parsed value
    /// \param decimals Count of the decimal places
    /// \param unit Unit written after the value ("fc", "lx" or empty)
    static bool parseValue(const QString& text, pdf::PDFReal* value, int* decimals, QString* unit);

    /// Returns the built-in presets (IES recommendations and the usual limits of ordinances)
    static LightingCriteriaList getPresets();

    static QJsonArray toJson(const LightingCriteriaList& list);
    static LightingCriteriaList fromJson(const QJsonArray& array);

    /// Returns the name of the criterion ("Min. average")
    static QString getCriterionName(LightingCriterion criterion);

    /// Returns true, if the criterion is a ratio (not an illuminance)
    static bool isRatio(LightingCriterion criterion);

    /// Returns true, if the criterion is a lower limit
    static bool isLowerLimit(LightingCriterion criterion);

    /// Returns the text of the requirement ("Avg at least 1.0 fc", "Max:Min at most 20:1")
    static QString formatRequirement(LightingCriterion criterion, pdf::PDFReal limit, const QString& unit);

    /// Returns the text of the result of an area ("PASS", "FAIL: Avg:Min 5.4:1 > 4.0:1")
    static QString formatResult(const LightingAreaCheck& check, const QString& unit);

    /// Returns the text of the status ("PASS", "FAIL", "CHECK")
    static QString formatStatus(LightingCheckStatus status);

    /// Formats a value of the area ("2.7", "-" for a missing value)
    static QString formatValue(pdf::PDFReal value, int decimals);

    /// Formats a ratio ("4.0:1", "-" for a missing value, "Min 0" for an infinite ratio)
    static QString formatRatio(pdf::PDFReal ratio);

    /// Converts the illuminance between the units "fc" and "lx"
    static pdf::PDFReal convertIlluminance(pdf::PDFReal value, const QString& fromUnit, const QString& toUnit);

    /// Creates the table of the code check placed on the sheet
    static LightingTable createTable(const LightingCalcAreas& areas, const LightingCriteria& criteria);

    /// Color of a passed area in the table and in the dialog
    static QColor getPassColor() { return QColor(0, 128, 0); }

    /// Color of a failed area
    static QColor getFailColor() { return QColor(200, 0, 0); }

    /// Color of an area, which can't be checked
    static QColor getMissingColor() { return QColor(170, 110, 0); }

    static QColor getStatusColor(LightingCheckStatus status);

    /// Lux per footcandle
    static constexpr pdf::PDFReal LUX_PER_FOOTCANDLE = 10.763910417;
};

}   // namespace pdfplugin

#endif // LIGHTINGCODECHECK_H
