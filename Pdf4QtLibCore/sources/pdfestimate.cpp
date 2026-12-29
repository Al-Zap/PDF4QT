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

#include "pdfestimate.h"
#include "pdfutils.h"
#include "pdfdocxexporter.h"
#include "pdfpricelist.h"
#include "pdfspaces.h"
#include "pdftakeoffitems.h"
#include "pdftakeoffruns.h"
#include "pdfmarkupcolumns.h"
#include "pdfxlsxwriter.h"

#include <QDir>
#include <QCollator>
#include <QFile>
#include <QUuid>
#include <QLocale>
#include <QFileInfo>
#include <QSaveFile>
#include <QMutex>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace pdf
{

/// Helper functions of the estimate
class PDFEstimatorHelper
{
public:
    PDFEstimatorHelper() = delete;

    /// Parses the data of a price library file. The library is loaded several times for each
    /// change of a job and it can have thousands of items, so the same data as the last time
    /// are not parsed again. The data are always read from the file, so a change of the file
    /// is never missed.
    static PDFEstimateLibrary parseLibraryFile(const QByteArray& data, bool* ok);

    /// Returns the unit normalized for the comparison (lower case, trimmed)
    static QString normalizeUnit(const QString& unit);

    /// Returns the words of a name used to match a takeoff label with the assemblies
    /// (lower case, singular, without the short and the common words such as "with" or "in")
    static QStringList getMatchWords(const QString& text);

    /// Size in a name (2", 1-1/4 in, 20 ft, #10); numbers without a unit have an empty unit
    struct Size
    {
        PDFReal value = 0.0;
        QString unit;
    };

    /// Returns the sizes in the name
    static std::vector<Size> getMatchSizes(const QString& text);

    /// Returns the score of a takeoff label for the name of an assembly: the count of the shared words
    /// and sizes, zero, if the sizes are different (a 2 in conduit is not priced as a 1 in conduit)
    static int getMatchScore(const QString& label, const QString& assembly);

    /// Returns meters per one unit of the length, or 0, if the unit is not known
    static PDFReal getMetersPerUnit(const QString& unit);

    /// Returns the length unit of an area unit (sq ft -> ft, m² -> m)
    static QString getLengthUnitOfArea(const QString& unit);

    /// Returns square meters per one unit of the area (also acres and hectares),
    /// or 0, if the unit is not known
    static PDFReal getSquareMetersPerUnit(const QString& unit);

    /// Formats an amount of money for the tables (two decimals)
    static QString formatAmount(PDFReal value);

    /// Unit price without the currency (2 to 4 decimals, a price per foot can have fractions of a cent)
    static QString formatUnitAmount(PDFReal value);

    /// Returns the locale used for the amounts of money
    static QLocale getCurrencyLocale();

    /// Reads the location of the price library chosen by the user (empty object, if none is chosen)
    static QJsonObject readLibraryLocation();

    /// Merges the changes of a list (by the id of its entries) made by two programs. An entry
    /// changed by the own program wins, an entry changed by the other one is not removed.
    template<typename T>
    static std::vector<T> mergeEntries(const std::vector<T>& base, const std::vector<T>& own, const std::vector<T>& other);

    /// Returns true, if the unit is an hour (hr, hrs, hour, hours, h)
    static bool isHourUnit(const QString& unit);

    /// Returns the multiplier of the labor of the markup - property "Labor Factor"
    /// of its takeoff item: a number (1.25), or names of the labor factors of the
    /// library ("Night, Hand Dig"); 1 without the property
    static PDFReal getMarkupLaborFactor(const PDFEstimateLibrary& library, const PDFTakeoffFormulaContext& context, QStringList& unknownFactors);

    /// Returns the labor factor of the row: the factors of the markups weighted
    /// by their quantity (without the markups the factor of the properties of the row)
    static PDFReal getRowLaborFactor(const PDFEstimateLibrary& library, const PDFAssembly& assembly, const PDFMarkupsSummaryItem& row, const PDFMarkupsListItems* markups, QStringList& unknownFactors);

    /// Returns the quantity of the markup in the unit of the assembly (NaN, if the
    /// markup does not have the quantity of the basis of the assembly)
    static PDFReal getMarkupQuantity(const PDFAssembly& assembly, const PDFMarkupsListItem& markup);

    /// Evaluates the formula of a component for each markup of the row and sums the
    /// results (errors are counted and not summed). A blank result is an error too:
    /// a value of the formula was not filled in, and the quantity would be priced
    /// as zero without a notice (IfBlank(value, 0) says, that zero is meant). Without
    /// the markups the formula is evaluated once for the totals of the row.
    /// \param formula Formula of the component
    /// \param assembly Assembly
    /// \param row Takeoff summary row
    /// \param rowQuantity Quantity of the row in the unit of the assembly
    /// \param markups Markups of the summary (can be nullptr)
    /// \param evaluatedCount Number of evaluations
    /// \param errorCount Number of evaluations with an error
    /// \param error First error
    static PDFReal evaluateFormula(const QString& formula,
                                   const PDFAssembly& assembly,
                                   const PDFMarkupsSummaryItem& row,
                                   PDFReal rowQuantity,
                                   const PDFMarkupsListItems* markups,
                                   int& evaluatedCount,
                                   int& errorCount,
                                   QString& error);
};

QJsonObject PDFEstimatorHelper::readLibraryLocation()
{
    QFile file(QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("price-library-location.json")));
    if (!file.open(QFile::ReadOnly))
    {
        return QJsonObject();
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}

template<typename T>
std::vector<T> PDFEstimatorHelper::mergeEntries(const std::vector<T>& base, const std::vector<T>& own, const std::vector<T>& other)
{
    auto createMap = [](const std::vector<T>& entries)
    {
        std::map<QString, const T*> result;
        for (const T& entry : entries)
        {
            result.emplace(entry.id, &entry);
        }
        return result;
    };
    const std::map<QString, const T*> baseMap = createMap(base);
    const std::map<QString, const T*> ownMap = createMap(own);
    const std::map<QString, const T*> otherMap = createMap(other);
    auto find = [](const std::map<QString, const T*>& entries, const QString& id) -> const T*
    {
        auto it = entries.find(id);
        return it != entries.cend() ? it->second : nullptr;
    };

    std::vector<T> result;
    result.reserve(qMax(own.size(), other.size()));
    for (const T& entry : own)
    {
        const T* baseEntry = find(baseMap, entry.id);
        const T* otherEntry = find(otherMap, entry.id);
        const bool isOwnChanged = !baseEntry || !(*baseEntry == entry);
        if (isOwnChanged)
        {
            result.push_back(entry);
        }
        else if (otherEntry)
        {
            result.push_back(*otherEntry);
        }
    }
    for (const T& entry : other)
    {
        // Entries added by the other program, and entries changed there and removed here
        const T* baseEntry = find(baseMap, entry.id);
        if (!find(ownMap, entry.id) && (!baseEntry || !(*baseEntry == entry)))
        {
            result.push_back(entry);
        }
    }
    return result;
}

bool PDFEstimatorHelper::isHourUnit(const QString& unit)
{
    const QString key = normalizeUnit(unit);
    static const QStringList hourUnits = { "hr", "hrs", "hour", "hours", "h", "mh", "mhr", "mhrs", "man hour", "man hours", "man-hour", "man-hours", "manhour", "manhours", "labor hour", "labor hours" };
    return hourUnits.contains(key);
}

PDFReal PDFEstimatorHelper::getMarkupLaborFactor(const PDFEstimateLibrary& library, const PDFTakeoffFormulaContext& context, QStringList& unknownFactors)
{
    auto addUnknownFactor = [&unknownFactors](const QString& text)
    {
        if (!text.isEmpty() && !unknownFactors.contains(text))
        {
            unknownFactors << text;
        }
    };

    bool found = false;
    const PDFExpression::Value value = context.getPropertyValue(PDFEstimator::LABOR_FACTOR_PROPERTY, found);
    if (!found || value.isBlank())
    {
        return 1.0;
    }
    if (value.isError())
    {
        addUnknownFactor(value.text.isEmpty() ? PDFTranslationContext::tr("Formula error") : value.text);
        return 1.0;
    }

    PDFReal number = 0.0;
    if (value.toNumber(number))
    {
        if (std::isfinite(number) && number >= 0.0)
        {
            return number;
        }
        addUnknownFactor(QString::number(number));
        return 1.0;
    }

    PDFReal multiplier = 1.0;
    for (const QString& name : value.text.split(QRegularExpression("[,;+]"), Qt::SkipEmptyParts))
    {
        const PDFLaborFactor* factor = library.findLaborFactorByName(name);
        if (factor && !factor->wholeJob)
        {
            multiplier *= factor->getMultiplier();
        }
        else if (!factor)
        {
            addUnknownFactor(name.trimmed());
        }
    }
    return multiplier;
}

PDFReal PDFEstimatorHelper::getRowLaborFactor(const PDFEstimateLibrary& library, const PDFAssembly& assembly, const PDFMarkupsSummaryItem& row, const PDFMarkupsListItems* markups, QStringList& unknownFactors)
{
    const bool hasMarkups = markups && !row.markupIndices.empty() &&
                            std::all_of(row.markupIndices.cbegin(), row.markupIndices.cend(), [markups](size_t index) { return index < markups->size(); });
    if (!hasMarkups)
    {
        PDFTakeoffFormulaContext context(row);
        return getMarkupLaborFactor(library, context, unknownFactors);
    }

    PDFReal weightedSum = 0.0;
    PDFReal weightSum = 0.0;
    PDFReal plainSum = 0.0;
    PDFReal plainCount = 0.0;
    for (size_t index : row.markupIndices)
    {
        const PDFMarkupsListItem& markup = (*markups)[index];
        const PDFReal multiplier = PDFReal(markup.multiplier);
        plainCount += multiplier;
        if (markup.takeoffProperties.empty() && markup.takeoffInputs.empty())
        {
            plainSum += multiplier;
            const PDFReal weight = getMarkupQuantity(assembly, markup) * multiplier;
            if (std::isfinite(weight) && weight > 0.0)
            {
                weightedSum += weight;
                weightSum += weight;
            }
            continue;
        }

        PDFTakeoffFormulaContext context(markup);
        const PDFReal factor = getMarkupLaborFactor(library, context, unknownFactors);
        plainSum += factor * multiplier;
        const PDFReal weight = getMarkupQuantity(assembly, markup) * multiplier;
        if (std::isfinite(weight) && weight > 0.0)
        {
            weightedSum += weight * factor;
            weightSum += weight;
        }
    }

    if (weightSum > 0.0)
    {
        return weightedSum / weightSum;
    }
    return plainSum / plainCount;
}

PDFReal PDFEstimatorHelper::getMarkupQuantity(const PDFAssembly& assembly, const PDFMarkupsListItem& markup)
{
    PDFReal result = qQNaN();
    switch (assembly.basis)
    {
        case PDFAssemblyBasis::Count:
            result = 1.0;
            break;

        case PDFAssemblyBasis::Length:
            if (!markup.hasLength() || !PDFEstimator::convertLength(markup.length, markup.lengthUnit, assembly.unit, result))
            {
                result = qQNaN();
            }
            break;

        case PDFAssemblyBasis::Area:
            if (!markup.hasArea() || !PDFEstimator::convertArea(markup.area, markup.areaUnit, assembly.unit, result))
            {
                result = qQNaN();
            }
            break;

        case PDFAssemblyBasis::Column:
        {
            if (markup.columns)
            {
                for (size_t i = 0; i < markup.columns->size() && i < markup.columnValues.size(); ++i)
                {
                    if ((*markup.columns)[i].name.trimmed().compare(assembly.column.trimmed(), Qt::CaseInsensitive) == 0 && markup.columnValues[i].applies)
                    {
                        result = markup.columnValues[i].number;
                        break;
                    }
                }
            }
            break;
        }

        default:
            break;
    }

    return result;
}

PDFReal PDFEstimatorHelper::evaluateFormula(const QString& formula,
                                            const PDFAssembly& assembly,
                                            const PDFMarkupsSummaryItem& row,
                                            PDFReal rowQuantity,
                                            const PDFMarkupsListItems* markups,
                                            int& evaluatedCount,
                                            int& errorCount,
                                            QString& error)
{
    PDFReal total = 0.0;
    const PDFExpression expression = PDFExpression::parse(formula);
    auto addValue = [&](const PDFTakeoffFormulaContext& context, PDFReal multiplier)
    {
        const PDFExpression::Value value = context.evaluate(formula);
        ++evaluatedCount;
        PDFReal number = 0.0;
        if (value.isNumber())
        {
            total += value.number * multiplier;
        }
        else if (value.isError())
        {
            if (errorCount++ == 0)
            {
                error = value.text;
            }
        }
        else if (value.isText())
        {
            if (value.toNumber(number))
            {
                total += number * multiplier;
            }
            else if (errorCount++ == 0)
            {
                error = PDFTranslationContext::tr("'%1' is not a number").arg(value.text);
            }
        }
        else if (errorCount++ == 0)
        {
            // Blank result: name the value, which is not filled in
            error = PDFTranslationContext::tr("The formula has no result, one of its values is empty");
            if (expression.isValid())
            {
                for (const QString& name : expression.getVariables())
                {
                    if (context.getVariable(name).isBlank())
                    {
                        error = PDFTranslationContext::tr("'%1' has no value (IfBlank([%1], 0) counts it as zero)").arg(name);
                        break;
                    }
                }
            }
        }
    };

    const bool hasMarkups = markups && !row.markupIndices.empty() &&
                            std::all_of(row.markupIndices.cbegin(), row.markupIndices.cend(), [markups](size_t index) { return index < markups->size(); });
    if (hasMarkups)
    {
        for (size_t index : row.markupIndices)
        {
            const PDFMarkupsListItem& markup = (*markups)[index];
            PDFTakeoffFormulaContext context(markup);
            context.setQuantity(getMarkupQuantity(assembly, markup));

            // A markup of a typical sheet, space or item stands for more built copies
            addValue(context, PDFReal(markup.multiplier));
        }
    }
    else
    {
        PDFTakeoffFormulaContext context(row);
        context.setQuantity(rowQuantity);
        addValue(context, 1.0);
    }

    return total;
}


QStringList PDFEstimatorHelper::getMatchWords(const QString& text)
{
    static const QStringList commonWords = { QStringLiteral("with"), QStringLiteral("and"), QStringLiteral("the"), QStringLiteral("of"),
                                             QStringLiteral("in"), QStringLiteral("ft"), QStringLiteral("x"), QStringLiteral("measurement"),
                                             QStringLiteral("length"), QStringLiteral("area"), QStringLiteral("count"), QStringLiteral("type") };

    QStringList words;
    static const QRegularExpression separator(QStringLiteral("[^\\p{L}\\p{N}]+"));
    for (QString word : text.toLower().split(separator, Qt::SkipEmptyParts))
    {
        // Plurals match the singular names of the assemblies (Poles = Pole)
        if (word.size() > 3 && word.endsWith(QLatin1Char('s')) && !word.endsWith(QLatin1String("ss")))
        {
            word.chop(1);
        }

        // Numbers are compared as sizes
        const bool isNumber = std::all_of(word.cbegin(), word.cend(), [](QChar character) { return character.isDigit(); });
        if (word.size() >= 2 && !isNumber && !commonWords.contains(word) && !words.contains(word))
        {
            words << word;
        }
    }
    return words;
}

std::vector<PDFEstimatorHelper::Size> PDFEstimatorHelper::getMatchSizes(const QString& text)
{
    static const QRegularExpression expression(QStringLiteral("(?<![\\p{L}\\p{N}./])(#\\s*)?(?:(?:(\\d+)\\s*[- ]\\s*)?(\\d+)/(\\d+)|(\\d+(?:\\.\\d+)?))(?![\\d/])"
                                                              "\\s*(inch(?:es)?\\b|in\\b|\"|\\x{2033}|\\x{201D}|feet\\b|foot\\b|ft\\b|'|\\x{2032}|\\x{2019})?"),
                                               QRegularExpression::CaseInsensitiveOption);

    std::vector<Size> sizes;
    QRegularExpressionMatchIterator it = expression.globalMatch(text);
    while (it.hasNext())
    {
        const QRegularExpressionMatch match = it.next();
        Size size;
        if (match.hasCaptured(5))
        {
            size.value = match.captured(5).toDouble();
        }
        else
        {
            const PDFReal denominator = match.captured(4).toDouble();
            if (denominator == 0.0)
            {
                continue;
            }
            size.value = match.captured(2).toDouble() + match.captured(3).toDouble() / denominator;
        }

        const QString unit = match.captured(6).toLower();
        if (!match.captured(1).isEmpty())
        {
            size.unit = QStringLiteral("#");
        }
        else if (unit.startsWith(QChar('i')) || unit == QLatin1String("\"") || unit == QString(QChar(0x2033)) || unit == QString(QChar(0x201D)))
        {
            size.unit = QStringLiteral("in");
        }
        else if (!unit.isEmpty())
        {
            size.unit = QStringLiteral("ft");
        }
        sizes.push_back(std::move(size));
    }
    return sizes;
}

int PDFEstimatorHelper::getMatchScore(const QString& label, const QString& assembly)
{
    const QStringList labelWords = getMatchWords(label);
    const QStringList assemblyWords = getMatchWords(assembly);
    int score = int(std::count_if(labelWords.cbegin(), labelWords.cend(), [&assemblyWords](const QString& word) { return assemblyWords.contains(word); }));

    const std::vector<Size> assemblySizes = getMatchSizes(assembly);
    for (const Size& size : getMatchSizes(label))
    {
        bool isSameUnit = false;
        bool isSameSize = false;
        for (const Size& assemblySize : assemblySizes)
        {
            const bool isUnitCompatible = size.unit == assemblySize.unit || size.unit.isEmpty() || assemblySize.unit.isEmpty();
            isSameUnit = isSameUnit || (size.unit == assemblySize.unit && !size.unit.isEmpty());
            isSameSize = isSameSize || (isUnitCompatible && std::abs(size.value - assemblySize.value) < 1e-6);
        }

        if (isSameSize)
        {
            ++score;
        }
        else if (isSameUnit)
        {
            return 0;
        }
    }
    return score;
}

QString PDFEstimatorHelper::normalizeUnit(const QString& unit)
{
    QString text = unit.trimmed().toLower();
    while (text.endsWith(QChar('.')))
    {
        text.chop(1);
    }
    return text.trimmed();
}

PDFReal PDFEstimatorHelper::getMetersPerUnit(const QString& unit)
{
    const QString key = normalizeUnit(unit);

    if (key == "ft" || key == "feet" || key == "foot" || key == "'" || key == "ft-in" || key == "lf" || key == "lin ft")
    {
        return 0.3048;
    }
    if (key == "in" || key == "inch" || key == "inches" || key == "\"")
    {
        return 0.0254;
    }
    if (key == "yd" || key == "yard" || key == "yards")
    {
        return 0.9144;
    }
    if (key == "mi" || key == "mile" || key == "miles")
    {
        return 1609.344;
    }
    if (key == "mm" || key == "millimeter" || key == "millimeters")
    {
        return 0.001;
    }
    if (key == "cm" || key == "centimeter" || key == "centimeters")
    {
        return 0.01;
    }
    if (key == "m" || key == "meter" || key == "meters" || key == "metre" || key == "metres")
    {
        return 1.0;
    }
    if (key == "km" || key == "kilometer" || key == "kilometers")
    {
        return 1000.0;
    }

    return 0.0;
}

PDFReal PDFEstimatorHelper::getSquareMetersPerUnit(const QString& unit)
{
    const QString key = normalizeUnit(unit);
    constexpr PDFReal squareFoot = 0.3048 * 0.3048;

    // Units without a length unit
    if (key == "ac" || key == "acre" || key == "acres")
    {
        return 43560.0 * squareFoot;
    }
    if (key == "ha" || key == "hectare" || key == "hectares")
    {
        return 10000.0;
    }
    if (key == "msf")
    {
        return 1000.0 * squareFoot;
    }
    if (key == "csf")
    {
        return 100.0 * squareFoot;
    }

    const PDFReal metersPerUnit = getMetersPerUnit(getLengthUnitOfArea(key));
    return metersPerUnit * metersPerUnit;
}

QString PDFEstimatorHelper::getLengthUnitOfArea(const QString& unit)
{
    QString key = normalizeUnit(unit);

    if (key == "sf" || key == "sqft")
    {
        return QStringLiteral("ft");
    }
    if (key == "sy" || key == "sqyd")
    {
        return QStringLiteral("yd");
    }
    if (key == "sqm")
    {
        return QStringLiteral("m");
    }

    for (const QString& prefix : { QStringLiteral("square "), QStringLiteral("sq. "), QStringLiteral("sq "), QStringLiteral("sq.") })
    {
        if (key.startsWith(prefix))
        {
            return key.mid(prefix.size()).trimmed();
        }
    }

    for (const QString& suffix : { QStringLiteral("^2"), QStringLiteral("²"), QStringLiteral("2") })
    {
        if (key.endsWith(suffix))
        {
            return key.left(key.size() - suffix.size()).trimmed();
        }
    }

    return QString();
}

QString PDFEstimatorHelper::formatAmount(PDFReal value)
{
    return QString::number(value, 'f', 2);
}

QString PDFEstimatorHelper::formatUnitAmount(PDFReal value)
{
    return QString::number(value, 'f', PDFPriceListImport::getUnitCostDecimals(value));
}

QLocale PDFEstimatorHelper::getCurrencyLocale()
{
    QLocale locale;
    if (locale.language() == QLocale::C)
    {
        locale = QLocale(QLocale::English, QLocale::UnitedStates);
    }
    return locale;
}

QJsonObject PDFCostItem::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["category"] = PDFEstimator::getCategoryKey(category);
    object["unit"] = unit;
    object["unitCost"] = unitCost;
    if (laborHours > 0.0)
    {
        object["laborHours"] = laborHours;
    }
    if (!crewId.isEmpty())
    {
        object["crew"] = crewId;
    }
    if (!catalogNumber.isEmpty())
    {
        object["catalogNumber"] = catalogNumber;
    }
    if (!supplier.isEmpty())
    {
        object["supplier"] = supplier;
    }
    if (priceDate.isValid())
    {
        object["priceDate"] = priceDate.toString(Qt::ISODate);
    }
    if (!priceHistory.empty())
    {
        QJsonArray historyArray;
        for (const PDFCostItemPrice& price : priceHistory)
        {
            QJsonObject priceObject;
            if (price.date.isValid())
            {
                priceObject["date"] = price.date.toString(Qt::ISODate);
            }
            priceObject["unitCost"] = price.unitCost;
            if (!price.supplier.isEmpty())
            {
                priceObject["supplier"] = price.supplier;
            }
            historyArray.append(priceObject);
        }
        object["priceHistory"] = historyArray;
    }
    if (hasSellPrice())
    {
        object["sellPrice"] = sellPrice;
    }
    if (placeholder)
    {
        object["placeholder"] = true;
    }
    return object;
}

