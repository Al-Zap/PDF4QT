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

#include "pdfvoltagedrop.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffruns.h"
#include "pdfutils.h"

#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace pdf
{

QJsonObject PDFWireSizingSettings::toJson() const
{
    QJsonObject object;
    object["voltage"] = voltage;
    object["phases"] = phases;
    object["maxDropPercent"] = maxDropPercent;
    object["wattsPerFixture"] = wattsPerFixture;
    object["aluminum"] = aluminum;
    object["smallestSize"] = smallestSize;
    object["largestSize"] = largestSize;
    return object;
}

PDFWireSizingSettings PDFWireSizingSettings::fromJson(const QJsonObject& object)
{
    PDFWireSizingSettings settings;
    auto read = [&object](const char* key, PDFReal defaultValue, PDFReal minimum, PDFReal maximum)
    {
        const PDFReal value = object[key].toDouble(defaultValue);
        return std::isfinite(value) ? qBound(minimum, value, maximum) : defaultValue;
    };
    settings.voltage = read("voltage", settings.voltage, 1.0, 100000.0);
    settings.phases = object["phases"].toInt(1) == 3 ? 3 : 1;
    settings.maxDropPercent = read("maxDropPercent", settings.maxDropPercent, 0.1, 100.0);
    settings.wattsPerFixture = read("wattsPerFixture", settings.wattsPerFixture, 0.0, 1e6);
    settings.aluminum = object["aluminum"].toBool();
    const QString smallestSize = object["smallestSize"].toString();
    const QString largestSize = object["largestSize"].toString();
    if (PDFVoltageDrop::findWireSize(smallestSize) >= 0)
    {
        settings.smallestSize = PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::findWireSize(smallestSize)].name;
    }
    if (PDFVoltageDrop::findWireSize(largestSize) >= 0)
    {
        settings.largestSize = PDFVoltageDrop::getWireSizes()[PDFVoltageDrop::findWireSize(largestSize)].name;
    }
    return settings;
}

QString PDFCircuitSizing::getName() const
{
    const QString circuitName = circuit.isEmpty() ? QString("%1 %2").arg(PDFTranslationContext::tr("(no circuit)"), run).trimmed() : circuit;
    return panel.isEmpty() ? circuitName : PDFTranslationContext::tr("%1 / %2").arg(panel, circuitName);
}

const std::vector<PDFVoltageDrop::WireSize>& PDFVoltageDrop::getWireSizes()
{
    // Areas of the conductors of NEC chapter 9, table 8, ampacities at 75 deg C of table 310.16,
    // #14 to #10 limited by the overcurrent protection of 240.4(D)
    static const std::vector<WireSize> sizes = { { QStringLiteral("#14"), 4110.0, 15.0, 0.0 }, { QStringLiteral("#12"), 6530.0, 20.0, 15.0 }, { QStringLiteral("#10"), 10380.0, 30.0, 25.0 },
                                                 { QStringLiteral("#8"), 16510.0, 50.0, 40.0 }, { QStringLiteral("#6"), 26240.0, 65.0, 50.0 }, { QStringLiteral("#4"), 41740.0, 85.0, 65.0 },
                                                 { QStringLiteral("#3"), 52620.0, 100.0, 75.0 }, { QStringLiteral("#2"), 66360.0, 115.0, 90.0 }, { QStringLiteral("#1"), 83690.0, 130.0, 100.0 },
                                                 { QStringLiteral("1/0"), 105600.0, 150.0, 120.0 }, { QStringLiteral("2/0"), 133100.0, 175.0, 135.0 }, { QStringLiteral("3/0"), 167800.0, 200.0, 155.0 },
                                                 { QStringLiteral("4/0"), 211600.0, 230.0, 180.0 }, { QStringLiteral("250 kcmil"), 250000.0, 255.0, 205.0 }, { QStringLiteral("300 kcmil"), 300000.0, 285.0, 230.0 },
                                                 { QStringLiteral("350 kcmil"), 350000.0, 310.0, 250.0 }, { QStringLiteral("400 kcmil"), 400000.0, 335.0, 270.0 }, { QStringLiteral("500 kcmil"), 500000.0, 380.0, 310.0 },
                                                 { QStringLiteral("600 kcmil"), 600000.0, 420.0, 340.0 }, { QStringLiteral("750 kcmil"), 750000.0, 475.0, 385.0 }, { QStringLiteral("1000 kcmil"), 1000000.0, 545.0, 445.0 } };
    return sizes;
}

