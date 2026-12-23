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

#ifndef PDFVOLTAGEDROP_H
#define PDFVOLTAGEDROP_H

#include "pdfglobal.h"
#include "pdfmarkupslist.h"

#include <QJsonObject>
#include <QStringList>

#include <vector>

namespace pdf
{

/// Settings of the sizing of the wire of the circuits, kept in the price library
/// (the private rate file)
struct PDF4QTLIBCORESHARED_EXPORT PDFWireSizingSettings
{
    PDFReal voltage = 240.0;            ///< Voltage of the circuits (line to line for three phases)
    int phases = 1;                     ///< 1 or 3
    PDFReal maxDropPercent = 3.0;       ///< Allowed voltage drop
    PDFReal wattsPerFixture = 150.0;    ///< Load of a fixture of a circuit without its own load
    bool aluminum = false;              ///< Aluminum conductors (copper otherwise)
    QString smallestSize = QStringLiteral("#12");  ///< Smallest wire used
    QString largestSize = QStringLiteral("#2");    ///< Largest wire the company pulls - a circuit needing more gets a warning

    bool operator==(const PDFWireSizingSettings&) const = default;

    bool isDefault() const { return *this == PDFWireSizingSettings(); }

    QJsonObject toJson() const;
    static PDFWireSizingSettings fromJson(const QJsonObject& object);
};

/// Wire of one circuit of the conduit / wire runs
struct PDF4QTLIBCORESHARED_EXPORT PDFCircuitSizing
{
    QString panel;
    QString circuit;
    QString run;                    ///< Name of the run, if it has no circuit number (the runs are sized one by one)
    int fixtures = 0;               ///< Fixtures (drops) of the circuit
    PDFReal length = 0.0;           ///< One way length of the circuit (ft): conduit of its runs with the homerun
    PDFReal amps = 0.0;             ///< Load of the circuit (0 = unknown, the circuit is not sized)
    bool ownLoad = false;           ///< The load is the property Load of a run (otherwise fixtures x watts)
    QString drawnSize;              ///< Conductor size of the runs
    PDFReal drawnDropPercent = qQNaN(); ///< Voltage drop with the size of the runs (NaN, if the size is not known)
    QString recommendedSize;        ///< Smallest wire within the allowed drop (empty, if the circuit is not sized or no wire of the table is enough)
    PDFReal recommendedDropPercent = qQNaN();
    bool ampacityGoverns = false;   ///< A smaller wire would be enough for the voltage drop, but it doesn't carry the load
    bool beyondLargest = false;     ///< The circuit needs a wire larger than the largest wire of the settings
    QString warning;                ///< Problem of the circuit (empty, if there is none)

    /// Returns the name of the circuit ("LP-1 / 3", "3", "(no circuit) E-101, run 2")
    QString getName() const;
};

using PDFCircuitSizings = std::vector<PDFCircuitSizing>;

/// Voltage drop, ampacity and the sizes of the wire of the circuits.
///
/// Drop = 2 x K x I x L / CM for one phase and sqrt(3) x K x I x L / CM for three
/// phases, where K is 12.9 (copper) or 21.2 (aluminum) ohm circular mils per foot,
/// I the load in amperes, L the one way length in feet and CM the area of the wire in
/// circular mils. The whole load is taken at the end of the circuit, so the result
/// is on the safe side for fixtures spread along the run.
///
/// The wire also has to carry the load: 125 % of it (lighting is a continuous load) is
/// at most the allowable ampacity at 75 deg C of the National Electrical Code with the
/// limits of the overcurrent protection of the small wires (#14 to #10). Corrections
/// for the temperature and for more than three conductors in a conduit are not included.
class PDF4QTLIBCORESHARED_EXPORT PDFVoltageDrop
{
public:
    PDFVoltageDrop() = delete;

    struct WireSize
    {
        QString name;           ///< "#12", "1/0", "250 kcmil"
        PDFReal circularMils = 0.0;
        PDFReal copperAmps = 0.0;   ///< Allowable load of the copper wire in amperes
        PDFReal aluminumAmps = 0.0; ///< Allowable load of the aluminum wire in amperes (0 = not used)
    };

    /// Wire sizes from #14 to 1000 kcmil, the smallest first
    static const std::vector<WireSize>& getWireSizes();

    /// Returns the index of the wire size ("#10", "10", "10 AWG", "1/0", "250 kcmil", "250 MCM"), or -1
    static int findWireSize(const QString& text);

    /// Returns the load in amperes of the watts
    static PDFReal getAmps(const PDFWireSizingSettings& settings, PDFReal watts);

    /// Returns the voltage drop in volts
    static PDFReal getDropVolts(const PDFWireSizingSettings& settings, int sizeIndex, PDFReal amps, PDFReal length);

    /// Returns the voltage drop in percent of the voltage
    static PDFReal getDropPercent(const PDFWireSizingSettings& settings, int sizeIndex, PDFReal amps, PDFReal length);

    /// Returns the allowable load of the wire in amperes (NaN for an invalid index)
    static PDFReal getAmpacity(const PDFWireSizingSettings& settings, int sizeIndex);

    /// Returns true, if the wire carries the load as a continuous load
    static bool isAmpacitySufficient(const PDFWireSizingSettings& settings, int sizeIndex, PDFReal amps);

    /// Returns the index of the smallest wire (not smaller than the smallest size of the
    /// settings) which carries the load within the allowed drop, or -1, if no wire of the
    /// table is enough
    static int getSmallestSize(const PDFWireSizingSettings& settings, PDFReal amps, PDFReal length);

    /// Sizes the wire of a circuit
    static void sizeCircuit(const PDFWireSizingSettings& settings, PDFCircuitSizing& sizing);

    /// Sizes the circuits of the runs of the markups. The load of a circuit is the
    /// largest property Load (amperes) of its runs, otherwise its fixtures times the
    /// watts per fixture of the settings. Runs without a circuit number are not one
    /// circuit, each of them is sized alone.
    static PDFCircuitSizings sizeCircuits(const PDFMarkupsListItems& markups, const PDFWireSizingSettings& settings);

    /// Table of the circuits (header first)
    static std::vector<QStringList> createTable(const PDFCircuitSizings& sizings);

    /// Warnings of the circuits
    static QStringList getWarnings(const PDFCircuitSizings& sizings);

    /// Load of the lighting is continuous, the wire is sized for 125 % of it
    static constexpr PDFReal CONTINUOUS_LOAD_FACTOR = 1.25;

    /// Name of the property of a run with the load of its circuit in amperes
    static constexpr const char* LOAD_PROPERTY = "Load";
};

}   // namespace pdf

#endif // PDFVOLTAGEDROP_H