QJsonObject PDFLaborCrew::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["rate"] = rate;
    object["placeholder"] = placeholder;
    return object;
}

PDFLaborCrew PDFLaborCrew::fromJson(const QJsonObject& object)
{
    PDFLaborCrew crew;
    crew.id = object["id"].toString();
    crew.name = object["name"].toString().trimmed();
    crew.rate = object["rate"].toDouble();
    if (!std::isfinite(crew.rate) || crew.rate < 0.0)
    {
        crew.rate = 0.0;
    }
    if (object.contains("placeholder"))
    {
        crew.placeholder = object["placeholder"].toBool();
    }
    else
    {
        // Older libraries have no mark - a crew of the starter library with its rate unchanged is an example
        static const std::map<QString, PDFReal> starterRates = { { QStringLiteral("starter-crew-electrician"), 95.0 },
                                                                 { QStringLiteral("starter-crew-laborer"), 55.0 },
                                                                 { QStringLiteral("starter-crew-operator"), 85.0 } };
        const auto it = starterRates.find(crew.id);
        crew.placeholder = it != starterRates.cend() && qFuzzyCompare(it->second, crew.rate);
    }
    return crew;
}

QJsonObject PDFLaborFactor::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["percent"] = percent;
    if (wholeJob)
    {
        object["wholeJob"] = true;
    }
    return object;
}

PDFLaborFactor PDFLaborFactor::fromJson(const QJsonObject& object)
{
    PDFLaborFactor factor;
    factor.id = object["id"].toString();
    factor.name = object["name"].toString().trimmed();
    factor.percent = object["percent"].toDouble();
    if (!std::isfinite(factor.percent) || factor.percent < -100.0 || factor.percent > 10000.0)
    {
        factor.percent = 0.0;
    }
    factor.wholeJob = object["wholeJob"].toBool();
    return factor;
}

PDFCostItem PDFCostItem::fromJson(const QJsonObject& object)
{
    PDFCostItem item;
    item.id = object["id"].toString();
    item.name = object["name"].toString();
    item.category = PDFEstimator::getCategoryFromKey(object["category"].toString());
    item.unit = object["unit"].toString();
    item.unitCost = object["unitCost"].toDouble();
    if (!std::isfinite(item.unitCost))
    {
        item.unitCost = 0.0;
    }
    item.laborHours = object["laborHours"].toDouble();
    if (!std::isfinite(item.laborHours) || item.laborHours < 0.0)
    {
        item.laborHours = 0.0;
    }
    item.crewId = object["crew"].toString();
    item.catalogNumber = object["catalogNumber"].toString();
    item.supplier = object["supplier"].toString();
    item.priceDate = QDate::fromString(object["priceDate"].toString(), Qt::ISODate);
    for (const QJsonValue& value : object["priceHistory"].toArray())
    {
        const QJsonObject priceObject = value.toObject();
        PDFCostItemPrice price;
        price.date = QDate::fromString(priceObject["date"].toString(), Qt::ISODate);
        price.unitCost = priceObject["unitCost"].toDouble();
        price.supplier = priceObject["supplier"].toString();
        if (std::isfinite(price.unitCost))
        {
            item.priceHistory.push_back(std::move(price));
        }
    }
    if (item.priceHistory.size() > MAX_PRICE_HISTORY)
    {
        item.priceHistory.erase(item.priceHistory.begin(), std::next(item.priceHistory.begin(), std::ptrdiff_t(item.priceHistory.size() - MAX_PRICE_HISTORY)));
    }
    if (object.contains("sellPrice"))
    {
        const PDFReal sellPrice = object["sellPrice"].toDouble(qQNaN());
        if (std::isfinite(sellPrice) && sellPrice >= 0.0)
        {
            item.sellPrice = sellPrice;
        }
    }
    item.placeholder = object["placeholder"].toBool();
    return item;
}

bool PDFCostItem::operator==(const PDFCostItem& other) const
{
    const bool sameSellPrice = sellPrice == other.sellPrice || (std::isnan(sellPrice) && std::isnan(other.sellPrice));
    return sameSellPrice && id == other.id && name == other.name && category == other.category && unit == other.unit &&
           unitCost == other.unitCost && laborHours == other.laborHours && crewId == other.crewId &&
           catalogNumber == other.catalogNumber && supplier == other.supplier && priceDate == other.priceDate &&
           priceHistory == other.priceHistory && placeholder == other.placeholder;
}

PDFReal PDFCostItem::getPrice(PDFEstimatePricing pricing, PDFReal markupPercent) const
{
    if (pricing == PDFEstimatePricing::Sell)
    {
        return hasSellPrice() ? sellPrice : unitCost * (1.0 + markupPercent / 100.0);
    }
    return unitCost;
}