int PDFVoltageDrop::findWireSize(const QString& text)
{
    QString key = text.toUpper();
    key.remove(QRegularExpression(QStringLiteral("AWG|KCMIL|MCM|[#\\s]")));
    if (key.isEmpty())
    {
        return -1;
    }

    const std::vector<WireSize>& sizes = getWireSizes();
    for (size_t i = 0; i < sizes.size(); ++i)
    {
        QString sizeKey = sizes[i].name.toUpper();
        sizeKey.remove(QRegularExpression(QStringLiteral("KCMIL|[#\\s]")));
        if (sizeKey == key)
        {
            return int(i);
        }
    }
    return -1;
}

PDFReal PDFVoltageDrop::getAmps(const PDFWireSizingSettings& settings, PDFReal watts)
{
    if (!(settings.voltage > 0.0))
    {
        return 0.0;
    }
    return settings.phases == 3 ? watts / (std::numbers::sqrt3 * settings.voltage) : watts / settings.voltage;
}

PDFReal PDFVoltageDrop::getDropVolts(const PDFWireSizingSettings& settings, int sizeIndex, PDFReal amps, PDFReal length)
{
    const std::vector<WireSize>& sizes = getWireSizes();
    if (sizeIndex < 0 || size_t(sizeIndex) >= sizes.size())
    {
        return qQNaN();
    }

    const PDFReal resistivity = settings.aluminum ? 21.2 : 12.9;
    const PDFReal factor = settings.phases == 3 ? std::numbers::sqrt3 : 2.0;
    return factor * resistivity * amps * length / sizes[sizeIndex].circularMils;
}

PDFReal PDFVoltageDrop::getDropPercent(const PDFWireSizingSettings& settings, int sizeIndex, PDFReal amps, PDFReal length)
{
    return settings.voltage > 0.0 ? getDropVolts(settings, sizeIndex, amps, length) / settings.voltage * 100.0 : qQNaN();
}

PDFReal PDFVoltageDrop::getAmpacity(const PDFWireSizingSettings& settings, int sizeIndex)
{
    const std::vector<WireSize>& sizes = getWireSizes();
    if (sizeIndex < 0 || size_t(sizeIndex) >= sizes.size())
    {
        return qQNaN();
    }
    return settings.aluminum ? sizes[sizeIndex].aluminumAmps : sizes[sizeIndex].copperAmps;
}

bool PDFVoltageDrop::isAmpacitySufficient(const PDFWireSizingSettings& settings, int sizeIndex, PDFReal amps)
{
    return CONTINUOUS_LOAD_FACTOR * amps <= getAmpacity(settings, sizeIndex) + 1e-9;
}

int PDFVoltageDrop::getSmallestSize(const PDFWireSizingSettings& settings, PDFReal amps, PDFReal length)
{
    const std::vector<WireSize>& sizes = getWireSizes();
    for (int i = qMax(0, findWireSize(settings.smallestSize)); i < int(sizes.size()); ++i)
    {
        if (getDropPercent(settings, i, amps, length) <= settings.maxDropPercent + 1e-9 && isAmpacitySufficient(settings, i, amps))
        {
            return i;
        }
    }
    return -1;
}

