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

#include "dimensionunits.h"

#include "pdfmeasure.h"

#include <QLocale>
#include <QtMath>

#include <algorithm>
#include <numeric>
#include <utility>

namespace dimensionunits
{

// Conversion factors from a single point of the default user space
// to the given unit. Feet, yards and miles are derived from inches,
// so they are exact.
constexpr pdf::PDFReal POINT_TO_FOOT = pdf::PDF_POINT_TO_INCH / 12.0;
constexpr pdf::PDFReal POINT_TO_YARD = pdf::PDF_POINT_TO_INCH / 36.0;
constexpr pdf::PDFReal POINT_TO_MILE = pdf::PDF_POINT_TO_INCH / 63360.0;
constexpr pdf::PDFReal POINT_TO_CENTIMETER = pdf::PDF_POINT_TO_MM * 0.1;
constexpr pdf::PDFReal POINT_TO_METER = pdf::PDF_POINT_TO_MM * 0.001;
constexpr pdf::PDFReal POINT_TO_KILOMETER = pdf::PDF_POINT_TO_MM * 0.000001;

constexpr pdf::PDFReal square(pdf::PDFReal value)
{
    return value * value;
}

/// Formats the number so that it is readable - the trailing zeros
/// of the fractional part are removed
QString formatScaleNumber(pdf::PDFReal value)
{
    QLocale locale;
    QString text = locale.toString(value, 'f', 4);
    const QString decimalPoint = locale.decimalPoint();

    if (text.contains(decimalPoint))
    {
        while (text.endsWith(QChar('0')))
        {
            text.chop(1);
        }
        if (text.endsWith(decimalPoint))
        {
            text.chop(decimalPoint.size());
        }
    }

    return text;
}

/// Translates the symbol of a unit. The symbols have always been translated
/// in the context of DimensionTool, so the context is kept here, even though
/// the units themselves live in another class now.
QString translateUnit(const char* symbol)
{
    return QCoreApplication::translate("DimensionTool", symbol);
}

const DimensionUnit* findUnit(const DimensionUnits& units, const QByteArray& id)
{
    auto it = std::find_if(units.cbegin(), units.cend(), [&id](const DimensionUnit& unit) { return unit.id == id; });
    return it != units.cend() ? &*it : nullptr;
}

}   // namespace dimensionunits

using namespace dimensionunits;

DimensionUnits DimensionUnit::getLengthUnits()
{
    DimensionUnits units;

    units.emplace_back("pt", 1.0, translateUnit("pt"));
    units.emplace_back("in", pdf::PDF_POINT_TO_INCH, translateUnit("in"));
    units.emplace_back("mm", pdf::PDF_POINT_TO_MM, translateUnit("mm"));
    units.emplace_back("cm", POINT_TO_CENTIMETER, translateUnit("cm"));
    units.emplace_back("m", POINT_TO_METER, translateUnit("m"));
    units.emplace_back("ft", POINT_TO_FOOT, translateUnit("ft"));
    units.emplace_back(FEET_AND_INCHES_ID, POINT_TO_FOOT, translateUnit("ft-in"));
    units.emplace_back("yd", POINT_TO_YARD, translateUnit("yd"));
    units.emplace_back("km", POINT_TO_KILOMETER, translateUnit("km"));
    units.emplace_back("mi", POINT_TO_MILE, translateUnit("mi"));

    return units;
}

bool DimensionUnit::isFeetAndInches() const
{
    return id == FEET_AND_INCHES_ID;
}

QString DimensionUnit::formatLength(pdf::PDFReal value, int decimals) const
{
    if (isFeetAndInches())
    {
        return formatFeetAndInches(value);
    }

    return QString("%1 %2").arg(QLocale().toString(value, 'f', decimals), symbol);
}

int DimensionUnit::getAreaDecimals() const
{
    const pdf::PDFReal squareMeters = scale > 0.0 ? square(POINT_TO_METER) / scale : 0.0;
    return squareMeters > 100000.0 ? 6 : (squareMeters > 1000.0 ? 4 : 2);
}