void PDFCostItem::setPrice(PDFReal newUnitCost, const QDate& newDate, const QString& newSupplier)
{
    if (unitCost == newUnitCost && priceDate == newDate && supplier == newSupplier)
    {
        return;
    }

    // Only a different price goes to the history (a newer date of the same price
    // only confirms it); a zero price without a date and a supplier was never set
    // and an example price is not a price of a supplier
    if (unitCost != newUnitCost && !placeholder && (unitCost != 0.0 || priceDate.isValid() || !supplier.isEmpty()))
    {
        priceHistory.push_back(PDFCostItemPrice{ priceDate, unitCost, supplier });
        if (priceHistory.size() > MAX_PRICE_HISTORY)
        {
            priceHistory.erase(priceHistory.begin());
        }
    }

    unitCost = newUnitCost;
    priceDate = newDate;
    supplier = newSupplier;
}

bool PDFCostItem::isPriceOlderThan(int days, const QDate& today) const
{
    return !priceDate.isValid() || priceDate.daysTo(today) > days;
}

QJsonObject PDFAssembly::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;

    switch (basis)
    {
        case PDFAssemblyBasis::Length:
            object["basis"] = QStringLiteral("length");
            break;
        case PDFAssemblyBasis::Area:
            object["basis"] = QStringLiteral("area");
            break;
        case PDFAssemblyBasis::Column:
            object["basis"] = QStringLiteral("column");
            object["column"] = column;
            break;
        default:
            object["basis"] = QStringLiteral("count");
            break;
    }

    object["unit"] = unit;

    QJsonArray componentsArray;
    for (const PDFAssemblyComponent& component : components)
    {
        QJsonObject componentObject;
        componentObject["item"] = component.itemId;
        componentObject["quantity"] = component.quantity;
        if (component.hasFormula())
        {
            componentObject["formula"] = component.formula.trimmed();
        }
        if (!qFuzzyIsNull(component.wastePercent))
        {
            componentObject["waste"] = component.wastePercent;
        }
        if (component.hasLaborHours())
        {
            componentObject["laborHours"] = component.laborHours;
        }
        componentsArray.append(componentObject);
    }
    object["components"] = componentsArray;

    if (!aliases.isEmpty())
    {
        object["aliases"] = QJsonArray::fromStringList(aliases);
    }
    return object;
}

bool PDFAssembly::hasFormula() const
{
    return std::any_of(components.cbegin(), components.cend(), [](const PDFAssemblyComponent& component) { return component.hasFormula(); });
}

bool PDFAssembly::matchesLabel(const QString& label) const
{
    const QString trimmedLabel = label.trimmed();
    if (trimmedLabel.isEmpty())
    {
        return false;
    }

    if (name.trimmed().compare(trimmedLabel, Qt::CaseInsensitive) == 0)
    {
        return true;
    }

    return hasAlias(trimmedLabel);
}

bool PDFAssembly::hasAlias(const QString& label) const
{
    const QString trimmedLabel = label.trimmed();
    return !trimmedLabel.isEmpty() &&
           std::any_of(aliases.cbegin(), aliases.cend(), [&trimmedLabel](const QString& alias) { return alias.trimmed().compare(trimmedLabel, Qt::CaseInsensitive) == 0; });
}

PDFAssembly PDFAssembly::fromJson(const QJsonObject& object)
{
    PDFAssembly assembly;
    assembly.id = object["id"].toString();
    assembly.name = object["name"].toString();

    const QString basis = object["basis"].toString();
    if (basis == QLatin1String("length"))
    {
        assembly.basis = PDFAssemblyBasis::Length;
    }
    else if (basis == QLatin1String("area"))
    {
        assembly.basis = PDFAssemblyBasis::Area;
    }
    else if (basis == QLatin1String("column"))
    {
        assembly.basis = PDFAssemblyBasis::Column;
        assembly.column = object["column"].toString().trimmed();
    }

    assembly.unit = object["unit"].toString();

    for (const QJsonValue& value : object["components"].toArray())
    {
        const QJsonObject componentObject = value.toObject();
        PDFAssemblyComponent component;
        component.itemId = componentObject["item"].toString();
        component.quantity = componentObject["quantity"].toDouble(1.0);
        component.formula = componentObject["formula"].toString().trimmed();
        component.wastePercent = componentObject["waste"].toDouble(0.0);
        if (!std::isfinite(component.wastePercent) || component.wastePercent < -100.0 || component.wastePercent > 10000.0)
        {
            component.wastePercent = 0.0;
        }
        if (componentObject.contains("laborHours"))
        {
            component.laborHours = componentObject["laborHours"].toDouble();
            if (!std::isfinite(component.laborHours) || component.laborHours < 0.0)
            {
                component.laborHours = qQNaN();
            }
        }
        if (!component.itemId.isEmpty() && std::isfinite(component.quantity))
        {
            assembly.components.push_back(component);
        }
    }

    for (const QJsonValue& value : object["aliases"].toArray())
    {
        const QString alias = value.toString().trimmed();
        if (!alias.isEmpty() && !assembly.matchesLabel(alias))
        {
            assembly.aliases << alias;
        }
    }

    return assembly;
}

const PDFCostItem* PDFEstimateLibrary::findItem(const QString& id) const
{
    auto it = std::find_if(items.cbegin(), items.cend(), [&id](const PDFCostItem& item) { return item.id == id; });
    return it != items.cend() ? &*it : nullptr;
}

const PDFAssembly* PDFEstimateLibrary::findAssembly(const QString& id) const
{
    auto it = std::find_if(assemblies.cbegin(), assemblies.cend(), [&id](const PDFAssembly& assembly) { return assembly.id == id; });
    return it != assemblies.cend() ? &*it : nullptr;
}

std::vector<const PDFAssembly*> PDFEstimateLibrary::findAssembliesByName(const QString& label) const
{
    std::vector<const PDFAssembly*> result;

    const QString trimmedLabel = label.trimmed();
    if (trimmedLabel.isEmpty())
    {
        return result;
    }

    for (const PDFAssembly& assembly : assemblies)
    {
        if (assembly.matchesLabel(trimmedLabel))
        {
            result.push_back(&assembly);
        }
    }

    return result;
}

std::vector<const PDFAssembly*> PDFEstimateLibrary::suggestAssemblies(const QString& label, PDFMarkupKind kind, std::vector<int>* scores) const
{
    PDFAssemblyBasis basis = PDFAssemblyBasis::Count;
    switch (kind)
    {
        case PDFMarkupKind::Count:
            basis = PDFAssemblyBasis::Count;
            break;
        case PDFMarkupKind::Length:
            basis = PDFAssemblyBasis::Length;
            break;
        case PDFMarkupKind::Area:
            basis = PDFAssemblyBasis::Area;
            break;
        default:
            if (scores)
            {
                scores->clear();
            }
            return { };
    }

    std::vector<std::pair<const PDFAssembly*, int>> candidates;
    for (const PDFAssembly& assembly : assemblies)
    {
        if (assembly.basis != basis)
        {
            continue;
        }

        candidates.emplace_back(&assembly, PDFEstimatorHelper::getMatchScore(label, assembly.name));
    }

    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(candidates.begin(), candidates.end(), [&collator](const auto& left, const auto& right)
    {
        if (left.second != right.second)
        {
            return left.second > right.second;
        }
        return collator.compare(left.first->name, right.first->name) < 0;
    });

    std::vector<const PDFAssembly*> result;
    if (scores)
    {
        scores->clear();
    }
    for (const auto& [assembly, score] : candidates)
    {
        result.push_back(assembly);
        if (scores)
        {
            scores->push_back(score);
        }
    }
    return result;
}

bool PDFEstimateLibrary::addAlias(const QString& assemblyId, const QString& label)
{
    const QString trimmedLabel = label.trimmed();
    auto it = std::find_if(assemblies.begin(), assemblies.end(), [&assemblyId](const PDFAssembly& assembly) { return assembly.id == assemblyId; });
    if (it == assemblies.end() || trimmedLabel.isEmpty())
    {
        return false;
    }

    if (!it->matchesLabel(trimmedLabel))
    {
        it->aliases << trimmedLabel;
    }
    return true;
}

void PDFEstimateLibrary::setAliasAssembly(const QString& label, PDFAssemblyBasis basis, const QString& assemblyId)
{
    const QString trimmedLabel = label.trimmed();
    bool isAliasNeeded = false;
    bool hasNamedAssembly = false;
    for (PDFAssembly& assembly : assemblies)
    {
        if (assembly.basis != basis)
        {
            continue;
        }

        if (assembly.id == assemblyId)
        {
            isAliasNeeded = true;
        }
        else
        {
            assembly.aliases.removeIf([&trimmedLabel](const QString& alias) { return alias.trimmed().compare(trimmedLabel, Qt::CaseInsensitive) == 0; });
        }
        hasNamedAssembly = hasNamedAssembly || assembly.name.trimmed().compare(trimmedLabel, Qt::CaseInsensitive) == 0;
    }

    if (isAliasNeeded && !hasNamedAssembly)
    {
        addAlias(assemblyId, trimmedLabel);
    }
}

PDFReal PDFEstimateLibrary::getUnitPrice(const PDFAssembly& assembly) const
{
    PDFReal price = 0.0;
    for (const PDFAssemblyComponent& component : assembly.components)
    {
        const PDFCostItem* item = findItem(component.itemId);
        if (item && !component.hasFormula())
        {
            const PDFReal quantity = component.quantity * component.getWasteFactor();
            price += quantity * item->getPrice(pricing, markupPercent);

            // Labor of the installed quantity, without the waste

            const PDFReal hours = component.hasLaborHours() ? component.laborHours : item->laborHours;
            const PDFLaborCrew* crew = getItemCrew(*item);
            const bool isLaborInSellPrice = pricing == PDFEstimatePricing::Sell && item->hasSellPrice();
            if (hours > 0.0 && crew && !isLaborInSellPrice)
            {
                price += component.quantity * hours * getCrewRate(*crew);
            }
        }
    }
    return price;
}

PDFReal PDFEstimateLibrary::getCrewRate(const PDFLaborCrew& crew) const
{
    return pricing == PDFEstimatePricing::Sell ? crew.rate * (1.0 + markupPercent / 100.0) : crew.rate;
}

const PDFLaborCrew* PDFEstimateLibrary::findCrew(const QString& id) const
{
    auto it = std::find_if(crews.cbegin(), crews.cend(), [&id](const PDFLaborCrew& crew) { return crew.id == id; });
    return it != crews.cend() ? &*it : nullptr;
}

const PDFLaborCrew* PDFEstimateLibrary::getItemCrew(const PDFCostItem& item) const
{
    if (const PDFLaborCrew* crew = findCrew(item.crewId))
    {
        return crew;
    }
    if (const PDFLaborCrew* crew = findCrew(defaultCrewId))
    {
        return crew;
    }
    return crews.empty() ? nullptr : &crews.front();
}

const PDFLaborFactor* PDFEstimateLibrary::findLaborFactorByName(const QString& name) const
{
    const QString key = name.simplified().remove(QChar(' ')).toCaseFolded();
    if (key.isEmpty())
    {
        return nullptr;
    }

    auto it = std::find_if(laborFactors.cbegin(), laborFactors.cend(), [&key](const PDFLaborFactor& factor) { return factor.name.simplified().remove(QChar(' ')).toCaseFolded() == key; });
    return it != laborFactors.cend() ? &*it : nullptr;
}

PDFReal PDFEstimateLibrary::getWholeJobLaborMultiplier() const
{
    PDFReal multiplier = 1.0;
    for (const PDFLaborFactor& factor : laborFactors)
    {
        if (factor.wholeJob)
        {
            multiplier *= factor.getMultiplier();
        }
    }
    return multiplier;
}

PDFReal PDFEstimateLibrary::getLaborHours(const PDFAssembly& assembly) const
{
    PDFReal hours = 0.0;
    for (const PDFAssemblyComponent& component : assembly.components)
    {
        const PDFCostItem* item = findItem(component.itemId);
        if (!item || component.hasFormula())
        {
            continue;
        }

        // Labor of the installed quantity, without the waste
        const PDFReal quantity = component.quantity;
        const PDFReal laborUnit = component.hasLaborHours() ? component.laborHours : item->laborHours;
        hours += quantity * laborUnit;

        // Labor items in hours are the labor too
        if (item->category == PDFCostCategory::Labor && PDFEstimatorHelper::isHourUnit(item->unit))
        {
            hours += quantity;
        }
    }
    return hours;
}

void PDFEstimateLibrary::removeCrew(const QString& crewId)
{
    const QString id = crewId;
    crews.erase(std::remove_if(crews.begin(), crews.end(), [&id](const PDFLaborCrew& crew) { return crew.id == id; }), crews.end());
    for (PDFCostItem& item : items)
    {
        if (item.crewId == id)
        {
            item.crewId.clear();
        }
    }
    if (defaultCrewId == id)
    {
        defaultCrewId.clear();
    }
}

