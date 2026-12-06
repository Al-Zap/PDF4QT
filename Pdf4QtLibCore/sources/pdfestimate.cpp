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
#include "pdfdocxexporter.h"
#include "pdfspaces.h"

#include <QDir>
#include <QFile>
#include <QUuid>
#include <QLocale>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QXmlStreamWriter>

#include <algorithm>
#include <map>

namespace pdf
{

/// Helper functions of the estimate
class PDFEstimatorHelper
{
public:
    PDFEstimatorHelper() = delete;

    /// Cell of a sheet of the XLSX workbook
    struct Cell
    {
        enum class Type
        {
            Empty,
            Text,
            Number,
            Formula
        };

        Type type = Type::Empty;
        QString text;           ///< Text, or the formula
        PDFReal value = 0.0;    ///< Number, or the cached value of the formula
        int style = 0;

        static Cell createText(QString text, int style = 0) { return Cell{ Type::Text, std::move(text), 0.0, style }; }
        static Cell createNumber(PDFReal value, int style) { return Cell{ Type::Number, QString(), value, style }; }
        static Cell createFormula(QString formula, PDFReal value, int style) { return Cell{ Type::Formula, std::move(formula), value, style }; }
    };

    using Row = std::vector<Cell>;

    /// Styles of the cells (indices of cellXfs of the styles part)
    enum Style
    {
        StyleDefault = 0,
        StyleBold = 1,
        StyleNumber = 2,
        StyleCurrency = 3,
        StyleBoldCurrency = 4,
        StylePercent = 5,
        StyleTitle = 6
    };

    /// Returns the unit normalized for the comparison (lower case, trimmed)
    static QString normalizeUnit(const QString& unit);

    /// Returns meters per one unit of the length, or 0, if the unit is not known
    static PDFReal getMetersPerUnit(const QString& unit);

    /// Returns the length unit of an area unit (sq ft -> ft, m² -> m)
    static QString getLengthUnitOfArea(const QString& unit);

    /// Returns the name of the column of the spreadsheet (0 = A, 26 = AA)
    static QString getColumnName(int column);

    /// Formats a number for the files (decimal point, no thousands separators)
    static QString formatNumber(PDFReal value);

    /// Formats an amount of money for the tables (two decimals)
    static QString formatAmount(PDFReal value);

    /// Returns the locale used for the amounts of money
    static QLocale getCurrencyLocale();

    /// Creates the XML of a worksheet
    static QByteArray createSheet(const std::vector<Row>& rows, const std::vector<int>& columnWidths);

    /// Creates the XML of the styles part
    static QByteArray createStyles();