QString DimensionUnit::formatFeetAndInches(pdf::PDFReal feet, int denominator)
{
    if (!qIsFinite(feet))
    {
        return QString();
    }

    denominator = qMax(1, denominator);

    // Rounded to the nearest fraction of an inch first, so a value like
    // 11' 11.99" becomes 12'-0" and never 11'-12"
    const qint64 fractions = qRound64(qAbs(feet) * 12.0 * denominator);
    const qint64 fractionsPerFoot = 12 * qint64(denominator);
    const qint64 wholeFeet = fractions / fractionsPerFoot;
    const qint64 remainder = fractions % fractionsPerFoot;
    const qint64 wholeInches = remainder / denominator;
    qint64 numerator = remainder % denominator;
    qint64 reducedDenominator = denominator;

    if (numerator > 0)
    {
        const qint64 divisor = std::gcd(numerator, reducedDenominator);
        numerator /= divisor;
        reducedDenominator /= divisor;
    }

    QString inches = QString::number(wholeInches);
    if (numerator > 0)
    {
        inches += QString(" %1/%2").arg(numerator).arg(reducedDenominator);
    }

    const QString sign = (feet < 0.0 && fractions > 0) ? QString("-") : QString();
    return QString("%1%2'-%3\"").arg(sign).arg(wholeFeet).arg(inches);
}

DimensionUnits DimensionUnit::getAreaUnits()
{
    DimensionUnits units;

    units.emplace_back("sqpt", 1.0, translateUnit("sq. pt"));
    units.emplace_back("sqin", square(pdf::PDF_POINT_TO_INCH), translateUnit("sq. in"));
    units.emplace_back("sqmm", square(pdf::PDF_POINT_TO_MM), translateUnit("sq. mm"));
    units.emplace_back("sqcm", square(POINT_TO_CENTIMETER), translateUnit("sq. cm"));
    units.emplace_back("sqm", square(POINT_TO_METER), translateUnit("sq. m"));
    units.emplace_back("sqft", square(POINT_TO_FOOT), translateUnit("sq. ft"));
    units.emplace_back("sqyd", square(POINT_TO_YARD), translateUnit("sq. yd"));
    units.emplace_back("ha", square(POINT_TO_METER) / 10000.0, translateUnit("ha"));
    units.emplace_back("acre", square(POINT_TO_FOOT) / 43560.0, translateUnit("acre"));
    units.emplace_back("sqkm", square(POINT_TO_KILOMETER), translateUnit("sq. km"));
    units.emplace_back("sqmi", square(POINT_TO_MILE), translateUnit("sq. mi"));

    return units;
}

DimensionUnits DimensionUnit::getAngleUnits()
{
    DimensionUnits units;

    units.emplace_back("deg", 1.0, translateUnit("°"));
    units.emplace_back("rad", qDegreesToRadians(1.0), translateUnit("rad"));
    units.emplace_back("gon", 1.0 / 0.9, translateUnit("gon"));

    return units;
}

DimensionUnit DimensionUnit::getLengthUnit(const QByteArray& id)
{
    DimensionUnits units = getLengthUnits();

    if (const DimensionUnit* unit = findUnit(units, id))
    {
        return *unit;
    }

    return units.front();
}

DimensionUnit DimensionUnit::getAreaUnit(const QByteArray& id)
{
    DimensionUnits units = getAreaUnits();

    if (const DimensionUnit* unit = findUnit(units, id))
    {
        return *unit;
    }

    return units.front();
}

DimensionUnit DimensionUnit::getAngleUnit(const QByteArray& id)
{
    DimensionUnits units = getAngleUnits();

    if (const DimensionUnit* unit = findUnit(units, id))
    {
        return *unit;
    }

    return units.front();
}

DimensionUnit DimensionUnit::findLengthUnitByLabel(const QString& label)
{
    const QString normalizedLabel = label.trimmed().toLower();

    if (normalizedLabel.isEmpty())
    {
        return DimensionUnit();
    }

    // Labels used by the measure dictionaries are not standardized, so the most
    // common spellings of the units are recognized here
    static const std::vector<std::pair<QByteArray, QStringList>> aliases = {
        { QByteArray("pt"), { "pt", "pts", "point", "points" } },
        { QByteArray("in"), { "in", "ins", "inch", "inches", "\"" } },
        { QByteArray("mm"), { "mm", "millimeter", "millimeters", "millimetre", "millimetres" } },
        { QByteArray("cm"), { "cm", "centimeter", "centimeters", "centimetre", "centimetres" } },
        { QByteArray("m"), { "m", "meter", "meters", "metre", "metres" } },
        { QByteArray("km"), { "km", "kilometer", "kilometers", "kilometre", "kilometres" } },
        { QByteArray("ft"), { "ft", "foot", "feet", "'" } },
        { QByteArray("yd"), { "yd", "yds", "yard", "yards" } },
        { QByteArray("mi"), { "mi", "mile", "miles" } }
    };

    for (const auto& alias : aliases)
    {
        if (alias.second.contains(normalizedLabel))
        {
            return getLengthUnit(alias.first);
        }
    }

    return DimensionUnit();
}