bool PDFEstimateLibrary::importLaborUnits(const QByteArray& data, int& updatedCount, int& addedCount, QString* errorMessage, QStringList* skippedItems)
{
    updatedCount = 0;
    addedCount = 0;

    // Inch marks in the names (3/4" EMT) and other encodings are read as in the price lists
    const std::vector<QStringList> rows = PDFPriceListImport::readCsv(data).rows;
    if (rows.empty())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("The file is empty.");
        }
        return false;
    }

    // Columns by the header, or Item, Unit, Hours, Per without it
    int nameColumn = 0;
    int unitColumn = 1;
    int hoursColumn = 2;
    int perColumn = 3;
    int crewColumn = -1;
    size_t firstRow = 0;

    auto findColumn = [](const QStringList& header, const QStringList& names)
    {
        for (int i = 0; i < header.size(); ++i)
        {
            const QString key = header[i].simplified().toLower();
            if (names.contains(key))
            {
                return i;
            }
        }
        return -1;
    };

    // A title can be above the header
    for (size_t rowIndex = 0; rowIndex < rows.size() && rowIndex < 20; ++rowIndex)
    {
        const QStringList& header = rows[rowIndex];
        const int headerName = findColumn(header, { "item", "name", "description", "cost item", "material" });
        const int headerHours = findColumn(header, { "hours", "hrs", "labor", "labor hours", "hours per unit", "labor units", "labor unit", "manhours", "man hours", "hr" });
        if (headerName >= 0 && headerHours >= 0)
        {
            nameColumn = headerName;
            hoursColumn = headerHours;
            unitColumn = findColumn(header, { "unit", "uom", "units" });
            perColumn = findColumn(header, { "per", "per units", "per quantity", "per qty" });
            crewColumn = findColumn(header, { "crew" });
            firstRow = rowIndex + 1;
            break;
        }
    }

    auto readNumber = [](const QString& value, PDFReal& number)
    {
        bool ok = false;
        QString text = value.trimmed();
        number = text.toDouble(&ok);
        if (!ok)
        {
            number = QLocale().toDouble(text, &ok);
        }
        if (!ok)
        {
            number = text.replace(QChar(','), QChar('.')).toDouble(&ok);
        }
        return ok && std::isfinite(number);
    };

    int importedCount = 0;
    for (size_t rowIndex = firstRow; rowIndex < rows.size(); ++rowIndex)
    {
        const QStringList& row = rows[rowIndex];
        const QString name = row.value(nameColumn).trimmed();
        PDFReal hours = 0.0;
        if (name.isEmpty() || !readNumber(row.value(hoursColumn), hours) || hours < 0.0)
        {
            continue;
        }

        // Hours are often given per C (100) or per M (1000), in the column of the quantity or of the unit
        const QString per = perColumn >= 0 ? row.value(perColumn).trimmed() : QString();
        const QString hoursUnit = PDFPriceListImport::getUnitWithQuantity(per, unitColumn >= 0 ? row.value(unitColumn) : QString());
        const PDFReal hoursQuantity = PDFPriceListImport::getUnitQuantity(hoursUnit);
        const QString unit = hoursQuantity == 1.0 ? hoursUnit : PDFPriceListImport::getBaseUnit(hoursUnit);
        QString crewId;
        if (crewColumn >= 0)
        {
            const QString crewName = row.value(crewColumn).trimmed();
            auto crewIt = std::find_if(crews.cbegin(), crews.cend(), [&crewName](const PDFLaborCrew& crew) { return crew.name.compare(crewName, Qt::CaseInsensitive) == 0; });
            if (crewIt != crews.cend())
            {
                crewId = crewIt->id;
            }
        }

        const QString key = name.simplified().toCaseFolded();
        auto it = std::find_if(items.begin(), items.end(), [&key](const PDFCostItem& item) { return item.name.simplified().toCaseFolded() == key; });
        if (it != items.end())
        {
            if (it->unit.trimmed().isEmpty())
            {
                it->unit = unit;
            }

            PDFReal itemHours = 0.0;
            if (!PDFPriceListImport::convertUnit(hours, hoursUnit, it->unit, itemHours))
            {
                // Hours per piece are not hours per foot
                if (skippedItems)
                {
                    *skippedItems << PDFTranslationContext::tr("%1 (unit %2 of the file, %3 of the item)").arg(it->name, hoursUnit, it->unit);
                }
                continue;
            }
            it->laborHours = itemHours;
            if (!crewId.isEmpty())
            {
                it->crewId = crewId;
            }
            ++updatedCount;
        }
        else
        {
            PDFCostItem item;
            item.id = createId();
            item.name = name;
            item.category = PDFCostCategory::Material;
            item.unit = unit;
            item.laborHours = hours / hoursQuantity;
            item.crewId = crewId;
            items.push_back(std::move(item));
            ++addedCount;
        }
        ++importedCount;
    }

    if (importedCount == 0 && errorMessage)
    {
        *errorMessage = (skippedItems && !skippedItems->isEmpty()) ? PDFTranslationContext::tr("No labor unit has been imported, the units of the file differ from the units of the cost items.")
                                                                   : PDFTranslationContext::tr("The file has no labor units. Expected columns: Item, Unit, Hours (and optionally Per and Crew).");
    }
    return importedCount > 0;
}

void PDFEstimateLibrary::removeItem(const QString& itemId)
{
    // The id can be a reference into the removed item, so it is copied
    const QString id = itemId;
    items.erase(std::remove_if(items.begin(), items.end(), [&id](const PDFCostItem& item) { return item.id == id; }), items.end());

    for (PDFAssembly& assembly : assemblies)
    {
        assembly.components.erase(std::remove_if(assembly.components.begin(), assembly.components.end(), [&id](const PDFAssemblyComponent& component) { return component.itemId == id; }), assembly.components.end());
    }
}

QString PDFEstimateLibrary::createId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QByteArray PDFEstimateLibrary::toJson() const
{
    QJsonObject object;
    object["version"] = 1;
    object["materialTaxPercent"] = materialTaxPercent;
    object["markupPercent"] = markupPercent;
    if (pricing == PDFEstimatePricing::Sell)
    {
        object["pricing"] = QStringLiteral("sell");
    }

    QJsonArray itemsArray;
    for (const PDFCostItem& item : items)
    {
        itemsArray.append(item.toJson());
    }
    object["items"] = itemsArray;

    QJsonArray assembliesArray;
    for (const PDFAssembly& assembly : assemblies)
    {
        assembliesArray.append(assembly.toJson());
    }
    object["assemblies"] = assembliesArray;

    if (!crews.empty())
    {
        QJsonArray crewsArray;
        for (const PDFLaborCrew& crew : crews)
        {
            crewsArray.append(crew.toJson());
        }
        object["crews"] = crewsArray;
    }
    if (!defaultCrewId.isEmpty())
    {
        object["defaultCrew"] = defaultCrewId;
    }
    if (!laborFactors.empty())
    {
        QJsonArray factorsArray;
        for (const PDFLaborFactor& factor : laborFactors)
        {
            factorsArray.append(factor.toJson());
        }
        object["laborFactors"] = factorsArray;
    }
    if (!quoteWording.isEmpty())
    {
        object["quoteWording"] = quoteWording.toJson();
    }
    if (!smallJobRules.isEmpty())
    {
        object["smallJobRules"] = smallJobRules.toJson();
    }
    if (!wireSizing.isDefault())
    {
        object["wireSizing"] = wireSizing.toJson();
    }

    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFEstimateLibrary PDFEstimateLibrary::fromJson(const QByteArray& data, bool* ok)
{
    PDFEstimateLibrary library;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject() ||
        (!document.object().contains("items") && !document.object().contains("assemblies")))
    {
        if (ok)
        {
            *ok = false;
        }
        return library;
    }

    const QJsonObject object = document.object();
    library.materialTaxPercent = object["materialTaxPercent"].toDouble();
    library.markupPercent = object["markupPercent"].toDouble();
    if (!std::isfinite(library.materialTaxPercent))
    {
        library.materialTaxPercent = 0.0;
    }
    if (!std::isfinite(library.markupPercent))
    {
        library.markupPercent = 0.0;
    }
    library.pricing = object["pricing"].toString() == QLatin1String("sell") ? PDFEstimatePricing::Sell : PDFEstimatePricing::Cost;

    for (const QJsonValue& value : object["items"].toArray())
    {
        PDFCostItem item = PDFCostItem::fromJson(value.toObject());
        if (!item.id.isEmpty() && !item.name.isEmpty() && !library.findItem(item.id))
        {
            library.items.push_back(std::move(item));
        }
    }

    for (const QJsonValue& value : object["assemblies"].toArray())
    {
        PDFAssembly assembly = PDFAssembly::fromJson(value.toObject());
        if (!assembly.id.isEmpty() && !assembly.name.isEmpty() && !library.findAssembly(assembly.id))
        {
            library.assemblies.push_back(std::move(assembly));
        }
    }

    for (const QJsonValue& value : object["crews"].toArray())
    {
        PDFLaborCrew crew = PDFLaborCrew::fromJson(value.toObject());
        if (!crew.id.isEmpty() && !crew.name.isEmpty() && !library.findCrew(crew.id))
        {
            library.crews.push_back(std::move(crew));
        }
    }
    library.defaultCrewId = object["defaultCrew"].toString();

    for (const QJsonValue& value : object["laborFactors"].toArray())
    {
        PDFLaborFactor factor = PDFLaborFactor::fromJson(value.toObject());
        if (!factor.id.isEmpty() && !factor.name.isEmpty())
        {
            library.laborFactors.push_back(std::move(factor));
        }
    }

    library.quoteWording = PDFQuoteWording::fromJson(object["quoteWording"].toObject());
    library.smallJobRules = PDFSmallJobRules::fromJson(object["smallJobRules"].toObject());
    library.wireSizing = PDFWireSizingSettings::fromJson(object["wireSizing"].toObject());

    if (ok)
    {
        *ok = true;
    }
    return library;
}

QJsonObject PDFQuoteWording::toJson() const
{
    QJsonObject object;
    auto write = [&object](const char* key, const QString& text)
    {
        if (!text.isEmpty())
        {
            object[key] = text;
        }
    };
    write("intro", intro);
    write("scope", scope);
    write("inclusions", inclusions);
    write("exclusions", exclusions);
    write("assumptions", assumptions);
    write("terms", terms);
    return object;
}

PDFQuoteWording PDFQuoteWording::fromJson(const QJsonObject& object)
{
    PDFQuoteWording wording;
    wording.intro = object["intro"].toString();
    wording.scope = object["scope"].toString();
    wording.inclusions = object["inclusions"].toString();
    wording.exclusions = object["exclusions"].toString();
    wording.assumptions = object["assumptions"].toString();
    wording.terms = object["terms"].toString();
    return wording;
}

int PDFSmallJobRules::getCrewDays(PDFReal laborHours) const
{
    if (!(laborHours > 0.0) || !(crewDayHours > 0.0))
    {
        return 0;
    }
    return qMax(1, int(std::ceil(laborHours / crewDayHours - 1e-6)));
}

QJsonObject PDFSmallJobRules::toJson() const
{
    QJsonObject object;
    object["minimumCharge"] = minimumCharge;
    object["travelPerCrewDay"] = travelPerCrewDay;
    object["mobilizationCharge"] = mobilizationCharge;
    object["crewDayHours"] = crewDayHours;
    object["roundUpToCrewDays"] = roundUpToCrewDays;
    return object;
}

PDFSmallJobRules PDFSmallJobRules::fromJson(const QJsonObject& object)
{
    PDFSmallJobRules rules;
    auto read = [&object](const char* key, PDFReal defaultValue, PDFReal maximum)
    {
        const PDFReal value = object[key].toDouble(defaultValue);
        return std::isfinite(value) ? qBound(0.0, value, maximum) : defaultValue;
    };
    rules.minimumCharge = read("minimumCharge", 0.0, 1e9);
    rules.travelPerCrewDay = read("travelPerCrewDay", 0.0, 1e9);
    rules.mobilizationCharge = read("mobilizationCharge", 0.0, 1e9);
    rules.crewDayHours = read("crewDayHours", 8.0, 24.0);
    rules.roundUpToCrewDays = object["roundUpToCrewDays"].toBool();
    return rules;
}

QString PDFEstimateLibrary::getBuiltInFileName()
{
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("estimate-library.json"));
}

QString PDFEstimateLibrary::getChosenLibraryFile()
{
    return PDFEstimatorHelper::readLibraryLocation()["file"].toString().trimmed();
}

bool PDFEstimateLibrary::setLibraryFile(const QString& fileName)
{
    const QString locationFileName = QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("price-library-location.json"));
    if (fileName.trimmed().isEmpty())
    {
        return !QFile::exists(locationFileName) || QFile::remove(locationFileName);
    }

    QDir().mkpath(QFileInfo(locationFileName).absolutePath());
    QSaveFile file(locationFileName);
    if (!file.open(QFile::WriteOnly))
    {
        return false;
    }

    QJsonObject object;
    const QString filePath = QDir::cleanPath(QFileInfo(fileName.trimmed()).absoluteFilePath());
    object["file"] = filePath;
    if (!QFileInfo::exists(filePath))
    {
        // The file is created by the first saving, until then it is not missing
        object["new"] = true;
    }
    file.write(QJsonDocument(object).toJson());
    return file.commit();
}

QString PDFEstimateLibrary::getDefaultFileName()
{
    const QString chosenFile = getChosenLibraryFile();
    if (!chosenFile.isEmpty())
    {
        return chosenFile;
    }

    const QString environmentFile = qEnvironmentVariable("PDF4QT_PRICE_LIBRARY").trimmed();
    if (!environmentFile.isEmpty())
    {
        return environmentFile;
    }

    return getBuiltInFileName();
}

std::vector<const PDFCostItem*> PDFEstimateLibrary::getPlaceholderItems() const
{
    std::vector<const PDFCostItem*> result;
    for (const PDFCostItem& item : items)
    {
        if (item.placeholder)
        {
            result.push_back(&item);
        }
    }
    return result;
}

PDFEstimateLibrary PDFEstimatorHelper::parseLibraryFile(const QByteArray& data, bool* ok)
{
    static QMutex mutex;
    static QByteArray lastData;
    static PDFEstimateLibrary lastLibrary;
    static bool lastOk = false;

    QMutexLocker lock(&mutex);
    if (lastData.isEmpty() || lastData != data)
    {
        lastLibrary = PDFEstimateLibrary::fromJson(data, &lastOk);
        lastData = data;
    }
    if (ok)
    {
        *ok = lastOk;
    }
    return lastLibrary;
}

PDFEstimateLibrary PDFEstimateLibrary::load(const QString& fileName)
{
    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (!file.open(QFile::ReadOnly))
    {
        return PDFEstimateLibrary();
    }

    return PDFEstimatorHelper::parseLibraryFile(file.readAll(), nullptr);
}

bool PDFEstimateLibrary::isChosenLibraryMissing(const QString& fileName)
{
    const QJsonObject location = PDFEstimatorHelper::readLibraryLocation();
    const QString chosenFile = location["file"].toString().trimmed();
    return !chosenFile.isEmpty() && !location["new"].toBool() && (fileName.isEmpty() || QDir::cleanPath(fileName) == chosenFile) && !QFileInfo::exists(chosenFile);
}