    /// Returns the text of a formula string literal ("Material" with doubled quotes)
    static QString quoteFormulaText(const QString& text);
};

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

QString PDFEstimatorHelper::getColumnName(int column)
{
    QString name;
    int value = column + 1;
    while (value > 0)
    {
        const int remainder = (value - 1) % 26;
        name.prepend(QChar('A' + remainder));
        value = (value - 1) / 26;
    }
    return name;
}

QString PDFEstimatorHelper::formatNumber(PDFReal value)
{
    return QString::number(value, 'g', 15);
}

QString PDFEstimatorHelper::formatAmount(PDFReal value)
{
    return QString::number(value, 'f', 2);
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

QString PDFEstimatorHelper::quoteFormulaText(const QString& text)
{
    QString escapedText = text;
    escapedText.replace(QChar('"'), QStringLiteral("\"\""));
    return QString("\"%1\"").arg(escapedText);
}

QByteArray PDFEstimatorHelper::createSheet(const std::vector<Row>& rows, const std::vector<int>& columnWidths)
{
    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("worksheet"));
    writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/spreadsheetml/2006/main"));

    if (!columnWidths.empty())
    {
        writer.writeStartElement(QStringLiteral("cols"));
        for (size_t i = 0; i < columnWidths.size(); ++i)
        {
            writer.writeStartElement(QStringLiteral("col"));
            writer.writeAttribute(QStringLiteral("min"), QString::number(i + 1));
            writer.writeAttribute(QStringLiteral("max"), QString::number(i + 1));
            writer.writeAttribute(QStringLiteral("width"), QString::number(columnWidths[i]));
            writer.writeAttribute(QStringLiteral("customWidth"), QStringLiteral("1"));
            writer.writeEndElement();
        }
        writer.writeEndElement();
    }

    writer.writeStartElement(QStringLiteral("sheetData"));
    for (size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex)
    {
        const QString rowName = QString::number(rowIndex + 1);
        writer.writeStartElement(QStringLiteral("row"));
        writer.writeAttribute(QStringLiteral("r"), rowName);

        const Row& row = rows[rowIndex];
        for (size_t columnIndex = 0; columnIndex < row.size(); ++columnIndex)
        {
            const Cell& cell = row[columnIndex];
            if (cell.type == Cell::Type::Empty)
            {
                continue;
            }

            writer.writeStartElement(QStringLiteral("c"));
            writer.writeAttribute(QStringLiteral("r"), getColumnName(int(columnIndex)) + rowName);
            if (cell.style != StyleDefault)
            {
                writer.writeAttribute(QStringLiteral("s"), QString::number(cell.style));
            }

            switch (cell.type)
            {
                case Cell::Type::Text:
                    // Inline strings are always texts, a text starting with '=' is never a formula
                    writer.writeAttribute(QStringLiteral("t"), QStringLiteral("inlineStr"));
                    writer.writeStartElement(QStringLiteral("is"));
                    writer.writeStartElement(QStringLiteral("t"));
                    if (cell.text != cell.text.trimmed())
                    {
                        writer.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
                    }
                    writer.writeCharacters(cell.text);
                    writer.writeEndElement();
                    writer.writeEndElement();
                    break;

                case Cell::Type::Number:
                    writer.writeTextElement(QStringLiteral("v"), formatNumber(cell.value));
                    break;

                case Cell::Type::Formula:
                    writer.writeTextElement(QStringLiteral("f"), cell.text);
                    writer.writeTextElement(QStringLiteral("v"), formatNumber(cell.value));
                    break;

                default:
                    break;
            }

            writer.writeEndElement();
        }

        writer.writeEndElement();
    }
    writer.writeEndElement();

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QByteArray PDFEstimatorHelper::createStyles()
{
    QString currencySymbol = getCurrencyLocale().currencySymbol();
    if (currencySymbol.isEmpty())
    {
        currencySymbol = QStringLiteral("$");
    }
    currencySymbol.replace(QChar('"'), QString());
    const QString currencyFormat = QString("\"%1\"#,##0.00").arg(currencySymbol);

    QByteArray data;
    QXmlStreamWriter writer(&data);
    writer.writeStartDocument(QStringLiteral("1.0"), true);
    writer.writeStartElement(QStringLiteral("styleSheet"));
    writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/spreadsheetml/2006/main"));

    writer.writeStartElement(QStringLiteral("numFmts"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("3"));
    auto writeNumberFormat = [&writer](int id, const QString& code)
    {
        writer.writeStartElement(QStringLiteral("numFmt"));
        writer.writeAttribute(QStringLiteral("numFmtId"), QString::number(id));
        writer.writeAttribute(QStringLiteral("formatCode"), code);
        writer.writeEndElement();
    };
    writeNumberFormat(164, QStringLiteral("#,##0.00"));
    writeNumberFormat(165, currencyFormat);
    writeNumberFormat(166, QStringLiteral("0.00%"));
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("fonts"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("3"));
    auto writeFont = [&writer](bool bold, int size)
    {
        writer.writeStartElement(QStringLiteral("font"));
        if (bold)
        {
            writer.writeEmptyElement(QStringLiteral("b"));
        }
        writer.writeEmptyElement(QStringLiteral("sz"));
        writer.writeAttribute(QStringLiteral("val"), QString::number(size));
        writer.writeEmptyElement(QStringLiteral("name"));
        writer.writeAttribute(QStringLiteral("val"), QStringLiteral("Calibri"));
        writer.writeEndElement();
    };
    writeFont(false, 11);
    writeFont(true, 11);
    writeFont(true, 14);
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("fills"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("2"));
    for (const QString& pattern : { QStringLiteral("none"), QStringLiteral("gray125") })
    {
        writer.writeStartElement(QStringLiteral("fill"));
        writer.writeEmptyElement(QStringLiteral("patternFill"));
        writer.writeAttribute(QStringLiteral("patternType"), pattern);
        writer.writeEndElement();
    }
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("borders"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    writer.writeStartElement(QStringLiteral("border"));
    for (const QString& side : { QStringLiteral("left"), QStringLiteral("right"), QStringLiteral("top"), QStringLiteral("bottom"), QStringLiteral("diagonal") })
    {
        writer.writeEmptyElement(side);
    }
    writer.writeEndElement();
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("cellStyleXfs"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    writer.writeEmptyElement(QStringLiteral("xf"));
    writer.writeAttribute(QStringLiteral("numFmtId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("fontId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("fillId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("borderId"), QStringLiteral("0"));
    writer.writeEndElement();

    // Order of the formats is the order of the enumeration Style
    const std::array<std::pair<int, int>, 7> formats = {
        std::make_pair(0, 0),       // StyleDefault
        std::make_pair(0, 1),       // StyleBold
        std::make_pair(164, 0),     // StyleNumber
        std::make_pair(165, 0),     // StyleCurrency
        std::make_pair(165, 1),     // StyleBoldCurrency
        std::make_pair(166, 0),     // StylePercent
        std::make_pair(0, 2)        // StyleTitle
    };

    writer.writeStartElement(QStringLiteral("cellXfs"));
    writer.writeAttribute(QStringLiteral("count"), QString::number(formats.size()));
    for (const auto& [numberFormat, font] : formats)
    {
        writer.writeEmptyElement(QStringLiteral("xf"));
        writer.writeAttribute(QStringLiteral("numFmtId"), QString::number(numberFormat));
        writer.writeAttribute(QStringLiteral("fontId"), QString::number(font));
        writer.writeAttribute(QStringLiteral("fillId"), QStringLiteral("0"));
        writer.writeAttribute(QStringLiteral("borderId"), QStringLiteral("0"));
        writer.writeAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
        if (numberFormat != 0)
        {
            writer.writeAttribute(QStringLiteral("applyNumberFormat"), QStringLiteral("1"));
        }
        if (font != 0)
        {
            writer.writeAttribute(QStringLiteral("applyFont"), QStringLiteral("1"));
        }
    }
    writer.writeEndElement();

    writer.writeStartElement(QStringLiteral("cellStyles"));
    writer.writeAttribute(QStringLiteral("count"), QStringLiteral("1"));
    writer.writeEmptyElement(QStringLiteral("cellStyle"));
    writer.writeAttribute(QStringLiteral("name"), QStringLiteral("Normal"));
    writer.writeAttribute(QStringLiteral("xfId"), QStringLiteral("0"));
    writer.writeAttribute(QStringLiteral("builtinId"), QStringLiteral("0"));
    writer.writeEndElement();

    writer.writeEndElement();
    writer.writeEndDocument();
    return data;
}

QJsonObject PDFCostItem::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["category"] = PDFEstimator::getCategoryKey(category);
    object["unit"] = unit;
    object["unitCost"] = unitCost;
    return object;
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
    return item;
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
        componentsArray.append(componentObject);
    }
    object["components"] = componentsArray;
    return object;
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

    assembly.unit = object["unit"].toString();

    for (const QJsonValue& value : object["components"].toArray())
    {
        const QJsonObject componentObject = value.toObject();
        PDFAssemblyComponent component;
        component.itemId = componentObject["item"].toString();
        component.quantity = componentObject["quantity"].toDouble(1.0);
        if (!component.itemId.isEmpty() && std::isfinite(component.quantity))
        {
            assembly.components.push_back(component);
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
        if (assembly.name.trimmed().compare(trimmedLabel, Qt::CaseInsensitive) == 0)
        {
            result.push_back(&assembly);
        }
    }

    return result;
}

PDFReal PDFEstimateLibrary::getUnitPrice(const PDFAssembly& assembly) const
{
    PDFReal price = 0.0;
    for (const PDFAssemblyComponent& component : assembly.components)
    {
        if (const PDFCostItem* item = findItem(component.itemId))
        {
            price += component.quantity * item->unitCost;
        }
    }
    return price;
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

    if (ok)
    {
        *ok = true;
    }
    return library;
}

QString PDFEstimateLibrary::getDefaultFileName()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("estimate-library.json"));
}

PDFEstimateLibrary PDFEstimateLibrary::load(const QString& fileName)
{
    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (!file.open(QFile::ReadOnly))
    {
        return PDFEstimateLibrary();
    }

    return fromJson(file.readAll());
}

bool PDFEstimateLibrary::save(const PDFEstimateLibrary& library, const QString& fileName)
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

PDFEstimateLibrary PDFEstimateLibrary::createExample()
{
    PDFEstimateLibrary library;

    auto addItem = [&library](const QString& name, PDFCostCategory category, const QString& unit, PDFReal unitCost)
    {
        PDFCostItem item;
        item.id = createId();
        item.name = name;
        item.category = category;
        item.unit = unit;
        item.unitCost = unitCost;
        library.items.push_back(item);
        return item.id;
    };

    const QString areaLight = addItem(PDFTranslationContext::tr("LED area light, 150 W"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 650.0);
    const QString pole = addItem(PDFTranslationContext::tr("Square steel pole, 20 ft"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 900.0);
    const QString base = addItem(PDFTranslationContext::tr("Concrete pole base, 24 in x 8 ft"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 450.0);
    const QString wallPack = addItem(PDFTranslationContext::tr("LED wall pack, 40 W"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 220.0);
    const QString pullBox = addItem(PDFTranslationContext::tr("Pull box"), PDFCostCategory::Material, PDFTranslationContext::tr("ea"), 85.0);
    const QString conduit = addItem(PDFTranslationContext::tr("PVC conduit, 1 in, Sch 40"), PDFCostCategory::Material, PDFTranslationContext::tr("ft"), 1.2);
    const QString wire = addItem(PDFTranslationContext::tr("THHN wire, #10"), PDFCostCategory::Material, PDFTranslationContext::tr("ft"), 0.35);
    const QString electrician = addItem(PDFTranslationContext::tr("Electrician"), PDFCostCategory::Labor, PDFTranslationContext::tr("hr"), 95.0);
    const QString laborer = addItem(PDFTranslationContext::tr("Laborer"), PDFCostCategory::Labor, PDFTranslationContext::tr("hr"), 55.0);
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

    addAssembly(QStringLiteral("SL1"), PDFAssemblyBasis::Count, QString(), { { areaLight, 1.0 }, { pole, 1.0 }, { base, 1.0 }, { electrician, 3.0 }, { laborer, 2.0 }, { auger, 1.0 } });
    addAssembly(QStringLiteral("WP1"), PDFAssemblyBasis::Count, QString(), { { wallPack, 1.0 }, { electrician, 1.5 } });
    addAssembly(PDFTranslationContext::tr("Pull Box"), PDFAssemblyBasis::Count, QString(), { { pullBox, 1.0 }, { electrician, 1.0 } });
    // Three conductors and 10 % for the waste and the connections
    addAssembly(PDFTranslationContext::tr("Trench"), PDFAssemblyBasis::Length, QStringLiteral("ft"), { { trenching, 1.0 }, { conduit, 1.0 }, { wire, 3.3 }, { electrician, 0.02 } });

    return library;
}

std::vector<PDFEstimateItemTotal> PDFEstimate::getItemTotals() const
{
    std::vector<PDFEstimateItemTotal> totals;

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
    }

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

PDFEstimate PDFEstimator::calculate(const PDFEstimateLibrary& library, const PDFMarkupsSummaryItems& takeoff)
{
    PDFEstimate estimate;
    estimate.materialTaxPercent = library.materialTaxPercent;
    estimate.markupPercent = library.markupPercent;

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

    for (const PDFMarkupsSummaryItem& row : takeoff)
    {
        const std::vector<const PDFAssembly*> assemblies = library.findAssembliesByName(row.label);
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

                    if (!convertLength(row.length, row.lengthUnit, assembly->unit, quantity))
                    {
                        addUnpricedLine(row, assembly, row.length, row.lengthUnit, PDFTranslationContext::tr("Can't convert %1 to %2").arg(row.lengthUnit, assembly->unit));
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

                    if (!convertArea(row.area, row.areaUnit, assembly->unit, quantity))
                    {
                        addUnpricedLine(row, assembly, row.area, row.areaUnit, PDFTranslationContext::tr("Can't convert %1 to %2").arg(row.areaUnit, assembly->unit));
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

            for (const PDFAssemblyComponent& component : assembly->components)
            {
                const PDFCostItem* item = library.findItem(component.itemId);
                if (!item)
                {
                    addUnpricedLine(row, assembly, quantity, unit, PDFTranslationContext::tr("Missing cost item"));
                    continue;
                }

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
                line.quantity = quantity * component.quantity;
                line.unit = item->unit;
                line.unitCost = item->unitCost;
                line.total = line.quantity * line.unitCost;
                line.priced = true;
                estimate.categoryTotals[size_t(line.category)] += line.total;
                estimate.lines.push_back(std::move(line));
            }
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
    return calculate(library, PDFMarkupsList::summarize(markups, bySpace));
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

    const PDFReal fromFactor = PDFEstimatorHelper::getMetersPerUnit(PDFEstimatorHelper::getLengthUnitOfArea(from));
    const PDFReal toFactor = PDFEstimatorHelper::getMetersPerUnit(PDFEstimatorHelper::getLengthUnitOfArea(to));
    if (fromFactor <= 0.0 || toFactor <= 0.0)
    {
        return false;
    }

    const PDFReal ratio = fromFactor / toFactor;
    result = value * ratio * ratio;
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
            row << line.itemName
                << getCategoryName(line.category)
                << PDFMarkupsList::formatValue(line.quantity)
                << line.unit
                << PDFEstimatorHelper::formatAmount(line.unitCost)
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
    for (size_t i = 0; i < estimate.categoryTotals.size(); ++i)
    {
        if (!qFuzzyIsNull(estimate.categoryTotals[i]))
        {
            addTotalRow(getCategoryName(PDFCostCategory(i)), estimate.categoryTotals[i]);
        }
    }
    addTotalRow(PDFTranslationContext::tr("Subtotal"), estimate.subtotal);
    addTotalRow(PDFTranslationContext::tr("Sales Tax on Material (%1 %)").arg(PDFMarkupsList::formatValue(estimate.materialTaxPercent)), estimate.tax);
    addTotalRow(PDFTranslationContext::tr("Overhead & Profit (%1 %)").arg(PDFMarkupsList::formatValue(estimate.markupPercent)), estimate.markup);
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
                                      << PDFEstimatorHelper::formatAmount(total.unitCost)
                                      << PDFEstimatorHelper::formatAmount(total.total));
    }

    return table;
}

QByteArray PDFEstimator::createXlsx(const PDFEstimate& estimate, const QString& title, bool compress)
{
    using Cell = PDFEstimatorHelper::Cell;
    using Row = PDFEstimatorHelper::Row;

    // Sheet of the estimate: title, header, lines, totals (formulas)
    std::vector<Row> rows;
    rows.push_back({ Cell::createText(title.isEmpty() ? PDFTranslationContext::tr("Estimate") : PDFTranslationContext::tr("Estimate - %1").arg(title), PDFEstimatorHelper::StyleTitle) });
    rows.push_back({ });

    Row header;
    const std::vector<QStringList> headerTable = createTable(estimate);
    for (const QString& text : headerTable.front())
    {
        header.push_back(Cell::createText(text, PDFEstimatorHelper::StyleBold));
    }
    rows.push_back(header);

    const int firstLineRow = int(rows.size()) + 1;
    for (const PDFEstimateLine& line : estimate.lines)
    {
        const QString rowName = QString::number(rows.size() + 1);

        Row row;
        row.push_back(Cell::createText(line.takeoffLabel));
        row.push_back(Cell::createNumber(line.takeoffQuantity, PDFEstimatorHelper::StyleNumber));
        row.push_back(Cell::createText(line.takeoffUnit));

        if (line.priced)
        {
            row.push_back(Cell::createText(line.itemName));
            row.push_back(Cell::createText(getCategoryName(line.category)));
            row.push_back(Cell::createNumber(line.quantity, PDFEstimatorHelper::StyleNumber));
            row.push_back(Cell::createText(line.unit));
            row.push_back(Cell::createNumber(line.unitCost, PDFEstimatorHelper::StyleCurrency));
            row.push_back(Cell::createFormula(QString("F%1*H%1").arg(rowName), line.total, PDFEstimatorHelper::StyleCurrency));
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

    // Subtotals of the spaces (formulas over the column of the space)
    for (const auto& [space, subtotal] : estimate.spaceSubtotals)
    {
        const QString spaceName = PDFSpaces::getDisplayName(space);
        rows.push_back(createTotalRow(PDFTranslationContext::tr("Space: %1").arg(spaceName), PDFEstimatorHelper::StyleDefault, Cell(),
                                      Cell::createFormula(QString("SUMIF(%1,%2,%3)").arg(spaceRange, PDFEstimatorHelper::quoteFormulaText(spaceName), totalRange),
                                                          subtotal, PDFEstimatorHelper::StyleCurrency)));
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
        rows.push_back(createTotalRow(categoryName, PDFEstimatorHelper::StyleDefault, Cell(),
                                      Cell::createFormula(QString("SUMIF(%1,%2,%3)").arg(categoryRange, PDFEstimatorHelper::quoteFormulaText(categoryName), totalRange),
                                                          estimate.categoryTotals[i], PDFEstimatorHelper::StyleCurrency)));
    }

    const int subtotalRow = int(rows.size()) + 1;
    rows.push_back(createTotalRow(PDFTranslationContext::tr("Subtotal"), PDFEstimatorHelper::StyleBold, Cell(),
                                  Cell::createFormula(QString("SUM(%1)").arg(totalRange), estimate.subtotal, PDFEstimatorHelper::StyleBoldCurrency)));

    const int taxRow = int(rows.size()) + 1;
    rows.push_back(createTotalRow(PDFTranslationContext::tr("Sales Tax on Material"), PDFEstimatorHelper::StyleDefault,
                                  Cell::createNumber(estimate.materialTaxPercent / 100.0, PDFEstimatorHelper::StylePercent),
                                  Cell::createFormula(QString("I%1*H%2").arg(materialRow).arg(taxRow), estimate.tax, PDFEstimatorHelper::StyleCurrency)));

    const int markupRow = int(rows.size()) + 1;
    rows.push_back(createTotalRow(PDFTranslationContext::tr("Overhead & Profit"), PDFEstimatorHelper::StyleDefault,
                                  Cell::createNumber(estimate.markupPercent / 100.0, PDFEstimatorHelper::StylePercent),
                                  Cell::createFormula(QString("(I%1+I%2)*H%3").arg(subtotalRow).arg(taxRow).arg(markupRow), estimate.markup, PDFEstimatorHelper::StyleCurrency)));

    rows.push_back(createTotalRow(PDFTranslationContext::tr("Total"), PDFEstimatorHelper::StyleBold, Cell(),
                                  Cell::createFormula(QString("I%1+I%2+I%3").arg(subtotalRow).arg(taxRow).arg(markupRow), estimate.total, PDFEstimatorHelper::StyleBoldCurrency)));

    std::vector<int> columnWidths = { 18, 12, 12, 36, 13, 12, 8, 22, 14 };
    if (estimate.hasSpaces())
    {
        columnWidths.push_back(18);
    }
    const QByteArray estimateSheet = PDFEstimatorHelper::createSheet(rows, columnWidths);

    // Sheet of the material list
    std::vector<Row> itemRows;
    Row itemHeader;
    const std::vector<QStringList> itemHeaderTable = createItemTotalsTable(estimate);
    for (const QString& text : itemHeaderTable.front())
    {
        itemHeader.push_back(Cell::createText(text, PDFEstimatorHelper::StyleBold));
    }
    itemRows.push_back(itemHeader);

    PDFReal itemsTotal = 0.0;
    for (const PDFEstimateItemTotal& total : estimate.getItemTotals())
    {
        const QString rowName = QString::number(itemRows.size() + 1);
        itemRows.push_back({ Cell::createText(total.itemName),
                             Cell::createText(getCategoryName(total.category)),
                             Cell::createNumber(total.quantity, PDFEstimatorHelper::StyleNumber),
                             Cell::createText(total.unit),
                             Cell::createNumber(total.unitCost, PDFEstimatorHelper::StyleCurrency),
                             Cell::createFormula(QString("C%1*E%1").arg(rowName), total.total, PDFEstimatorHelper::StyleCurrency) });
        itemsTotal += total.total;
    }
    const int lastItemRow = qMax(2, int(itemRows.size()));
    itemRows.push_back({ });
    Row itemTotalRow(4);
    itemTotalRow.push_back(Cell::createText(PDFTranslationContext::tr("Total"), PDFEstimatorHelper::StyleBold));
    itemTotalRow.push_back(Cell::createFormula(QString("SUM(F2:F%1)").arg(lastItemRow), itemsTotal, PDFEstimatorHelper::StyleBoldCurrency));
    itemRows.push_back(itemTotalRow);

    const QByteArray itemsSheet = PDFEstimatorHelper::createSheet(itemRows, { 36, 13, 12, 8, 14, 14 });

    // Sheet names can't contain some characters and are at most 31 characters long
    auto sanitizeSheetName = [](QString name)
    {
        for (QChar character : QStringLiteral("[]:*?/\\"))
        {
            name.remove(character);
        }
        return name.left(31);
    };

    QByteArray workbook;
    {
        QXmlStreamWriter writer(&workbook);
        writer.writeStartDocument(QStringLiteral("1.0"), true);
        writer.writeStartElement(QStringLiteral("workbook"));
        writer.writeDefaultNamespace(QStringLiteral("http://schemas.openxmlformats.org/spreadsheetml/2006/main"));
        writer.writeNamespace(QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships"), QStringLiteral("r"));
        writer.writeStartElement(QStringLiteral("sheets"));
        const QStringList sheetNames = { sanitizeSheetName(PDFTranslationContext::tr("Estimate")), sanitizeSheetName(PDFTranslationContext::tr("Material List")) };
        for (int i = 0; i < sheetNames.size(); ++i)
        {
            writer.writeEmptyElement(QStringLiteral("sheet"));
            writer.writeAttribute(QStringLiteral("name"), sheetNames[i]);
            writer.writeAttribute(QStringLiteral("sheetId"), QString::number(i + 1));
            writer.writeAttribute(QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships"), QStringLiteral("id"), QString("rId%1").arg(i + 1));
        }
        writer.writeEndElement();
        // Formulas are calculated again by the spreadsheet, the stored values are only a cache
        writer.writeEmptyElement(QStringLiteral("calcPr"));
        writer.writeAttribute(QStringLiteral("fullCalcOnLoad"), QStringLiteral("1"));
        writer.writeEndElement();
        writer.writeEndDocument();
    }

    const QByteArray contentTypes =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet2.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
        "</Types>";

    const QByteArray packageRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
        "</Relationships>";

    const QByteArray workbookRelationships =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet2.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "</Relationships>";

    std::vector<std::pair<QString, QByteArray>> files;
    files.emplace_back(QStringLiteral("[Content_Types].xml"), contentTypes);
    files.emplace_back(QStringLiteral("_rels/.rels"), packageRelationships);
    files.emplace_back(QStringLiteral("xl/workbook.xml"), workbook);
    files.emplace_back(QStringLiteral("xl/_rels/workbook.xml.rels"), workbookRelationships);
    files.emplace_back(QStringLiteral("xl/styles.xml"), PDFEstimatorHelper::createStyles());
    files.emplace_back(QStringLiteral("xl/worksheets/sheet1.xml"), estimateSheet);
    files.emplace_back(QStringLiteral("xl/worksheets/sheet2.xml"), itemsSheet);
    return PDFDocxExporter::createZipArchive(files, compress);
}

bool PDFEstimator::writeFile(const QString& fileName, const PDFEstimate& estimate, const QString& title, QString* errorMessage)
{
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