DimensionScale::DimensionScale(pdf::PDFReal paperValue,
                               QByteArray paperUnitId,
                               pdf::PDFReal realValue,
                               QByteArray realUnitId,
                               QString name,
                               QString description) :
    m_paperValue(paperValue),
    m_paperUnitId(qMove(paperUnitId)),
    m_realValue(realValue),
    m_realUnitId(qMove(realUnitId)),
    m_name(qMove(name)),
    m_description(qMove(description))
{

}

bool DimensionScale::isValid() const
{
    if (m_paperValue <= 0.0 || m_realValue <= 0.0)
    {
        return false;
    }

    // Both units must be really known - getLengthUnit falls back to the default
    // unit for unknown identifiers, so it cannot be used for the check
    const DimensionUnits units = DimensionUnit::getLengthUnits();
    return findUnit(units, m_paperUnitId) && findUnit(units, m_realUnitId);
}

pdf::PDFReal DimensionScale::getScaleFactor() const
{
    if (!isValid())
    {
        return 1.0;
    }

    // Both sides of the equation are converted to the default user space units,
    // so the resulting factor is dimensionless
    const pdf::PDFReal paperLength = m_paperValue / getPaperUnit().scale;
    const pdf::PDFReal realLength = m_realValue / getRealUnit().scale;

    if (qFuzzyIsNull(paperLength))
    {
        return 1.0;
    }

    return realLength / paperLength;
}

bool DimensionScale::hasSameRatio(const DimensionScale& other) const
{
    if (!isValid() || !other.isValid())
    {
        return false;
    }

    const pdf::PDFReal factor = getScaleFactor();
    const pdf::PDFReal otherFactor = other.getScaleFactor();
    return qAbs(factor - otherFactor) <= 1e-9 * qMax(qAbs(factor), qAbs(otherFactor));
}

DimensionScale DimensionScale::createEdited(const DimensionScale& original, const DimensionScale& edited)
{
    DimensionScale result = edited;
    if (!original.getName().isEmpty() && original.isValid() && edited.isValid() &&
        edited.getName().compare(original.getName(), Qt::CaseInsensitive) == 0 && !edited.hasSameRatio(original))
    {
        result.setName(QString());
        result.setDescription(QString());
    }
    return result;
}

QString DimensionScale::getRatioText() const
{
    return tr("%1 %2 = %3 %4").arg(formatScaleNumber(m_paperValue),
                                   getPaperUnit().symbol,
                                   formatScaleNumber(m_realValue),
                                   getRealUnit().symbol);
}

QString DimensionScale::getDisplayName() const
{
    if (!m_name.isEmpty())
    {
        return m_name;
    }

    return getRatioText();
}

QStringList DimensionScale::toStringList() const
{
    return QStringList() << QString::number(m_paperValue, 'g', 12)
                         << QString::fromLatin1(m_paperUnitId)
                         << QString::number(m_realValue, 'g', 12)
                         << QString::fromLatin1(m_realUnitId)
                         << m_name
                         << m_description;
}

DimensionScale DimensionScale::fromStringList(const QStringList& data)
{
    if (data.size() < 4)
    {
        return DimensionScale();
    }

    bool isPaperValueOk = false;
    bool isRealValueOk = false;

    const pdf::PDFReal paperValue = data[0].toDouble(&isPaperValueOk);
    const pdf::PDFReal realValue = data[2].toDouble(&isRealValueOk);

    if (!isPaperValueOk || !isRealValueOk)
    {
        return DimensionScale();
    }

    DimensionScale scale(paperValue,
                         data[1].toLatin1(),
                         realValue,
                         data[3].toLatin1(),
                         data.size() > 4 ? data[4] : QString(),
                         data.size() > 5 ? data[5] : QString());

    if (!scale.isValid())
    {
        return DimensionScale();
    }

    return scale;
}