QString PDFEstimateLibrary::getFileError(const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    if (!QFileInfo::exists(effectiveFileName))
    {
        // A library, which was never saved, is empty. The file chosen by the user existed, so its
        // prices are somewhere else (drive or OneDrive folder not available, file moved or renamed).
        return isChosenLibraryMissing(fileName) ? PDFTranslationContext::tr("The price library '%1' can't be found. The drive or the shared folder is not available, or the file was moved or renamed.").arg(QDir::toNativeSeparators(effectiveFileName))
                                                : QString();
    }

    QFile file(effectiveFileName);
    if (!file.open(QFile::ReadOnly))
    {
        return PDFTranslationContext::tr("The price library '%1' can't be opened: %2").arg(QDir::toNativeSeparators(effectiveFileName), file.errorString());
    }

    bool ok = false;
    PDFEstimatorHelper::parseLibraryFile(file.readAll(), &ok);
    return ok ? QString() : PDFTranslationContext::tr("The price library '%1' is damaged and can't be read.").arg(QDir::toNativeSeparators(effectiveFileName));
}

QString PDFEstimateLibrary::getBackupFileName(const QString& fileName)
{
    return (fileName.isEmpty() ? getDefaultFileName() : fileName) + QStringLiteral(".bak");
}

bool PDFEstimateLibrary::hasBackup(const QString& fileName)
{
    const QString backupFileName = getBackupFileName(fileName);
    return QFileInfo::exists(backupFileName) && getFileError(backupFileName).isEmpty();
}

bool PDFEstimateLibrary::restoreBackup(const QString& fileName)
{
    if (!hasBackup(fileName))
    {
        return false;
    }

    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    if (QFileInfo::exists(effectiveFileName))
    {
        QString damagedFileName = effectiveFileName + QStringLiteral(".damaged");
        for (int i = 2; QFileInfo::exists(damagedFileName); ++i)
        {
            damagedFileName = QString("%1.damaged%2").arg(effectiveFileName).arg(i);
        }
        if (!QFile::rename(effectiveFileName, damagedFileName))
        {
            return false;
        }
    }
    return QFile::copy(getBackupFileName(fileName), effectiveFileName);
}

bool PDFEstimateLibrary::save(const PDFEstimateLibrary& library, const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    if (!getFileError(effectiveFileName).isEmpty())
    {
        // The file could hold the prices of the user, only this program can't read them
        return false;
    }

    QDir().mkpath(QFileInfo(effectiveFileName).absolutePath());

    QFile oldFile(effectiveFileName);
    if (oldFile.open(QFile::ReadOnly))
    {
        // A failed backup doesn't stop the saving
        const QByteArray oldData = oldFile.readAll();
        oldFile.close();
        if (oldData != library.toJson())
        {
            QSaveFile backupFile(getBackupFileName(effectiveFileName));
            if (backupFile.open(QFile::WriteOnly) && backupFile.write(oldData) == oldData.size())
            {
                backupFile.commit();
            }
        }
    }

    QSaveFile file(effectiveFileName);
    if (!file.open(QFile::WriteOnly))
    {
        return false;
    }

    const QByteArray data = library.toJson();
    if (file.write(data) != data.size() || !file.commit())
    {
        return false;
    }

    if (PDFEstimatorHelper::readLibraryLocation()["new"].toBool() && QDir::cleanPath(effectiveFileName) == getChosenLibraryFile())
    {
        // The new file of the user exists now, from now on it can be missing
        setLibraryFile(effectiveFileName);
    }
    return true;
}

PDFEstimateLibrary PDFEstimateLibrary::merge(const PDFEstimateLibrary& base, const PDFEstimateLibrary& own, const PDFEstimateLibrary& other)
{
    if (other == base || other == own)
    {
        return own;
    }

    PDFEstimateLibrary result = own;
    result.items = PDFEstimatorHelper::mergeEntries(base.items, own.items, other.items);
    result.assemblies = PDFEstimatorHelper::mergeEntries(base.assemblies, own.assemblies, other.assemblies);
    result.crews = PDFEstimatorHelper::mergeEntries(base.crews, own.crews, other.crews);
    result.laborFactors = PDFEstimatorHelper::mergeEntries(base.laborFactors, own.laborFactors, other.laborFactors);

    // Items removed by one program and used by an assembly changed by the other one are kept
    for (const PDFAssembly& assembly : result.assemblies)
    {
        for (const PDFAssemblyComponent& component : assembly.components)
        {
            if (!result.findItem(component.itemId))
            {
                const PDFCostItem* item = own.findItem(component.itemId);
                item = item ? item : other.findItem(component.itemId);
                if (item)
                {
                    result.items.push_back(PDFCostItem(*item));
                }
            }
        }
    }

    auto mergeValue = [&base, &own, &other, &result](auto member)
    {
        if (own.*member == base.*member)
        {
            result.*member = other.*member;
        }
    };
    mergeValue(&PDFEstimateLibrary::materialTaxPercent);
    mergeValue(&PDFEstimateLibrary::markupPercent);
    mergeValue(&PDFEstimateLibrary::defaultCrewId);
    mergeValue(&PDFEstimateLibrary::pricing);
    mergeValue(&PDFEstimateLibrary::quoteWording);
    mergeValue(&PDFEstimateLibrary::smallJobRules);
    mergeValue(&PDFEstimateLibrary::wireSizing);
    return result;
}

PDFEstimateLibrary PDFEstimateLibrary::mergeWithFile(const PDFEstimateLibrary& base, const PDFEstimateLibrary& own, const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    if (!QFileInfo::exists(effectiveFileName) || !getFileError(effectiveFileName).isEmpty())
    {
        return own;
    }
    return merge(base, own, load(effectiveFileName));
}