void PDFVoltageDrop::sizeCircuit(const PDFWireSizingSettings& settings, PDFCircuitSizing& sizing)
{
    sizing.recommendedSize.clear();
    sizing.recommendedDropPercent = qQNaN();
    sizing.drawnDropPercent = qQNaN();
    sizing.beyondLargest = false;
    sizing.ampacityGoverns = false;
    sizing.warning.clear();
    if (!(sizing.amps > 0.0) || !(sizing.length > 0.0))
    {
        return;
    }

    const std::vector<WireSize>& sizes = getWireSizes();
    const QString loadText = PDFTranslationContext::tr("%1 A over %2 ft").arg(PDFMarkupsList::formatValue(sizing.amps), PDFMarkupsList::formatValue(sizing.length));
    const int drawnIndex = findWireSize(sizing.drawnSize);
    if (drawnIndex >= 0)
    {
        sizing.drawnDropPercent = getDropPercent(settings, drawnIndex, sizing.amps, sizing.length);
    }

    const int largestIndex = findWireSize(settings.largestSize);
    const int recommendedIndex = getSmallestSize(settings, sizing.amps, sizing.length);
    if (recommendedIndex >= 0)
    {
        sizing.recommendedSize = sizes[recommendedIndex].name;
        sizing.recommendedDropPercent = getDropPercent(settings, recommendedIndex, sizing.amps, sizing.length);
    }

    const int smallestIndex = qMax(0, findWireSize(settings.smallestSize));
    const int previousIndex = (recommendedIndex >= 0 ? recommendedIndex : int(sizes.size())) - 1;
    sizing.ampacityGoverns = previousIndex >= smallestIndex && getDropPercent(settings, previousIndex, sizing.amps, sizing.length) <= settings.maxDropPercent + 1e-9;

    if (recommendedIndex < 0 || (largestIndex >= 0 && recommendedIndex > largestIndex))
    {
        sizing.beyondLargest = true;
        const QString needed = recommendedIndex >= 0 ? sizes[recommendedIndex].name : PDFTranslationContext::tr("more than %1").arg(sizes.back().name);
        sizing.warning = sizing.ampacityGoverns ? PDFTranslationContext::tr("Circuit %1: %2 needs %3 to carry the load, larger than the largest wire %4 - split the circuit or raise the voltage.")
                                                  .arg(sizing.getName(), loadText, needed, settings.largestSize)
                                                : PDFTranslationContext::tr("Circuit %1: %2 needs %3 for a voltage drop of %4 %, larger than the largest wire %5 - split the circuit, shorten the run or raise the voltage.")
                                                  .arg(sizing.getName(), loadText, needed, PDFMarkupsList::formatValue(settings.maxDropPercent), settings.largestSize);
    }
    else if (drawnIndex >= 0 && !isAmpacitySufficient(settings, drawnIndex, sizing.amps))
    {
        sizing.warning = PDFTranslationContext::tr("Circuit %1: %2 is more than %3 carries (%4 A, continuous load x %5) - use %6.")
                         .arg(sizing.getName(), loadText, sizes[drawnIndex].name, PDFMarkupsList::formatValue(getAmpacity(settings, drawnIndex)),
                              PDFMarkupsList::formatValue(CONTINUOUS_LOAD_FACTOR), sizing.recommendedSize);
    }
    else if (drawnIndex >= 0 && sizing.drawnDropPercent > settings.maxDropPercent + 1e-9)
    {
        sizing.warning = PDFTranslationContext::tr("Circuit %1: %2 on %3 is a voltage drop of %4 % (limit %5 %) - use %6.")
                         .arg(sizing.getName(), loadText, sizes[drawnIndex].name, QString::number(sizing.drawnDropPercent, 'f', 1),
                              PDFMarkupsList::formatValue(settings.maxDropPercent), sizing.recommendedSize);
    }
}