DimensionScale DimensionScale::createIdentity()
{
    return DimensionScale(1.0, "mm", 1.0, "mm");
}

QByteArray DimensionScale::estimateRealUnit(pdf::PDFReal& unitsPerInch)
{
    if (unitsPerInch < 1.5)
    {
        // Viewport of the sheet itself (paper space), the drawing unit is an inch
        // of the paper. It is not a scale of a drawing.
        return QByteArray();
    }

    // Plotted coordinates are rounded, so the ratio of a drawing in the scale
    // 1 in = 50 ft arrives for example as 49.94
    const pdf::PDFReal tolerance = 0.0025;

    auto snap = [&unitsPerInch, tolerance](const std::vector<pdf::PDFReal>& values, pdf::PDFReal multiplier)
    {
        for (const pdf::PDFReal value : values)
        {
            const pdf::PDFReal nominal = value * multiplier;
            if (qAbs(unitsPerInch - nominal) <= nominal * tolerance)
            {
                unitsPerInch = nominal;
                return true;
            }
        }

        return false;
    };

    // Drawings of buildings drawn in inches: 1 in = 1 ft, 1/2 in = 1 ft, ...,
    // and sites drawn in inches: 1 in = 10 ft, 1 in = 20 ft, ...
    static const std::vector<pdf::PDFReal> inchRatios = { 12.0, 24.0, 32.0, 48.0, 64.0, 96.0, 120.0, 128.0, 192.0, 240.0, 360.0, 384.0, 480.0, 600.0, 720.0, 1200.0 };
    if (snap(inchRatios, 1.0))
    {
        return QByteArray("in");
    }

    // Metric drawings drawn in millimeters or in meters, 1:20 to 1:5000
    static const std::vector<pdf::PDFReal> metricRatios = { 20.0, 25.0, 50.0, 75.0, 100.0, 125.0, 150.0, 200.0, 250.0, 500.0, 750.0, 1000.0, 1250.0, 2000.0, 2500.0, 5000.0 };
    if (snap(metricRatios, 25.4))
    {
        return QByteArray("mm");
    }
    if (snap(metricRatios, 0.0254))
    {
        return QByteArray("m");
    }

    // Site plans drawn in feet: 1 in = 10 ft, 1 in = 20 ft, ...
    static const std::vector<pdf::PDFReal> feetRatios = { 2.0, 4.0, 5.0, 8.0, 10.0, 15.0, 16.0, 20.0, 25.0, 30.0, 40.0, 50.0, 60.0, 80.0, 100.0, 150.0, 200.0, 250.0, 300.0, 400.0, 500.0, 800.0, 1000.0, 2000.0 };
    snap(feetRatios, 1.0);

    // A drawing in a scale, which is not a common one, was most probably
    // fitted to the sheet - that is done with site plans, they are drawn in feet
    return QByteArray("ft");
}

DimensionScale DimensionScale::createFromMeasure(const pdf::PDFMeasure& measure, pdf::PDFReal userUnit, bool* isUnitAssumed)
{
    if (isUnitAssumed)
    {
        *isUnitAssumed = false;
    }

    if (!measure.isValid() || !measure.isRectilinear())
    {
        return DimensionScale();
    }

    if (measure.isAnisotropic())
    {
        // The x axis and the y axis use a different conversion, such a coordinate
        // system cannot be expressed by a single scale factor
        return DimensionScale();
    }

    const pdf::PDFReal unitsPerPoint = measure.getUnitsPerUserSpaceUnit();
    const DimensionUnit unit = DimensionUnit::findLengthUnitByLabel(measure.getUnitLabel());

    if (unitsPerPoint <= 0.0 || userUnit <= 0.0)
    {
        // The measure does not define the conversion at all
        return DimensionScale();
    }

    if (!unit.isValid() && !measure.getUnitLabel().trimmed().isEmpty())
    {
        // The measure uses a unit we are not able to interpret
        return DimensionScale();
    }

    if (!unit.isValid())
    {
        // CAD applications plot the conversion to the drawing units without
        // telling what the drawing unit is. The unit is estimated from the ratio.
        // The ratio is estimated for an inch of the paper, so the UserUnit factor is removed first
        pdf::PDFReal unitsPerInch = unitsPerPoint * 72.0 / userUnit;
        const QByteArray unitId = estimateRealUnit(unitsPerInch);

        if (unitId.isEmpty())
        {
            return DimensionScale();
        }

        if (isUnitAssumed)
        {
            *isUnitAssumed = true;
        }

        return DimensionScale(1.0, "in", unitsPerInch, unitId).getReadable();
    }

    // Measured lengths are multiplied by the UserUnit of the page before the scale
    // is applied, while the measure dictionary converts the default user space
    // units. The UserUnit factor is therefore removed here.
    // The scale is expressed for an inch or a millimeter of the paper, as people
    // read it. The text of the scale stored in the measure is not used as the
    // name - it is a free text, some applications store their number format in it.
    return DimensionScale(1.0, "pt", unitsPerPoint / userUnit, unit.id).getReadable();
}