PDFEstimateLibrary PDFEstimateLibrary::createExample()
{
    PDFEstimateLibrary library;

    // Crews and the difficulty factors of the labor
    PDFLaborCrew electricianCrew{ createId(), PDFTranslationContext::tr("Electrician"), 95.0, true };
    PDFLaborCrew laborerCrew{ createId(), PDFTranslationContext::tr("Laborer"), 55.0, true };
    library.crews = { electricianCrew, laborerCrew };
    library.defaultCrewId = electricianCrew.id;
    library.laborFactors = { { createId(), PDFTranslationContext::tr("Night Work"), 25.0, false },
                             { createId(), PDFTranslationContext::tr("Height over 20 ft"), 15.0, false },
                             { createId(), PDFTranslationContext::tr("Hand Dig"), 50.0, false } };

    // Labor units are the hours to install one unit of the item
    auto addItem = [&library](const QString& name, PDFCostCategory category, const QString& unit, PDFReal unitCost, PDFReal laborHours = 0.0, const QString& crewId = QString())
    {
        PDFCostItem item;
        item.id = createId();
        item.name = name;
        item.category = category;
        item.unit = unit;
        item.unitCost = unitCost;
        item.laborHours = laborHours;
        item.crewId = crewId;
        item.placeholder = true;
        library.items.push_back(item);
        return item.id;
    };

    const QString areaLight = addItem(PDFTranslationContext::tr("LED area light, 150 W"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 650.0, 1.5);
    const QString pole = addItem(PDFTranslationContext::tr("Square steel pole, 20 ft"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 900.0, 1.5);
    const QString base = addItem(PDFTranslationContext::tr("Concrete pole base, 24 in x 8 ft"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 450.0, 2.0, laborerCrew.id);
    const QString wallPack = addItem(PDFTranslationContext::tr("LED wall pack, 40 W"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 220.0, 1.5);
    const QString pullBox = addItem(PDFTranslationContext::tr("Pull box"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 85.0, 1.0);
    const QString conduit = addItem(PDFTranslationContext::tr("PVC conduit, 1 in, Sch 40"), PDFCostCategory::Material, PDFTranslationContext::tr("ft"), 1.2, 0.02);
    const QString wire = addItem(PDFTranslationContext::tr("THHN wire, #10"), PDFCostCategory::Material, PDFTranslationContext::tr("ft"), 0.35);
    const QString coupling = addItem(PDFTranslationContext::tr("PVC coupling, 1 in"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 0.9);
    const QString auger = addItem(PDFTranslationContext::tr("Auger truck"), PDFCostCategory::Equipment, PDFTranslationContext::tr("hr"), 150.0);
    const QString trenching = addItem(PDFTranslationContext::tr("Trenching and backfill, 24 in deep"), PDFCostCategory::Subcontract, PDFTranslationContext::tr("ft"), 6.0);

    auto addAssembly = [&library](const QString& name, PDFAssemblyBasis basis, const QString& unit, std::vector<PDFAssemblyComponent> components)
    {
        PDFAssembly assembly;
        assembly.id = createId();
        assembly.name = name;
        assembly.basis = basis;
        assembly.unit = unit;
        assembly.components = std::move(components);
        library.assemblies.push_back(std::move(assembly));
    };

    addAssembly(QStringLiteral("SL1"), PDFAssemblyBasis::Count, QString(), { { areaLight, 1.0 }, { pole, 1.0 }, { base, 1.0 }, { auger, 1.0 } });
    addAssembly(QStringLiteral("WP1"), PDFAssemblyBasis::Count, QString(), { { wallPack, 1.0 } });
    addAssembly(PDFTranslationContext::tr("Pull Box"), PDFAssemblyBasis::Count, QString(), { { pullBox, 1.0 } });
    // Three conductors and 10 % for the waste and the connections, a coupling
    // for each 10 ft stick of the conduit of each run
    PDFAssemblyComponent wireComponent{ wire, 3.0 };
    wireComponent.wastePercent = 10.0;
    PDFAssemblyComponent couplingComponent{ coupling, 1.0 };
    couplingComponent.formula = QStringLiteral("Ceil([LengthFt] / 10)");
    addAssembly(PDFTranslationContext::tr("Trench"), PDFAssemblyBasis::Length, QStringLiteral("ft"), { { trenching, 1.0 }, { conduit, 1.0 }, wireComponent, couplingComponent });

    // Conduit run with drops (see PDFTakeoffRuns): the conduit of the run and of
    // the homerun, the wire by the formula of the run item, a sweep elbow for each drop
    auto runProperty = [](PDFTakeoffRuns::Property property) { return PDFTakeoffRuns::getPropertyName(property); };
    const QString elbow = addItem(PDFTranslationContext::tr("PVC sweep elbow, 1 in"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 4.5, 0.1);
    PDFAssemblyComponent runConduit{ conduit, 1.0 };
    PDFAssemblyComponent homerunConduit{ conduit, 0.0 };
    homerunConduit.formula = QString("If([%1] > 0, [%2], 0)").arg(runProperty(PDFTakeoffRuns::Property::Homerun), runProperty(PDFTakeoffRuns::Property::HomerunLength));
    PDFAssemblyComponent runWire{ wire, 3.0 };
    runWire.formula = QString("[%1]").arg(runProperty(PDFTakeoffRuns::Property::WireLength));
    PDFAssemblyComponent runCoupling{ coupling, 0.1 };
    runCoupling.formula = QString("Ceil([%1] / 10)").arg(runProperty(PDFTakeoffRuns::Property::ConduitLength));
    PDFAssemblyComponent runElbow{ elbow, 0.0 };
    runElbow.formula = QString("Max([Drops] + [%1], 0)").arg(runProperty(PDFTakeoffRuns::Property::ExtraDrops));
    addAssembly(PDFTranslationContext::tr("Conduit Run"), PDFAssemblyBasis::Length, QStringLiteral("ft"), { runConduit, homerunConduit, runWire, runCoupling, runElbow });

    return library;
}

std::vector<PDFEstimate::CrewTotal> PDFEstimate::getCrewTotals() const
{
    std::vector<CrewTotal> totals;
    for (const PDFEstimateLine& line : lines)
    {
        if (!line.priced || line.laborHours <= 0.0)
        {
            continue;
        }

        auto it = std::find_if(totals.begin(), totals.end(), [&line](const CrewTotal& total) { return total.crewId == line.itemId; });
        if (it == totals.end())
        {
            CrewTotal total;
            total.crewId = line.itemId;
            total.name = line.itemName;
            total.rate = line.unitCost;
            totals.push_back(total);
            it = std::prev(totals.end());
        }

        if (qFuzzyIsNull(it->rate))
        {
            // Rate of the lines, which charge the labor (the others have it in their sell price)
            it->rate = line.unitCost;
        }

        it->hours += line.laborHours;
        it->total += line.total;
    }

    for (CrewTotal& total : totals)
    {
        if (total.crewId.startsWith(QLatin1String(PDFEstimator::LABOR_LINE_PREFIX)))
        {
            total.crewId = total.crewId.mid(int(qstrlen(PDFEstimator::LABOR_LINE_PREFIX)));
        }
        else
        {
            total.crewId.clear();
        }
    }

    return totals;
}

std::vector<PDFEstimateItemTotal> PDFEstimate::getItemTotals() const
{
    std::vector<PDFEstimateItemTotal> totals;
    std::set<QString> errorItemIds;

    for (const PDFEstimateLine& line : lines)
    {
        if (!line.priced)
        {
            continue;
        }

        auto it = std::find_if(totals.begin(), totals.end(), [&line](const PDFEstimateItemTotal& total) { return total.itemId == line.itemId; });
        if (it == totals.end())
        {
            PDFEstimateItemTotal total;
            total.itemId = line.itemId;
            total.itemName = line.itemName;
            total.category = line.category;
            total.unit = line.unit;
            total.unitCost = line.unitCost;
            totals.push_back(total);
            it = std::prev(totals.end());
        }

        it->quantity += line.quantity;
        it->total += line.total;
        if (line.formulaErrorCount > 0)
        {
            errorItemIds.insert(line.itemId);
        }
    }

    // Items not needed by the takeoff (their formulas gave zero) are left out, an item is kept
    // when its quantity is not known because of an error of its formula
    std::erase_if(totals, [&errorItemIds](const PDFEstimateItemTotal& total) { return total.quantity == 0.0 && total.total == 0.0 && !errorItemIds.count(total.itemId); });

    std::stable_sort(totals.begin(), totals.end(), [](const PDFEstimateItemTotal& left, const PDFEstimateItemTotal& right)
    {
        if (left.category != right.category)
        {
            return left.category < right.category;
        }
        return QString::localeAwareCompare(left.itemName, right.itemName) < 0;
    });

    return totals;
}

PDFEstimate PDFEstimator::calculate(const PDFEstimateLibrary& library, const PDFMarkupsSummaryItems& takeoff, const PDFMarkupsListItems* markups)
{
    PDFEstimate estimate;
    estimate.pricing = library.pricing;
    estimate.smallJobRules = library.smallJobRules;
    const bool sellPricing = library.pricing == PDFEstimatePricing::Sell;

    // Sell prices are all-in prices, the tax and the markup are in them
    estimate.materialTaxPercent = sellPricing ? 0.0 : library.materialTaxPercent;
    estimate.markupPercent = sellPricing ? 0.0 : library.markupPercent;
    estimate.laborMultiplier = library.getWholeJobLaborMultiplier();

    auto addUnpricedLine = [&estimate](const PDFMarkupsSummaryItem& row, const PDFAssembly* assembly, PDFReal quantity, const QString& unit, const QString& note)
    {
        PDFEstimateLine line;
        line.space = row.space;
        line.takeoffLabel = row.label;
        line.kind = row.kind;
        line.takeoffQuantity = quantity;
        line.takeoffUnit = unit;
        if (assembly)
        {
            line.assemblyId = assembly->id;
            line.assemblyName = assembly->name;
        }
        line.priced = false;
        line.note = note;
        estimate.lines.push_back(std::move(line));
        ++estimate.unpricedCount;
    };

    for (size_t takeoffRowIndex = 0; takeoffRowIndex < takeoff.size(); ++takeoffRowIndex)
    {
        const PDFMarkupsSummaryItem& row = takeoff[takeoffRowIndex];
        const size_t firstLineIndex = estimate.lines.size();

        // Takeoff item linked to an assembly is priced by it, other rows by the assemblies of their name
        std::vector<const PDFAssembly*> assemblies;
        if (const PDFAssembly* linkedAssembly = row.assemblyId.isEmpty() ? nullptr : library.findAssembly(row.assemblyId))
        {
            assemblies.push_back(linkedAssembly);
        }
        else
        {
            assemblies = library.findAssembliesByName(row.label);
        }
        const bool isTakeoffKind = row.kind == PDFMarkupKind::Count || row.kind == PDFMarkupKind::Length || row.kind == PDFMarkupKind::Area;

        if (assemblies.empty())
        {
            // Clouds, notes, text boxes etc. are not a takeoff, they are not listed
            if (isTakeoffKind)
            {
                const bool isLength = row.kind == PDFMarkupKind::Length && row.hasLength;
                const bool isArea = row.kind == PDFMarkupKind::Area && row.hasArea;
                const PDFReal quantity = isArea ? row.area : (isLength ? row.length : PDFReal(row.count));
                const QString unit = isArea ? row.areaUnit : (isLength ? row.lengthUnit : getDefaultUnit(PDFAssemblyBasis::Count));
                addUnpricedLine(row, nullptr, quantity, unit, PDFTranslationContext::tr("No assembly"));
            }
            continue;
        }

        // Two assemblies of the same basis charge the row twice
        for (size_t i = 0; i < assemblies.size(); ++i)
        {
            const PDFAssembly* assembly = assemblies[i];
            const bool isRepeated = std::any_of(assemblies.cbegin(), std::next(assemblies.cbegin(), i), [assembly](const PDFAssembly* other) { return other->basis == assembly->basis && other->column == assembly->column; });
            if (isRepeated)
            {
                QStringList names;
                for (const PDFAssembly* rowAssembly : assemblies)
                {
                    names << rowAssembly->name;
                }
                const QString text = QString("%1: %2").arg(row.label, names.join(QStringLiteral(" + ")));
                if (!estimate.multiplePricedRows.contains(text))
                {
                    estimate.multiplePricedRows << text;
                }
                break;
            }
        }

        for (const PDFAssembly* assembly : assemblies)
        {
            PDFReal quantity = 0.0;
            const QString unit = getAssemblyUnit(*assembly);

            switch (assembly->basis)
            {
                case PDFAssemblyBasis::Count:
                    quantity = row.count;
                    break;

                case PDFAssemblyBasis::Length:
                {
                    if (!row.hasLength)
                    {
                        addUnpricedLine(row, assembly, row.count, getDefaultUnit(PDFAssemblyBasis::Count), PDFTranslationContext::tr("No length measured"));
                        continue;
                    }

                    // An assembly without a unit is priced per the default unit shown for it
                    if (!convertLength(row.length, row.lengthUnit, unit, quantity))
                    {
                        addUnpricedLine(row, assembly, row.length, row.lengthUnit, PDFTranslationContext::tr("Can't convert %1 to %2").arg(row.lengthUnit, unit));
                        continue;
                    }
                    break;
                }

                case PDFAssemblyBasis::Area:
                {
                    if (!row.hasArea)
                    {
                        addUnpricedLine(row, assembly, row.count, getDefaultUnit(PDFAssemblyBasis::Count), PDFTranslationContext::tr("No area measured"));
                        continue;
                    }

                    if (!convertArea(row.area, row.areaUnit, unit, quantity))
                    {
                        addUnpricedLine(row, assembly, row.area, row.areaUnit, PDFTranslationContext::tr("Can't convert %1 to %2").arg(row.areaUnit, unit));
                        continue;
                    }
                    break;
                }

                case PDFAssemblyBasis::Column:
                {
                    quantity = row.getColumnTotal(assembly->column);
                    if (std::isnan(quantity))
                    {
                        addUnpricedLine(row, assembly, row.count, getDefaultUnit(PDFAssemblyBasis::Count), PDFTranslationContext::tr("No value of the column '%1'").arg(assembly->column));
                        continue;
                    }
                    break;
                }

                default:
                    Q_ASSERT(false);
                    break;
            }

            if (assembly->components.empty())
            {
                addUnpricedLine(row, assembly, quantity, unit, PDFTranslationContext::tr("Assembly has no items"));
                continue;
            }

            // Difficulty of the labor of the row (labor factors of the markups and of the whole job)
            QStringList unknownFactors;
            const PDFReal laborMultiplier = PDFEstimatorHelper::getRowLaborFactor(library, *assembly, row, markups, unknownFactors) * estimate.laborMultiplier;
            for (const QString& unknownFactor : unknownFactors)
            {
                const QString text = QString("%1: %2").arg(row.label, unknownFactor);
                if (!estimate.unknownLaborFactors.contains(text))
                {
                    estimate.unknownLaborFactors << text;
                }
            }

            for (const PDFAssemblyComponent& component : assembly->components)
            {
                const PDFCostItem* item = library.findItem(component.itemId);
                if (!item)
                {
                    addUnpricedLine(row, assembly, quantity, unit, PDFTranslationContext::tr("Missing cost item"));
                    continue;
                }

                // Quantity of the item: quantity per unit of the assembly, or the formula
                PDFReal itemQuantity = quantity * component.quantity;
                int errorCount = 0;
                int evaluatedCount = 0;
                QString error;
                if (component.hasFormula())
                {
                    itemQuantity = PDFEstimatorHelper::evaluateFormula(component.formula, *assembly, row, quantity, markups, evaluatedCount, errorCount, error);
                    if (evaluatedCount > 0 && errorCount == evaluatedCount)
                    {
                        addUnpricedLine(row, assembly, quantity, unit, PDFTranslationContext::tr("Formula error: %1").arg(error));
                        estimate.lines.back().itemId = item->id;
                        estimate.lines.back().itemName = item->name;
                        estimate.lines.back().formula = component.formula.trimmed();
                        estimate.lines.back().formulaErrorCount = errorCount;
                        ++estimate.formulaErrorCount;
                        --estimate.unpricedCount; // the row has its assembly, the error is counted as a formula error
                        continue;
                    }
                }
                // Labor is the work of the installed quantity, the waste is not installed
                const PDFReal installedQuantity = itemQuantity;
                itemQuantity *= component.getWasteFactor();

                PDFEstimateLine line;
                line.space = row.space;
                line.takeoffLabel = row.label;
                line.kind = row.kind;
                line.takeoffQuantity = quantity;
                line.takeoffUnit = unit;
                line.assemblyId = assembly->id;
                line.assemblyName = assembly->name;
                line.itemId = item->id;
                line.itemName = item->name;
                line.category = item->category;
                line.quantity = itemQuantity;
                line.unit = item->unit;
                line.unitCost = item->getPrice(library.pricing, library.markupPercent);
                line.priced = true;
                line.placeholder = item->placeholder;
                line.formula = component.formula.trimmed();
                line.formulaErrorCount = errorCount;
                if (errorCount > 0)
                {
                    line.note = PDFTranslationContext::tr("Formula error in %n markup(s): %1", nullptr, errorCount).arg(error);
                    ++estimate.formulaErrorCount;
                }

                // Labor items in hours are the labor, the difficulty factors apply to them
                if (item->category == PDFCostCategory::Labor && PDFEstimatorHelper::isHourUnit(item->unit))
                {
                    line.quantity *= laborMultiplier;
                    line.laborHours = line.quantity;
                }

                line.total = line.quantity * line.unitCost;
                line.cost = line.quantity * item->unitCost;
                estimate.categoryTotals[size_t(line.category)] += line.total;
                estimate.cost += line.cost;
                if (line.placeholder)
                {
                    ++estimate.placeholderCount;
                }
                estimate.laborHours += line.laborHours;

                // Labor unit of the item: a line of the labor of its crew
                const PDFReal laborUnit = component.hasLaborHours() ? component.laborHours : item->laborHours;
                PDFEstimateLine laborLine;
                if (laborUnit > 0.0)
                {
                    const PDFLaborCrew* crew = library.getItemCrew(*item);
                    laborLine = line;
                    laborLine.itemId = QString("%1%2").arg(QLatin1String(LABOR_LINE_PREFIX), crew ? crew->id : QString());
                    laborLine.itemName = crew ? crew->name : PDFTranslationContext::tr("Labor (no crew)");
                    laborLine.category = PDFCostCategory::Labor;
                    laborLine.quantity = installedQuantity * laborUnit * laborMultiplier;
                    laborLine.laborPerItemUnit = qFuzzyIsNull(line.quantity) ? laborUnit * laborMultiplier / component.getWasteFactor()
                                                                             : laborLine.quantity / line.quantity;
                    laborLine.unit = PDFTranslationContext::tr("hr");
                    laborLine.laborRate = crew ? library.getCrewRate(*crew) : 0.0;

                    // An all-in sell price includes the labor, only the hours are kept for the schedule
                    laborLine.laborInSellPrice = sellPricing && item->hasSellPrice();
                    laborLine.unitCost = laborLine.laborInSellPrice ? 0.0 : laborLine.laborRate;
                    laborLine.total = laborLine.quantity * laborLine.unitCost;
                    laborLine.cost = laborLine.quantity * (crew ? crew->rate : 0.0);
                    laborLine.placeholder = crew && crew->placeholder && !laborLine.laborInSellPrice;
                    if (laborLine.placeholder)
                    {
                        ++estimate.placeholderCount;
                    }
                    estimate.cost += laborLine.cost;
                    laborLine.laborHours = laborLine.quantity;
                    laborLine.crewId = crew ? crew->id : QString();
                    laborLine.formula.clear();
                    laborLine.formulaErrorCount = 0;
                    laborLine.note = crew ? PDFTranslationContext::tr("%1: %2 hr / %3").arg(item->name, formatLaborUnit(laborUnit), item->unit)
                                          : PDFTranslationContext::tr("No crew in the price library");
                    if (laborLine.laborInSellPrice)
                    {
                        laborLine.note = PDFTranslationContext::tr("%1 (in the sell price)").arg(laborLine.note);
                    }

                    estimate.categoryTotals[size_t(PDFCostCategory::Labor)] += laborLine.total;
                    estimate.laborHours += laborLine.laborHours;
                }

                estimate.lines.push_back(std::move(line));
                if (!laborLine.itemId.isEmpty())
                {
                    estimate.lines.push_back(std::move(laborLine));
                }
            }
        }

        for (size_t i = firstLineIndex; i < estimate.lines.size(); ++i)
        {
            estimate.lines[i].takeoffRowIndex = int(takeoffRowIndex);
        }
    }

    for (PDFReal categoryTotal : estimate.categoryTotals)
    {
        estimate.subtotal += categoryTotal;
    }

    // Subtotals of the spaces, if the takeoff is grouped by them
    const bool bySpace = std::any_of(takeoff.cbegin(), takeoff.cend(), [](const PDFMarkupsSummaryItem& row) { return !row.space.isEmpty(); });
    if (bySpace)
    {
        for (const PDFEstimateLine& line : estimate.lines)
        {
            auto it = std::find_if(estimate.spaceSubtotals.begin(), estimate.spaceSubtotals.end(), [&line](const auto& subtotal) { return subtotal.first == line.space; });
            if (it == estimate.spaceSubtotals.end())
            {
                estimate.spaceSubtotals.emplace_back(line.space, 0.0);
                it = std::prev(estimate.spaceSubtotals.end());
            }
            it->second += line.priced ? line.total : 0.0;
        }
    }

    estimate.tax = estimate.categoryTotals[size_t(PDFCostCategory::Material)] * estimate.materialTaxPercent / 100.0;
    estimate.markup = (estimate.subtotal + estimate.tax) * estimate.markupPercent / 100.0;
    estimate.total = estimate.subtotal + estimate.tax + estimate.markup;
    return estimate;
}

PDFEstimate PDFEstimator::calculate(const PDFEstimateLibrary& library, const PDFMarkupsListItems& markups, bool bySpace)
{
    const PDFMarkupsListItems pricedMarkups = getPricedMarkups(markups);
    PDFEstimate estimate = calculate(library, PDFMarkupsList::summarize(pricedMarkups, bySpace), &pricedMarkups);
    estimate.rejectedCount = getRejectedCount(markups);
    return estimate;
}

PDFMarkupsListItems PDFEstimator::getPricedMarkups(const PDFMarkupsListItems& markups)
{
    PDFMarkupsListItems result;
    result.reserve(markups.size());
    std::copy_if(markups.cbegin(), markups.cend(), std::back_inserter(result), &PDFEstimator::isPriced);
    return result;
}

int PDFEstimator::getRejectedCount(const PDFMarkupsListItems& markups)
{
    return int(std::count_if(markups.cbegin(), markups.cend(), [](const PDFMarkupsListItem& markup)
    {
        const bool isTakeoff = markup.kind == PDFMarkupKind::Count || markup.kind == PDFMarkupKind::Length || markup.kind == PDFMarkupKind::Area;
        return isTakeoff && !isPriced(markup);
    }));
}

void PDFEstimator::applyAssemblyItemProperties(const PDFEstimateLibrary& library, const PDFTakeoffItemLibrary& takeoffItems, PDFMarkupsListItems& markups)
{
    std::map<QString, const PDFTakeoffPropertyList*> propertiesOfLabel;
    for (PDFMarkupsListItem& markup : markups)
    {
        if (!markup.takeoffItemId.isEmpty() || !markup.takeoffProperties.empty() || !markup.takeoffInputs.empty())
        {
            continue;
        }

        const QString label = markup.getLabel().toLower();
        auto it = propertiesOfLabel.find(label);
        if (it == propertiesOfLabel.end())
        {
            const PDFTakeoffPropertyList* properties = nullptr;
            for (const PDFAssembly* assembly : library.findAssembliesByName(label))
            {
                auto itemIt = std::find_if(takeoffItems.items.cbegin(), takeoffItems.items.cend(), [assembly](const PDFTakeoffItem& item)
                {
                    return !item.properties.empty() && item.assemblyId == assembly->id;
                });
                if (itemIt != takeoffItems.items.cend())
                {
                    properties = &itemIt->properties;
                    break;
                }
            }
            it = propertiesOfLabel.emplace(label, properties).first;
        }

        if (it->second)
        {
            markup.takeoffProperties = *it->second;
        }
    }
}

QString PDFEstimator::getUnreadFilesError(const QStringList& unreadFiles)
{
    if (unreadFiles.isEmpty())
    {
        return QString();
    }

    constexpr int MAX_LISTED = 8;
    QStringList listed = unreadFiles.mid(0, MAX_LISTED);
    if (unreadFiles.size() > MAX_LISTED)
    {
        listed << PDFTranslationContext::tr("and %1 more").arg(unreadFiles.size() - MAX_LISTED);
    }
    return PDFTranslationContext::tr("%n plan file(s) of the job can't be read, their takeoff is missing in the bid: %1. Put the file back, or remove it from the job (tab Sheets).", nullptr, int(unreadFiles.size()))
        .arg(listed.join(QStringLiteral(", ")));
}

bool PDFEstimator::convertLength(PDFReal value, const QString& fromUnit, const QString& toUnit, PDFReal& result)
{
    const QString from = PDFEstimatorHelper::normalizeUnit(fromUnit);
    const QString to = PDFEstimatorHelper::normalizeUnit(toUnit);

    if (to.isEmpty() || from == to)
    {
        result = value;
        return true;
    }

    const PDFReal fromFactor = PDFEstimatorHelper::getMetersPerUnit(from);
    const PDFReal toFactor = PDFEstimatorHelper::getMetersPerUnit(to);
    if (fromFactor <= 0.0 || toFactor <= 0.0)
    {
        return false;
    }

    result = value * fromFactor / toFactor;
    return true;
}

bool PDFEstimator::convertArea(PDFReal value, const QString& fromUnit, const QString& toUnit, PDFReal& result)
{
    const QString from = PDFEstimatorHelper::normalizeUnit(fromUnit);
    const QString to = PDFEstimatorHelper::normalizeUnit(toUnit);

    if (to.isEmpty() || from == to)
    {
        result = value;
        return true;
    }

    const PDFReal fromFactor = PDFEstimatorHelper::getSquareMetersPerUnit(from);
    const PDFReal toFactor = PDFEstimatorHelper::getSquareMetersPerUnit(to);
    if (fromFactor <= 0.0 || toFactor <= 0.0)
    {
        return false;
    }

    result = value * fromFactor / toFactor;
    return true;
}

QString PDFEstimator::getCategoryName(PDFCostCategory category)
{
    switch (category)
    {
        case PDFCostCategory::Material:
            return PDFTranslationContext::tr("Material");
        case PDFCostCategory::Labor:
            return PDFTranslationContext::tr("Labor");
        case PDFCostCategory::Equipment:
            return PDFTranslationContext::tr("Equipment");
        case PDFCostCategory::Subcontract:
            return PDFTranslationContext::tr("Subcontract");
        case PDFCostCategory::Other:
            return PDFTranslationContext::tr("Other");
        default:
            break;
    }

    return QString();
}

PDFCostCategory PDFEstimator::getCategoryFromKey(const QString& key)
{
    for (int i = 0; i < int(PDFCostCategory::LastCategory); ++i)
    {
        if (getCategoryKey(PDFCostCategory(i)) == key)
        {
            return PDFCostCategory(i);
        }
    }

    return PDFCostCategory::Other;
}

QString PDFEstimator::getCategoryKey(PDFCostCategory category)
{
    switch (category)
    {
        case PDFCostCategory::Material:
            return QStringLiteral("material");
        case PDFCostCategory::Labor:
            return QStringLiteral("labor");
        case PDFCostCategory::Equipment:
            return QStringLiteral("equipment");
        case PDFCostCategory::Subcontract:
            return QStringLiteral("subcontract");
        default:
            break;
    }

    return QStringLiteral("other");
}

QString PDFEstimator::getBasisName(PDFAssemblyBasis basis)
{
    switch (basis)
    {
        case PDFAssemblyBasis::Count:
            return PDFTranslationContext::tr("Each (count)");
        case PDFAssemblyBasis::Length:
            return PDFTranslationContext::tr("Per length");
        case PDFAssemblyBasis::Area:
            return PDFTranslationContext::tr("Per area");
        case PDFAssemblyBasis::Column:
            return PDFTranslationContext::tr("Per column total");
        default:
            break;
    }

    return QString();
}

QString PDFEstimator::getDefaultUnit(PDFAssemblyBasis basis)
{
    switch (basis)
    {
        case PDFAssemblyBasis::Length:
            return QStringLiteral("ft");
        case PDFAssemblyBasis::Area:
            return QStringLiteral("sq ft");
        case PDFAssemblyBasis::Column:
            return QString();
        default:
            break;
    }

    return PDFTranslationContext::tr("ea");
}

QString PDFEstimator::getAssemblyUnit(const PDFAssembly& assembly)
{
    if (assembly.basis == PDFAssemblyBasis::Count || assembly.unit.trimmed().isEmpty())
    {
        return getDefaultUnit(assembly.basis);
    }

    return assembly.unit.trimmed();
}

QString PDFEstimator::formatCurrency(PDFReal value)
{
    return PDFEstimatorHelper::getCurrencyLocale().toCurrencyString(value, QString(), 2);
}

QString PDFEstimator::formatLaborUnit(PDFReal hours)
{
    return QString::number(std::round(hours * 10000.0) / 10000.0, 'g', 10);
}

QString PDFEstimator::formatPercent(PDFReal percent)
{
    return QString::number(std::round(percent * 10000.0) / 10000.0, 'g', 10);
}

QString PDFEstimator::formatUnitPrice(const PDFEstimateLibrary& library, const PDFAssembly& assembly)
{
    const QString price = formatCurrency(library.getUnitPrice(assembly));
    const QString unit = getAssemblyUnit(assembly);
    return assembly.hasFormula() ? PDFTranslationContext::tr("from %1 / %2").arg(price, unit) : PDFTranslationContext::tr("%1 / %2").arg(price, unit);
}

std::vector<QStringList> PDFEstimator::createLaborTable(const PDFEstimate& estimate)
{
    std::vector<QStringList> table;
    table.push_back(QStringList() << PDFTranslationContext::tr("Crew / Labor Item")
                                  << PDFTranslationContext::tr("Hours")
                                  << PDFTranslationContext::tr("Rate")
                                  << PDFTranslationContext::tr("Total"));

    PDFReal hours = 0.0;
    PDFReal total = 0.0;
    for (const PDFEstimate::CrewTotal& crewTotal : estimate.getCrewTotals())
    {
        table.push_back(QStringList() << crewTotal.name
                                      << PDFMarkupsList::formatValue(crewTotal.hours)
                                      << PDFEstimatorHelper::formatUnitAmount(crewTotal.rate)
                                      << PDFEstimatorHelper::formatAmount(crewTotal.total));
        hours += crewTotal.hours;
        total += crewTotal.total;
    }

    table.push_back(QStringList() << PDFTranslationContext::tr("Total") << PDFMarkupsList::formatValue(hours) << QString() << PDFEstimatorHelper::formatAmount(total));
    if (!qFuzzyCompare(estimate.laborMultiplier, 1.0))
    {
        table.push_back(QStringList() << PDFTranslationContext::tr("Labor factors of the whole job: x %1").arg(PDFMarkupsList::formatValue(estimate.laborMultiplier)));
    }

    // Labor hours of the takeoff items
    table.push_back(QStringList());
    table.push_back(QStringList() << PDFTranslationContext::tr("Takeoff Item") << PDFTranslationContext::tr("Hours") << QString() << PDFTranslationContext::tr("Total"));
    std::vector<std::pair<QString, std::pair<PDFReal, PDFReal>>> itemHours;
    for (const PDFEstimateLine& line : estimate.lines)
    {
        if (!line.priced || line.laborHours <= 0.0)
        {
            continue;
        }

        const QString label = line.space.isEmpty() ? line.takeoffLabel : QString("%1 (%2)").arg(line.takeoffLabel, PDFSpaces::getDisplayName(line.space));
        auto it = std::find_if(itemHours.begin(), itemHours.end(), [&label](const auto& item) { return item.first == label; });
        if (it == itemHours.end())
        {
            itemHours.emplace_back(label, std::make_pair(0.0, 0.0));
            it = std::prev(itemHours.end());
        }
        it->second.first += line.laborHours;
        it->second.second += line.total;
    }
    for (const auto& [label, values] : itemHours)
    {
        table.push_back(QStringList() << label << PDFMarkupsList::formatValue(values.first) << QString() << PDFEstimatorHelper::formatAmount(values.second));
    }

    return table;
}

std::vector<QStringList> PDFEstimator::createTable(const PDFEstimate& estimate)
{
    std::vector<QStringList> table;

    table.push_back(QStringList() << PDFTranslationContext::tr("Takeoff Item")
                                  << PDFTranslationContext::tr("Takeoff Qty")
                                  << PDFTranslationContext::tr("Takeoff Unit")
                                  << PDFTranslationContext::tr("Cost Item")
                                  << PDFTranslationContext::tr("Category")
                                  << PDFTranslationContext::tr("Quantity")
                                  << PDFTranslationContext::tr("Unit")
                                  << PDFTranslationContext::tr("Unit Cost")
                                  << PDFTranslationContext::tr("Total"));
    if (estimate.hasSpaces())
    {
        table.front() << PDFTranslationContext::tr("Space");
    }

    for (const PDFEstimateLine& line : estimate.lines)
    {
        QStringList row;
        row << line.takeoffLabel
            << PDFMarkupsList::formatValue(line.takeoffQuantity)
            << line.takeoffUnit;

        if (line.priced)
        {
            row << (line.note.isEmpty() ? line.itemName : QString("%1 (%2)").arg(line.itemName, line.note))
                << getCategoryName(line.category)
                << PDFMarkupsList::formatValue(line.quantity)
                << line.unit
                << PDFEstimatorHelper::formatUnitAmount(line.unitCost)
                << PDFEstimatorHelper::formatAmount(line.total);
        }
        else
        {
            row << line.note << QString() << QString() << QString() << QString() << QString();
        }

        if (estimate.hasSpaces())
        {
            row << PDFSpaces::getDisplayName(line.space);
        }

        table.push_back(row);
    }

    auto addTotalRow = [&table](const QString& label, PDFReal value)
    {
        QStringList row;
        for (int i = 0; i < 7; ++i)
        {
            row << QString();
        }
        row << label << PDFEstimatorHelper::formatAmount(value);
        table.push_back(row);
    };

    table.push_back(QStringList());
    for (const auto& [space, subtotal] : estimate.spaceSubtotals)
    {
        addTotalRow(PDFTranslationContext::tr("Space: %1").arg(PDFSpaces::getDisplayName(space)), subtotal);
    }
    if (estimate.laborHours > 0.0)
    {
        QStringList row;
        for (int i = 0; i < 7; ++i)
        {
            row << QString();
        }
        row << PDFTranslationContext::tr("Labor Hours") << PDFMarkupsList::formatValue(estimate.laborHours);
        table.push_back(row);
    }
    for (size_t i = 0; i < estimate.categoryTotals.size(); ++i)
    {
        if (!qFuzzyIsNull(estimate.categoryTotals[i]))
        {
            addTotalRow(getCategoryName(PDFCostCategory(i)), estimate.categoryTotals[i]);
        }
    }
    addTotalRow(PDFTranslationContext::tr("Subtotal"), estimate.subtotal);
    addTotalRow(PDFTranslationContext::tr("Sales Tax on Material (%1 %)").arg(formatPercent(estimate.materialTaxPercent)), estimate.tax);
    addTotalRow(PDFTranslationContext::tr("Overhead & Profit (%1 %)").arg(formatPercent(estimate.markupPercent)), estimate.markup);
    addTotalRow(PDFTranslationContext::tr("Total"), estimate.total);

    return table;
}

std::vector<QStringList> PDFEstimator::createItemTotalsTable(const PDFEstimate& estimate)
{
    std::vector<QStringList> table;

    table.push_back(QStringList() << PDFTranslationContext::tr("Cost Item")
                                  << PDFTranslationContext::tr("Category")
                                  << PDFTranslationContext::tr("Quantity")
                                  << PDFTranslationContext::tr("Unit")
                                  << PDFTranslationContext::tr("Unit Cost")
                                  << PDFTranslationContext::tr("Total"));

    for (const PDFEstimateItemTotal& total : estimate.getItemTotals())
    {
        table.push_back(QStringList() << total.itemName
                                      << getCategoryName(total.category)
                                      << PDFMarkupsList::formatValue(total.quantity)
                                      << total.unit
                                      << PDFEstimatorHelper::formatUnitAmount(total.unitCost)
                                      << PDFEstimatorHelper::formatAmount(total.total));
    }

    return table;
}

QByteArray PDFEstimator::createXlsx(const PDFEstimate& estimate, const QString& title, bool compress)
{
    using Cell = PDFXlsxWorkbook::Cell;
    using Row = PDFXlsxWorkbook::Row;

    // Sheet of the estimate: title, header, lines, totals (formulas)
    std::vector<Row> rows;
    rows.push_back({ Cell::createText(title.isEmpty() ? PDFTranslationContext::tr("Estimate") : PDFTranslationContext::tr("Estimate - %1").arg(title), PDFXlsxWorkbook::StyleTitle) });
    rows.push_back({ });

    Row header;
    const std::vector<QStringList> headerTable = createTable(estimate);
    for (const QString& text : headerTable.front())
    {
        header.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
    }
    rows.push_back(header);

    const int firstLineRow = int(rows.size()) + 1;
    for (const PDFEstimateLine& line : estimate.lines)
    {
        const QString rowName = QString::number(rows.size() + 1);

        Row row;
        row.push_back(Cell::createText(line.takeoffLabel));
        row.push_back(Cell::createNumber(line.takeoffQuantity, PDFXlsxWorkbook::StyleNumber));
        row.push_back(Cell::createText(line.takeoffUnit));

        if (line.priced)
        {
            row.push_back(Cell::createText(line.note.isEmpty() ? line.itemName : QString("%1 (%2)").arg(line.itemName, line.note)));
            row.push_back(Cell::createText(getCategoryName(line.category)));
            row.push_back(Cell::createNumber(line.quantity, PDFXlsxWorkbook::StyleNumber));
            row.push_back(Cell::createText(line.unit));
            row.push_back(Cell::createNumber(line.unitCost, PDFXlsxWorkbook::StyleUnitPrice));
            row.push_back(Cell::createProduct(QString("F%1*H%1").arg(rowName), line.quantity, line.unitCost, line.total, PDFXlsxWorkbook::StyleCurrency));
        }
        else
        {
            row.push_back(Cell::createText(line.note));
        }

        if (estimate.hasSpaces())
        {
            row.resize(9);
            row.push_back(Cell::createText(PDFSpaces::getDisplayName(line.space)));
        }

        rows.push_back(row);
    }
    const int lastLineRow = qMax(firstLineRow, int(rows.size()));
    rows.push_back({ });

    auto createTotalRow = [](const QString& label, int labelStyle, Cell rate, Cell value)
    {
        Row row(6);
        row.push_back(Cell::createText(label, labelStyle));
        row.push_back(std::move(rate));
        row.push_back(std::move(value));
        return row;
    };

    auto getLinesRange = [firstLineRow, lastLineRow](const QString& column)
    {
        return QString("$%1$%2:$%1$%3").arg(column).arg(firstLineRow).arg(lastLineRow);
    };
    const QString categoryRange = getLinesRange(QStringLiteral("E"));
    const QString totalRange = getLinesRange(QStringLiteral("I"));
    const QString spaceRange = getLinesRange(QStringLiteral("J"));

    // SUMIF takes names, which differ only in the case of the letters (Lot 1, LOT 1), or the
    // same numbers (1, 01) as equal, such spaces are summed by a formula comparing them exactly
    auto isEqualInExcel = [](const QString& left, const QString& right)
    {
        bool isLeftNumber = false;
        bool isRightNumber = false;
        const double leftNumber = left.toDouble(&isLeftNumber);
        const double rightNumber = right.toDouble(&isRightNumber);
        return left.compare(right, Qt::CaseInsensitive) == 0 || (isLeftNumber && isRightNumber && leftNumber == rightNumber);
    };

    // Subtotals of the spaces (formulas over the column of the space)
    for (const auto& [space, subtotal] : estimate.spaceSubtotals)
    {
        const QString spaceName = PDFSpaces::getDisplayName(space);
        const auto equalCount = std::count_if(estimate.spaceSubtotals.cbegin(), estimate.spaceSubtotals.cend(), [&](const auto& item) { return isEqualInExcel(PDFSpaces::getDisplayName(item.first), spaceName); });
        const QString formula = equalCount > 1 ? QString("SUMPRODUCT(--EXACT(%1,%2),%3)").arg(spaceRange, PDFXlsxWorkbook::quoteFormulaText(spaceName), totalRange)
                                               : QString("SUMIF(%1,%2,%3)").arg(spaceRange, PDFXlsxWorkbook::getExactCriterion(spaceName), totalRange);
        rows.push_back(createTotalRow(PDFTranslationContext::tr("Space: %1").arg(spaceName), PDFXlsxWorkbook::StyleDefault, Cell(),
                                      Cell::createFormula(formula, subtotal, PDFXlsxWorkbook::StyleCurrency)));
    }
    if (estimate.hasSpaces())
    {
        rows.push_back({ });
    }

    int materialRow = 0;
    for (size_t i = 0; i < estimate.categoryTotals.size(); ++i)
    {
        const QString categoryName = getCategoryName(PDFCostCategory(i));
        if (PDFCostCategory(i) == PDFCostCategory::Material)
        {
            materialRow = int(rows.size()) + 1;
        }
        rows.push_back(createTotalRow(categoryName, PDFXlsxWorkbook::StyleDefault, Cell(),
                                      Cell::createFormula(QString("SUMIF(%1,%2,%3)").arg(categoryRange, PDFXlsxWorkbook::quoteFormulaText(categoryName), totalRange),
                                                          estimate.categoryTotals[i], PDFXlsxWorkbook::StyleCurrency)));
    }

    const int subtotalRow = int(rows.size()) + 1;
    rows.push_back(createTotalRow(PDFTranslationContext::tr("Subtotal"), PDFXlsxWorkbook::StyleBold, Cell(),
                                  Cell::createFormula(QString("SUM(%1)").arg(totalRange), estimate.subtotal, PDFXlsxWorkbook::StyleBoldCurrency)));

    const int taxRow = int(rows.size()) + 1;
    rows.push_back(createTotalRow(PDFTranslationContext::tr("Sales Tax on Material"), PDFXlsxWorkbook::StyleDefault,
                                  Cell::createNumber(estimate.materialTaxPercent / 100.0, PDFXlsxWorkbook::StylePercent),
                                  Cell::createFormula(QString("I%1*H%2").arg(materialRow).arg(taxRow), estimate.tax, PDFXlsxWorkbook::StyleCurrency)));

    const int markupRow = int(rows.size()) + 1;
    rows.push_back(createTotalRow(PDFTranslationContext::tr("Overhead & Profit"), PDFXlsxWorkbook::StyleDefault,
                                  Cell::createNumber(estimate.markupPercent / 100.0, PDFXlsxWorkbook::StylePercent),
                                  Cell::createFormula(QString("(I%1+I%2)*H%3").arg(subtotalRow).arg(taxRow).arg(markupRow), estimate.markup, PDFXlsxWorkbook::StyleCurrency)));

    rows.push_back(createTotalRow(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold, Cell(),
                                  Cell::createFormula(QString("I%1+I%2+I%3").arg(subtotalRow).arg(taxRow).arg(markupRow), estimate.total, PDFXlsxWorkbook::StyleBoldCurrency)));

    std::vector<int> columnWidths = { 18, 12, 12, 36, 13, 12, 22, 12, 14 };
    if (estimate.hasSpaces())
    {
        columnWidths.push_back(18);
    }

    PDFXlsxWorkbook workbook;
    workbook.addSheet(PDFTranslationContext::tr("Estimate"), std::move(rows), std::move(columnWidths));

    // Sheet of the material list
    std::vector<Row> itemRows;
    Row itemHeader;
    const std::vector<QStringList> itemHeaderTable = createItemTotalsTable(estimate);
    for (const QString& text : itemHeaderTable.front())
    {
        itemHeader.push_back(Cell::createText(text, PDFXlsxWorkbook::StyleBold));
    }
    itemRows.push_back(itemHeader);

    PDFReal itemsTotal = 0.0;
    for (const PDFEstimateItemTotal& total : estimate.getItemTotals())
    {
        const QString rowName = QString::number(itemRows.size() + 1);
        itemRows.push_back({ Cell::createText(total.itemName),
                             Cell::createText(getCategoryName(total.category)),
                             Cell::createNumber(total.quantity, PDFXlsxWorkbook::StyleNumber),
                             Cell::createText(total.unit),
                             Cell::createNumber(total.unitCost, PDFXlsxWorkbook::StyleUnitPrice),
                             Cell::createProduct(QString("C%1*E%1").arg(rowName), total.quantity, total.unitCost, total.total, PDFXlsxWorkbook::StyleCurrency) });
        itemsTotal += total.total;
    }
    const int lastItemRow = qMax(2, int(itemRows.size()));
    itemRows.push_back({ });
    Row itemTotalRow(4);
    itemTotalRow.push_back(Cell::createText(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold));
    itemTotalRow.push_back(Cell::createFormula(QString("SUM(F2:F%1)").arg(lastItemRow), itemsTotal, PDFXlsxWorkbook::StyleBoldCurrency));
    itemRows.push_back(itemTotalRow);

    workbook.addSheet(PDFTranslationContext::tr("Material List"), std::move(itemRows), { 36, 13, 12, 8, 14, 14 });

    // Sheet of the labor: hours and costs of the crews and the hours of the takeoff items
    if (estimate.laborHours > 0.0)
    {
        std::vector<Row> laborRows;
        laborRows.push_back({ Cell::createText(PDFTranslationContext::tr("Crew / Labor Item"), PDFXlsxWorkbook::StyleBold),
                              Cell::createText(PDFTranslationContext::tr("Hours"), PDFXlsxWorkbook::StyleBold),
                              Cell::createText(PDFTranslationContext::tr("Rate"), PDFXlsxWorkbook::StyleBold),
                              Cell::createText(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold) });

        PDFReal crewHours = 0.0;
        PDFReal crewTotal = 0.0;
        for (const PDFEstimate::CrewTotal& total : estimate.getCrewTotals())
        {
            const QString rowName = QString::number(laborRows.size() + 1);
            laborRows.push_back({ Cell::createText(total.name),
                                  Cell::createNumber(total.hours, PDFXlsxWorkbook::StyleNumber),
                                  Cell::createNumber(total.rate, PDFXlsxWorkbook::StyleUnitPrice),
                                  Cell::createProduct(QString("B%1*C%1").arg(rowName), total.hours, total.rate, total.total, PDFXlsxWorkbook::StyleCurrency) });
            crewHours += total.hours;
            crewTotal += total.total;
        }
        const int lastCrewRow = qMax(2, int(laborRows.size()));
        laborRows.push_back({ Cell::createText(PDFTranslationContext::tr("Total"), PDFXlsxWorkbook::StyleBold),
                              Cell::createFormula(QString("SUM(B2:B%1)").arg(lastCrewRow), crewHours, PDFXlsxWorkbook::StyleNumber),
                              Cell(),
                              Cell::createFormula(QString("SUM(D2:D%1)").arg(lastCrewRow), crewTotal, PDFXlsxWorkbook::StyleBoldCurrency) });

        // Hours of the takeoff items
        const std::vector<QStringList> laborTable = createLaborTable(estimate);
        auto it = std::find_if(laborTable.cbegin(), laborTable.cend(), [](const QStringList& row) { return row.isEmpty(); });
        if (it != laborTable.cend())
        {
            laborRows.push_back({ });
            for (++it; it != laborTable.cend(); ++it)
            {
                const bool isHeader = laborRows.back().empty();
                PDFReal hours = 0.0;
                Row row;
                row.push_back(Cell::createText(it->value(0), isHeader ? PDFXlsxWorkbook::StyleBold : PDFXlsxWorkbook::StyleDefault));
                if (isHeader)
                {
                    row.push_back(Cell::createText(it->value(1), PDFXlsxWorkbook::StyleBold));
                    row.push_back(Cell());
                    row.push_back(Cell::createText(it->value(3), PDFXlsxWorkbook::StyleBold));
                }
                else
                {
                    hours = it->value(1).toDouble();
                    row.push_back(Cell::createNumber(hours, PDFXlsxWorkbook::StyleNumber));
                    row.push_back(Cell());
                    row.push_back(Cell::createNumber(it->value(3).toDouble(), PDFXlsxWorkbook::StyleCurrency));
                }
                laborRows.push_back(row);
            }
        }

        workbook.addSheet(PDFTranslationContext::tr("Labor"), std::move(laborRows), { 36, 12, 14, 14 });
    }

    return workbook.create(compress);
}

bool PDFEstimator::writeFile(const QString& fileName, const PDFEstimate& estimate, const QString& title, QString* errorMessage)
{
    if (!estimate.unreadFiles.isEmpty())
    {
        if (errorMessage)
        {
            *errorMessage = getUnreadFilesError(estimate.unreadFiles);
        }
        return false;
    }

    QByteArray data;
    if (fileName.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive))
    {
        data = createXlsx(estimate, title);
    }
    else
    {
        // Spreadsheets in the locales with the decimal comma expect a semicolon
        const QChar separator = (QLocale().decimalPoint() == QStringLiteral(",")) ? QChar(';') : QChar(',');

        std::vector<QStringList> table = createTable(estimate);
        table.push_back(QStringList());
        table.push_back(QStringList() << PDFTranslationContext::tr("Material List"));
        for (QStringList& row : createItemTotalsTable(estimate))
        {
            table.push_back(std::move(row));
        }

        // UTF-8 with the byte order mark, so Excel reads the characters correctly
        data = QByteArray("\xEF\xBB\xBF") + PDFMarkupsList::createCsv(table, separator).toUtf8();
    }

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

}   // namespace pdf