PDFCircuitSizings PDFVoltageDrop::sizeCircuits(const PDFMarkupsListItems& markups, const PDFWireSizingSettings& settings)
{
    PDFCircuitSizings sizings;
    auto getKey = [](const QString& panel, const QString& circuit) { return panel.simplified().toCaseFolded() + QLatin1Char('\n') + circuit.simplified().toCaseFolded(); };

    // Own load of a run in amperes (0 = none)
    auto getLoad = [](const PDFMarkupsListItem& item)
    {
        const PDFTakeoffFormulaContext context(item);
        bool found = false;
        const PDFTakeoffFormulaContext::Value value = context.getPropertyValue(QString::fromLatin1(LOAD_PROPERTY), found);
        PDFReal load = 0.0;
        return found && value.toNumber(load) && std::isfinite(load) && load > 0.0 ? load : 0.0;
    };

    // Circuits in the order of their totals (panel and circuit in the natural order)
    for (const PDFTakeoffCircuitTotal& total : PDFTakeoffRuns::createCircuitTotals(markups))
    {
        if (total.circuit.trimmed().isEmpty())
        {
            // Runs, which nobody has numbered yet, are not one circuit
            continue;
        }
        PDFCircuitSizing sizing;
        sizing.panel = total.panel;
        sizing.circuit = total.circuit;
        sizing.fixtures = total.drops;
        sizing.length = total.conduitLength;
        sizing.drawnSize = total.conductorSize;
        sizings.push_back(std::move(sizing));
    }

    // Own loads of the runs
    for (const PDFMarkupsListItem& item : markups)
    {
        if (!item.takeoffRun)
        {
            continue;
        }

        const PDFTakeoffRuns::RunValues values = PDFTakeoffRuns::getRunValues(item);
        const PDFReal load = getLoad(item);
        if (!(load > 0.0))
        {
            continue;
        }

        if (values.circuit.trimmed().isEmpty())
        {
            continue;
        }

        const QString key = getKey(values.panel, values.circuit);
        for (PDFCircuitSizing& sizing : sizings)
        {
            if (getKey(sizing.panel, sizing.circuit) == key)
            {
                sizing.amps = qMax(sizing.amps, load);
                sizing.ownLoad = true;
                break;
            }
        }
    }

    // Runs without a circuit number one by one
    std::map<QString, int> runNumbers;
    for (const PDFMarkupsListItem& item : markups)
    {
        if (!item.takeoffRun)
        {
            continue;
        }

        const PDFTakeoffRuns::RunValues values = PDFTakeoffRuns::getRunValues(item);
        if (!values.circuit.trimmed().isEmpty())
        {
            continue;
        }

        const QString sheet = item.sheet.isEmpty() ? PDFTranslationContext::tr("page %1").arg(item.pageIndex + 1) : item.sheet;
        PDFCircuitSizing sizing;
        sizing.panel = values.panel;
        sizing.run = PDFTranslationContext::tr("%1, run %2").arg(sheet).arg(++runNumbers[sheet]);
        sizing.fixtures = values.drops;
        sizing.length = values.conduitLength;
        sizing.drawnSize = values.conductorSize;
        const PDFReal load = getLoad(item);
        sizing.ownLoad = load > 0.0;
        sizing.amps = load;
        sizings.push_back(std::move(sizing));
    }

    for (PDFCircuitSizing& sizing : sizings)
    {
        if (!sizing.ownLoad)
        {
            sizing.amps = getAmps(settings, sizing.fixtures * settings.wattsPerFixture);
        }
        sizeCircuit(settings, sizing);
    }

    return sizings;
}

std::vector<QStringList> PDFVoltageDrop::createTable(const PDFCircuitSizings& sizings)
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Panel"), PDFTranslationContext::tr("Circuit"), PDFTranslationContext::tr("Fixtures"),
                      PDFTranslationContext::tr("Length (ft)"), PDFTranslationContext::tr("Load (A)"), PDFTranslationContext::tr("Wire Drawn"),
                      PDFTranslationContext::tr("Drop (%)"), PDFTranslationContext::tr("Wire Needed"), PDFTranslationContext::tr("Drop (%)") });

    auto formatPercent = [](PDFReal value) { return std::isfinite(value) ? QString::number(value, 'f', 1) : QString(); };
    for (const PDFCircuitSizing& sizing : sizings)
    {
        QString needed = sizing.recommendedSize;
        if (sizing.amps > 0.0 && sizing.length > 0.0 && needed.isEmpty())
        {
            needed = PDFTranslationContext::tr("more than %1").arg(getWireSizes().back().name);
        }
        table.push_back({ sizing.panel,
                          sizing.circuit.isEmpty() ? QString("%1 %2").arg(PDFTranslationContext::tr("(no circuit)"), sizing.run).trimmed() : sizing.circuit,
                          QString::number(sizing.fixtures),
                          QString::number(sizing.length, 'f', 0),
                          sizing.amps > 0.0 ? QString::number(sizing.amps, 'f', 1) : QString(),
                          sizing.drawnSize,
                          formatPercent(sizing.drawnDropPercent),
                          needed,
                          formatPercent(sizing.recommendedDropPercent) });
    }
    return table;
}

QStringList PDFVoltageDrop::getWarnings(const PDFCircuitSizings& sizings)
{
    QStringList warnings;
    for (const PDFCircuitSizing& sizing : sizings)
    {
        if (!sizing.warning.isEmpty())
        {
            warnings << sizing.warning;
        }
    }
    return warnings;
}

}   // namespace pdf