bool DimensionScale::isImperial() const
{
    return m_realUnitId == "in" || m_realUnitId == "ft" || m_realUnitId == "yd" || m_realUnitId == "mi";
}

DimensionScale DimensionScale::getReadable() const
{
    if (!isValid())
    {
        return *this;
    }

    const DimensionUnit paperUnit = DimensionUnit::getLengthUnit(isImperial() ? "in" : "mm");

    // Real length of a single paper unit, in the real units
    const pdf::PDFReal realValue = getScaleFactor() / paperUnit.scale * getRealUnit().scale;
    return DimensionScale(1.0, paperUnit.id, realValue, m_realUnitId);
}

std::vector<DimensionScale> DimensionScale::getDefaultPresets()
{
    std::vector<DimensionScale> presets;

    presets.emplace_back(1.0, "mm", 1.0, "mm", tr("Real size (1:1)"), tr("The drawing is in the real size"));
    presets.emplace_back(1.0, "mm", 20.0, "mm", tr("Metric 1:20"), QString());
    presets.emplace_back(1.0, "mm", 50.0, "mm", tr("Metric 1:50"), QString());
    presets.emplace_back(1.0, "mm", 100.0, "mm", tr("Metric 1:100"), QString());
    presets.emplace_back(1.0, "mm", 200.0, "mm", tr("Metric 1:200"), QString());
    presets.emplace_back(1.0, "mm", 500.0, "mm", tr("Metric 1:500"), QString());
    presets.emplace_back(1.0, "mm", 1.0, "m", tr("Metric 1:1000"), QString());
    presets.emplace_back(1.0, "cm", 100.0, "m", tr("Metric 1:10000"), QString());

    // Civil and site plans
    for (int feet : { 10, 20, 30, 40, 50, 60, 100, 200 })
    {
        presets.emplace_back(1.0, "in", feet, "ft", tr("Engineering 1\" = %1'").arg(feet), QString());
    }

    // Architectural plans, the paper distance is a fraction of an inch per foot
    const std::pair<pdf::PDFReal, const char*> architecturalScales[] = {
        { 1.0 / 16.0, "1/16" }, { 3.0 / 32.0, "3/32" }, { 1.0 / 8.0, "1/8" }, { 3.0 / 16.0, "3/16" },
        { 1.0 / 4.0, "1/4" }, { 3.0 / 8.0, "3/8" }, { 1.0 / 2.0, "1/2" }, { 3.0 / 4.0, "3/4" },
        { 1.0, "1" }, { 1.5, "1 1/2" }, { 3.0, "3" }
    };

    for (const auto& [paperInches, text] : architecturalScales)
    {
        presets.emplace_back(paperInches, "in", 1.0, "ft", tr("Architectural %1\" = 1'-0\"").arg(QString::fromLatin1(text)), QString());
    }

    return presets;
}

bool DimensionScale::operator==(const DimensionScale& other) const
{
    return qFuzzyCompare(m_paperValue, other.m_paperValue) &&
           m_paperUnitId == other.m_paperUnitId &&
           qFuzzyCompare(m_realValue, other.m_realValue) &&
           m_realUnitId == other.m_realUnitId &&
           m_name == other.m_name &&
           m_description == other.m_description;
}
