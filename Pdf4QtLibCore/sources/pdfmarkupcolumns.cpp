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


#include "pdfmarkupcolumns.h"
#include "pdfutils.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfestimate.h"
#include "pdfbluebeam.h"

#include <QDir>
#include <QDate>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <optional>
#include <set>

namespace pdf
{

/// Helper functions of the custom columns
class PDFMarkupColumnSetHelper
{
public:
    PDFMarkupColumnSetHelper() = delete;

    static QString getTypeKey(PDFMarkupColumnType type);
    static PDFMarkupColumnType getTypeFromKey(const QString& key);
    static QString getTotalKey(PDFMarkupColumnTotal total);
    static PDFMarkupColumnTotal getTotalFromKey(const QString& key);
    static QString getKindKey(PDFMarkupKind kind);
    static std::optional<PDFMarkupKind> getKindFromKey(const QString& key);

    /// Converts a flat JSON object (texts, numbers, booleans, arrays of texts) to a PDF dictionary and back
    static PDFObject jsonToPdf(const QJsonObject& object);
    static QJsonObject pdfToJson(const PDFObjectStorage* storage, const PDFDictionary* dictionary);

    static int findColumn(const PDFMarkupColumns& columns, const QString& name);

    /// Reads the columns stored by this application (without the columns of Bluebeam)
    static PDFMarkupColumns readColumns(const PDFObjectStorage* storage);

    /// Replaces all values of the markup (no values remove the entry)
    static void setValues(PDFDocumentBuilder* builder, PDFObjectReference annotation, const PDFMarkupColumnSet::Values& values);

    /// Converts a value of a Bluebeam custom column to the form of the column
    /// (checks Yes / empty, numbers without the currency, dates yyyy-MM-dd)
    static QString normalizeBluebeamValue(const PDFMarkupColumn& column, const QString& value);
    static QString normalizeName(const QString& name) { return name.simplified().toLower(); }
    static PDFMarkupColumn createColumn(const QString& name, PDFMarkupColumnType type, const QString& unit, int decimals,
                                        PDFMarkupColumnTotal total, const QString& defaultValue, std::vector<PDFMarkupKind> kinds,
                                        const QString& formula = QString());
};

QString PDFMarkupColumnSetHelper::normalizeBluebeamValue(const PDFMarkupColumn& column, const QString& value)
{
    QString text = value.trimmed();
    switch (column.type)
    {
        case PDFMarkupColumnType::Check:
        {
            const QString key = text.toLower();
            return (key.isEmpty() || key == "no" || key == "false" || key == "0" || key == "off") ? QString() : QStringLiteral("Yes");
        }

        case PDFMarkupColumnType::Number:
        {
            text.remove(QChar('$')).remove(QChar(',')).remove(QChar(0x20AC)).remove(QChar(0x00A3));
            text = text.trimmed();
            break;
        }

        case PDFMarkupColumnType::Date:
        {
            for (const char* format : { "yyyy-MM-dd", "M/d/yyyy", "M/d/yy", "d.M.yyyy" })
            {
                const QDate date = QDate::fromString(text.section(QChar(' '), 0, 0), QLatin1String(format));
                if (date.isValid())
                {
                    return date.toString(Qt::ISODate);
                }
            }
            break;
        }

        default:
            break;
    }

    QString normalized;
    if (PDFMarkupColumnSet::normalizeValue(column, text, normalized))
    {
        return normalized;
    }
    return text;
}

QString PDFMarkupColumnSetHelper::getTypeKey(PDFMarkupColumnType type)
{
    switch (type)
    {
        case PDFMarkupColumnType::Number: return QStringLiteral("number");
        case PDFMarkupColumnType::Choice: return QStringLiteral("choice");
        case PDFMarkupColumnType::Date: return QStringLiteral("date");
        case PDFMarkupColumnType::Check: return QStringLiteral("check");
        case PDFMarkupColumnType::Formula: return QStringLiteral("formula");
        default: return QStringLiteral("text");
    }
}

PDFMarkupColumnType PDFMarkupColumnSetHelper::getTypeFromKey(const QString& key)
{
    for (int i = 0; i < int(PDFMarkupColumnType::LastType); ++i)
    {
        if (getTypeKey(PDFMarkupColumnType(i)) == key)
        {
            return PDFMarkupColumnType(i);
        }
    }
    return PDFMarkupColumnType::Text;
}

QString PDFMarkupColumnSetHelper::getTotalKey(PDFMarkupColumnTotal total)
{
    switch (total)
    {
        case PDFMarkupColumnTotal::Sum: return QStringLiteral("sum");
        case PDFMarkupColumnTotal::Average: return QStringLiteral("average");
        default: return QStringLiteral("none");
    }
}

PDFMarkupColumnTotal PDFMarkupColumnSetHelper::getTotalFromKey(const QString& key)
{
    if (key == QLatin1String("sum"))
    {
        return PDFMarkupColumnTotal::Sum;
    }
    if (key == QLatin1String("average"))
    {
        return PDFMarkupColumnTotal::Average;
    }
    return PDFMarkupColumnTotal::None;
}

QString PDFMarkupColumnSetHelper::getKindKey(PDFMarkupKind kind)
{
    switch (kind)
    {
        case PDFMarkupKind::Note: return QStringLiteral("note");
        case PDFMarkupKind::TextBox: return QStringLiteral("textbox");
        case PDFMarkupKind::Callout: return QStringLiteral("callout");
        case PDFMarkupKind::Typewriter: return QStringLiteral("typewriter");
        case PDFMarkupKind::Line: return QStringLiteral("line");
        case PDFMarkupKind::Arrow: return QStringLiteral("arrow");
        case PDFMarkupKind::Rectangle: return QStringLiteral("rectangle");
        case PDFMarkupKind::Ellipse: return QStringLiteral("ellipse");
        case PDFMarkupKind::Polygon: return QStringLiteral("polygon");
        case PDFMarkupKind::Polyline: return QStringLiteral("polyline");
        case PDFMarkupKind::Cloud: return QStringLiteral("cloud");
        case PDFMarkupKind::Ink: return QStringLiteral("ink");
        case PDFMarkupKind::TextMarkup: return QStringLiteral("textmarkup");
        case PDFMarkupKind::Stamp: return QStringLiteral("stamp");
        case PDFMarkupKind::Count: return QStringLiteral("count");
        case PDFMarkupKind::Length: return QStringLiteral("length");
        case PDFMarkupKind::Area: return QStringLiteral("area");
        case PDFMarkupKind::Angle: return QStringLiteral("angle");
        case PDFMarkupKind::Other: return QStringLiteral("other");
    }
    return QString();
}

std::optional<PDFMarkupKind> PDFMarkupColumnSetHelper::getKindFromKey(const QString& key)
{
    for (int i = 0; i <= int(PDFMarkupKind::Other); ++i)
    {
        if (getKindKey(PDFMarkupKind(i)) == key)
        {
            return PDFMarkupKind(i);
        }
    }
    return std::nullopt;
}

PDFObject PDFMarkupColumnSetHelper::jsonToPdf(const QJsonObject& object)
{
    PDFDictionaryBuilder builder;
    for (auto it = object.begin(); it != object.end(); ++it)
    {
        PDFObjectFactory factory;
        const QJsonValue value = it.value();
        if (value.isString())
        {
            factory << value.toString();
        }
        else if (value.isBool())
        {
            factory << value.toBool();
        }
        else if (value.isDouble())
        {
            factory << PDFInteger(value.toInteger());
        }
        else if (value.isArray())
        {
            factory.beginArray();
            for (const QJsonValue& arrayValue : value.toArray())
            {
                factory << arrayValue.toString();
            }
            factory.endArray();
        }
        else
        {
            continue;
        }
        builder.setEntry(PDFInplaceOrMemoryString(it.key().toLatin1()), factory.takeObject());
    }
    return PDFObject::createDictionary(std::move(builder));
}

QJsonObject PDFMarkupColumnSetHelper::pdfToJson(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
{
    QJsonObject object;
    if (!dictionary)
    {
        return object;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    for (size_t i = 0, count = dictionary->getCount(); i < count; ++i)
    {
        const QString key = QString::fromLatin1(dictionary->getKey(i).getString());
        const PDFObject& value = storage->getObject(dictionary->getValue(i));
        switch (value.getType())
        {
            case PDFObject::Type::String:
                object[key] = loader.readTextString(value, QString());
                break;
            case PDFObject::Type::Int:
                object[key] = qint64(value.getInteger());
                break;
            case PDFObject::Type::Real:
                object[key] = qint64(std::lround(value.getReal()));
                break;
            case PDFObject::Type::Bool:
                object[key] = value.getBool();
                break;
            case PDFObject::Type::Array:
            {
                QJsonArray array;
                for (const QString& text : loader.readTextStringList(value))
                {
                    array.append(text);
                }
                object[key] = array;
                break;
            }
            default:
                break;
        }
    }
    return object;
}

int PDFMarkupColumnSetHelper::findColumn(const PDFMarkupColumns& columns, const QString& name)
{
    const QString normalizedName = normalizeName(name);
    for (size_t i = 0; i < columns.size(); ++i)
    {
        if (normalizeName(columns[i].name) == normalizedName)
        {
            return int(i);
        }
    }
    return -1;
}

PDFMarkupColumn PDFMarkupColumnSetHelper::createColumn(const QString& name, PDFMarkupColumnType type, const QString& unit, int decimals,
                                                       PDFMarkupColumnTotal total, const QString& defaultValue, std::vector<PDFMarkupKind> kinds,
                                                       const QString& formula)
{
    PDFMarkupColumn column;
    column.name = name;
    column.type = type;
    column.unit = unit;
    column.decimals = decimals;
    column.total = total;
    column.defaultValue = defaultValue;
    column.kinds = std::move(kinds);
    column.formula = formula;
    return column;
}

bool PDFMarkupColumn::isNumeric() const
{
    return type == PDFMarkupColumnType::Number || type == PDFMarkupColumnType::Check || type == PDFMarkupColumnType::Formula;
}

bool PDFMarkupColumn::appliesTo(const PDFMarkupsListItem& item) const
{
    if (!kinds.empty() && std::find(kinds.cbegin(), kinds.cend(), item.kind) == kinds.cend())
    {
        return false;
    }

    if (!labels.isEmpty())
    {
        const QString label = PDFMarkupColumnSetHelper::normalizeName(item.getLabel());
        return std::any_of(labels.cbegin(), labels.cend(), [&label](const QString& text) { return PDFMarkupColumnSetHelper::normalizeName(text) == label; });
    }

    return true;
}

QJsonObject PDFMarkupColumn::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["type"] = PDFMarkupColumnSetHelper::getTypeKey(type);
    if (!formula.isEmpty())
    {
        object["formula"] = formula;
    }
    if (!choices.isEmpty())
    {
        object["choices"] = QJsonArray::fromStringList(choices);
    }
    if (!unit.isEmpty())
    {
        object["unit"] = unit;
    }
    object["decimals"] = decimals;
    object["total"] = PDFMarkupColumnSetHelper::getTotalKey(total);
    if (!defaultValue.isEmpty())
    {
        object["default"] = defaultValue;
    }
    if (!kinds.empty())
    {
        QJsonArray array;
        for (PDFMarkupKind kind : kinds)
        {
            array.append(PDFMarkupColumnSetHelper::getKindKey(kind));
        }
        object["kinds"] = array;
    }
    if (!labels.isEmpty())
    {
        object["labels"] = QJsonArray::fromStringList(labels);
    }
    return object;
}

PDFMarkupColumn PDFMarkupColumn::fromJson(const QJsonObject& object)
{
    PDFMarkupColumn column;
    column.id = object["id"].toString().trimmed();
    column.name = object["name"].toString().trimmed();
    column.type = PDFMarkupColumnSetHelper::getTypeFromKey(object["type"].toString());
    column.formula = object["formula"].toString();
    for (const QJsonValue& value : object["choices"].toArray())
    {
        if (!value.toString().trimmed().isEmpty())
        {
            column.choices << value.toString().trimmed();
        }
    }
    column.unit = object["unit"].toString().trimmed();
    column.decimals = qBound(0, object["decimals"].toInt(2), 6);
    column.total = PDFMarkupColumnSetHelper::getTotalFromKey(object["total"].toString());
    column.defaultValue = object["default"].toString();
    for (const QJsonValue& value : object["kinds"].toArray())
    {
        if (std::optional<PDFMarkupKind> kind = PDFMarkupColumnSetHelper::getKindFromKey(value.toString()))
        {
            column.kinds.push_back(*kind);
        }
    }
    for (const QJsonValue& value : object["labels"].toArray())
    {
        if (!value.toString().trimmed().isEmpty())
        {
            column.labels << value.toString().trimmed();
        }
    }
    return column;
}

PDFMarkupColumns PDFMarkupColumnSetHelper::readColumns(const PDFObjectStorage* storage)
{
    PDFMarkupColumns columns;
    const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
    const PDFDictionary* catalogDictionary = trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
    if (!catalogDictionary)
    {
        return columns;
    }

    const PDFObject& columnsObject = storage->getObject(catalogDictionary->get(PDFMarkupColumnSet::COLUMNS_KEY));
    std::set<QString> ids;
    const PDFArray* array = columnsObject.isArray() ? columnsObject.getArray() : nullptr;
    for (size_t i = 0, count = array ? array->getCount() : 0; i < count; ++i)
    {
        PDFMarkupColumn column = PDFMarkupColumn::fromJson(pdfToJson(storage, storage->getDictionaryFromObject(array->getItem(i))));
        if (column.name.isEmpty())
        {
            continue;
        }
        if (column.id.isEmpty() || ids.count(column.id))
        {
            column.id = PDFMarkupColumnSet::createId(columns);
        }
        ids.insert(column.id);
        columns.push_back(std::move(column));
    }

    return columns;
}

PDFMarkupColumns PDFMarkupColumnSet::getColumns(const PDFDocument* document)
{
    if (!document)
    {
        return PDFMarkupColumns();
    }

    PDFMarkupColumns columns = PDFMarkupColumnSetHelper::readColumns(&document->getStorage());
    PDFBluebeam::addMarkupColumns(document, columns);
    return columns;
}

void PDFMarkupColumnSet::setColumns(PDFDocumentBuilder* builder, const PDFMarkupColumns& columns)
{
    const PDFObjectReference catalogReference = builder->getCatalogReference();
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* catalogDictionary = storage->getDictionaryFromObject(storage->getObject(catalogReference));
    if (!catalogDictionary)
    {
        return;
    }

    PDFDictionaryBuilder catalogBuilder(*catalogDictionary);
    if (columns.empty())
    {
        catalogBuilder.removeEntry(COLUMNS_KEY);
    }
    else
    {
        PDFArrayBuilder arrayBuilder;
        for (const PDFMarkupColumn& column : columns)
        {
            arrayBuilder.appendItem(PDFMarkupColumnSetHelper::jsonToPdf(column.toJson()));
        }
        catalogBuilder.setEntry(PDFInplaceOrMemoryString(COLUMNS_KEY), PDFObject::createArray(std::move(arrayBuilder)));
    }

    builder->setObject(catalogReference, PDFObject::createDictionary(std::move(catalogBuilder)));
}

PDFMarkupColumnSet::Values PDFMarkupColumnSet::getValues(const PDFObjectStorage* storage, PDFObjectReference annotation)
{
    Values values;

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    const PDFDictionary* valuesDictionary = dictionary ? storage->getDictionaryFromObject(dictionary->get(VALUES_KEY)) : nullptr;
    if (!valuesDictionary)
    {
        return values;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    for (size_t i = 0, count = valuesDictionary->getCount(); i < count; ++i)
    {
        values[QString::fromUtf8(valuesDictionary->getKey(i).getString())] = loader.readTextString(valuesDictionary->getValue(i), QString());
    }

    return values;
}

void PDFMarkupColumnSet::setValue(PDFDocumentBuilder* builder, PDFObjectReference annotation, const QString& columnId, const QString& value)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    if (!dictionary || columnId.isEmpty())
    {
        return;
    }

    Values values = getValues(storage, annotation);
    if (value.isEmpty())
    {
        values.erase(columnId);
    }
    else
    {
        values[columnId] = value;
    }

    PDFMarkupColumnSetHelper::setValues(builder, annotation, values);
}

void PDFMarkupColumnSetHelper::setValues(PDFDocumentBuilder* builder, PDFObjectReference annotation, const PDFMarkupColumnSet::Values& values)
{
    const PDFObjectStorage* storage = builder->getStorage();
    const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
    if (!dictionary)
    {
        return;
    }

    PDFDictionaryBuilder annotationBuilder(*dictionary);
    if (values.empty())
    {
        annotationBuilder.removeEntry(PDFMarkupColumnSet::VALUES_KEY);
    }
    else
    {
        PDFDictionaryBuilder valuesBuilder;
        for (const auto& [id, text] : values)
        {
            PDFObjectFactory factory;
            factory << text;
            valuesBuilder.setEntry(PDFInplaceOrMemoryString(id.toUtf8()), factory.takeObject());
        }
        annotationBuilder.setEntry(PDFInplaceOrMemoryString(PDFMarkupColumnSet::VALUES_KEY), PDFObject::createDictionary(std::move(valuesBuilder)));
    }

    builder->setObject(annotation, PDFObject::createDictionary(std::move(annotationBuilder)));
}

QStringList PDFMarkupColumnSet::getBuiltInNames()
{
    return { "Length", "Perimeter", "Area", "Count", "Angle",
             "LengthFt", "PerimeterFt", "AreaSqFt", "LengthM", "PerimeterM", "AreaSqM", "Drops",
             "PlanLength", "PlanLengthFt", "PlanArea", "PlanAreaSqFt", "SlopePercent", "Members", "Tiles",
             "Page", "Type", "Subject", "Kind", "Sheet", "Space", "Layer", "Author", "Status", "Comment" };
}

QString PDFMarkupColumnSet::getBuiltInDescription(const QString& name)
{
    const QString key = name.toLower();
    if (key == "length") { return PDFTranslationContext::tr("Measured length (perimeter of an area) in the unit of the measurement"); }
    if (key == "perimeter") { return PDFTranslationContext::tr("Perimeter of a measured area"); }
    if (key == "area") { return PDFTranslationContext::tr("Measured area in the unit of the measurement"); }
    if (key == "count") { return PDFTranslationContext::tr("1 for each markup (the total is the count)"); }
    if (key == "angle") { return PDFTranslationContext::tr("Measured angle in degrees"); }
    if (key == "lengthft") { return PDFTranslationContext::tr("Length converted to feet"); }
    if (key == "perimeterft") { return PDFTranslationContext::tr("Perimeter converted to feet"); }
    if (key == "areasqft") { return PDFTranslationContext::tr("Area converted to square feet"); }
    if (key == "lengthm") { return PDFTranslationContext::tr("Length converted to meters"); }
    if (key == "perimeterm") { return PDFTranslationContext::tr("Perimeter converted to meters"); }
    if (key == "areasqm") { return PDFTranslationContext::tr("Area converted to square meters"); }
    if (key == "drops") { return PDFTranslationContext::tr("Drops of a conduit / wire run - fixtures touched by the run"); }
    if (key == "planlength") { return PDFTranslationContext::tr("Length measured on the plan (Length is along the slope of the takeoff item)"); }
    if (key == "planlengthft") { return PDFTranslationContext::tr("Length measured on the plan converted to feet"); }
    if (key == "planarea") { return PDFTranslationContext::tr("Area measured on the plan (Area is of the pitched surface of the takeoff item)"); }
    if (key == "planareasqft") { return PDFTranslationContext::tr("Area measured on the plan converted to square feet"); }
    if (key == "slopepercent") { return PDFTranslationContext::tr("Slope of the takeoff item in percent (0 = flat)"); }
    if (key == "members") { return PDFTranslationContext::tr("Count of the members of joists or of a grid"); }
    if (key == "tiles") { return PDFTranslationContext::tr("Count of the tiles of a grid (partial tiles at the edges included)"); }
    if (key == "page") { return PDFTranslationContext::tr("Page number"); }
    if (key == "type") { return PDFTranslationContext::tr("Type - fixture type of a count marker or the subject"); }
    if (key == "subject") { return PDFTranslationContext::tr("Subject of the markup"); }
    if (key == "kind") { return PDFTranslationContext::tr("Kind of the markup (Count, Length, Area, ...)"); }
    if (key == "sheet") { return PDFTranslationContext::tr("Name of the sheet"); }
    if (key == "space") { return PDFTranslationContext::tr("Space, in which the markup lies"); }
    if (key == "layer") { return PDFTranslationContext::tr("Markup layer"); }
    if (key == "author") { return PDFTranslationContext::tr("Author"); }
    if (key == "status") { return PDFTranslationContext::tr("Review status"); }
    if (key == "comment") { return PDFTranslationContext::tr("Text of the markup"); }
    return QString();
}

PDFExpression::Value PDFMarkupColumnSet::getBuiltInValue(const PDFMarkupsListItem& item, const QString& name, bool& found)
{
    using Value = PDFExpression::Value;
    found = true;
    const QString key = name.simplified().toLower();

    auto number = [](bool hasValue, PDFReal value) { return hasValue ? Value::createNumber(value) : Value::createBlank(); };
    auto length = [&](const QString& unit)
    {
        PDFReal result = 0.0;
        return item.hasLength() && PDFEstimator::convertLength(item.length, item.lengthUnit, unit, result) ? Value::createNumber(result) : Value::createBlank();
    };
    auto perimeter = [&](const QString& unit) { return item.hasArea() ? length(unit) : Value::createBlank(); };
    auto area = [&](const QString& unit)
    {
        PDFReal result = 0.0;
        return item.hasArea() && PDFEstimator::convertArea(item.area, item.areaUnit, unit, result) ? Value::createNumber(result) : Value::createBlank();
    };

    if (key == "length") { return number(item.hasLength(), item.length); }
    if (key == "perimeter") { return number(item.hasArea() && item.hasLength(), item.length); }
    if (key == "area") { return number(item.hasArea(), item.area); }
    if (key == "count") { return Value::createNumber(1.0); }
    if (key == "angle") { return number(item.hasAngle(), item.angle); }
    if (key == "lengthft") { return length(QStringLiteral("ft")); }
    if (key == "perimeterft") { return perimeter(QStringLiteral("ft")); }
    if (key == "areasqft") { return area(QStringLiteral("sq ft")); }
    if (key == "lengthm") { return length(QStringLiteral("m")); }
    if (key == "perimeterm") { return perimeter(QStringLiteral("m")); }
    if (key == "areasqm") { return area(QStringLiteral("sq m")); }
    if (key == "drops") { return number(item.takeoffRun, PDFReal(item.drops)); }
    if (key == "planlength") { return number(!std::isnan(item.planLength), item.planLength); }
    if (key == "planarea") { return number(!std::isnan(item.planArea), item.planArea); }
    if (key == "planlengthft")
    {
        PDFReal result = 0.0;
        return !std::isnan(item.planLength) && PDFEstimator::convertLength(item.planLength, item.lengthUnit, QStringLiteral("ft"), result) ? Value::createNumber(result) : Value::createBlank();
    }
    if (key == "planareasqft")
    {
        PDFReal result = 0.0;
        return !std::isnan(item.planArea) && PDFEstimator::convertArea(item.planArea, item.areaUnit, QStringLiteral("sq ft"), result) ? Value::createNumber(result) : Value::createBlank();
    }
    if (key == "slopepercent") { return Value::createNumber(item.slopeGrade * 100.0); }
    if (key == "members") { return number(item.layoutMembers > 0, PDFReal(item.layoutMembers)); }
    if (key == "tiles") { return number(item.layoutTiles > 0, PDFReal(item.layoutTiles)); }
    if (key == "page") { return Value::createNumber(PDFReal(item.pageIndex + 1)); }

    auto text = [](const QString& value) { return value.isEmpty() ? Value::createBlank() : Value::createText(value); };
    if (key == "type") { return text(item.getLabel()); }
    if (key == "subject") { return text(item.subject); }
    if (key == "kind") { return text(PDFMarkupsList::getKindName(item.kind)); }
    if (key == "sheet") { return text(item.sheet); }
    if (key == "space") { return text(item.space); }
    if (key == "layer") { return text(item.layer); }
    if (key == "author") { return text(item.author); }
    if (key == "status") { return text(PDFMarkupsList::getStatusName(item.status)); }
    if (key == "comment") { return text(item.contents); }

    found = false;
    return Value::createError(PDFTranslationContext::tr("Unknown name '%1'").arg(name));
}

QString PDFMarkupColumnSet::formatNumber(const PDFMarkupColumn& column, PDFReal value, bool withUnit)
{
    QString text = QString::number(value, 'f', qBound(0, column.decimals, 6));
    if (text.contains(QChar('.')))
    {
        while (text.endsWith(QChar('0')))
        {
            text.chop(1);
        }
        if (text.endsWith(QChar('.')))
        {
            text.chop(1);
        }
    }
    if (text == QLatin1String("-0"))
    {
        text = QStringLiteral("0");
    }
    return withUnit && !column.unit.isEmpty() ? QString("%1 %2").arg(text, column.unit) : text;
}

bool PDFMarkupColumnSet::normalizeValue(const PDFMarkupColumn& column, const QString& value, QString& normalized)
{
    const QString trimmed = value.trimmed();
    normalized.clear();
    if (trimmed.isEmpty())
    {
        return true;
    }

    switch (column.type)
    {
        case PDFMarkupColumnType::Number:
        {
            PDFReal number = 0.0;
            QString numberText = trimmed;
            if (!column.unit.isEmpty() && numberText.endsWith(column.unit, Qt::CaseInsensitive))
            {
                numberText = numberText.chopped(column.unit.size()).trimmed();
            }
            if (!PDFExpression::Value::createText(numberText).toNumber(number) || !std::isfinite(number))
            {
                return false;
            }
            normalized = QString::number(number, 'g', 12);
            return true;
        }

        case PDFMarkupColumnType::Check:
        {
            const PDFExpression::Value checkValue = PDFExpression::Value::createText(trimmed);
            normalized = checkValue.toBool() ? QStringLiteral("Yes") : QString();
            return true;
        }

        case PDFMarkupColumnType::Date:
        {
            QDate date = QDate::fromString(trimmed, Qt::ISODate);
            if (!date.isValid())
            {
                date = QLocale().toDate(trimmed, QLocale::ShortFormat);
            }
            if (!date.isValid())
            {
                date = QDate::fromString(trimmed, QStringLiteral("M/d/yyyy"));
            }
            if (!date.isValid())
            {
                return false;
            }
            normalized = date.toString(Qt::ISODate);
            return true;
        }

        case PDFMarkupColumnType::Choice:
        {
            for (const QString& choice : column.choices)
            {
                if (choice.compare(trimmed, Qt::CaseInsensitive) == 0)
                {
                    normalized = choice;
                    return true;
                }
            }
            return false;
        }

        case PDFMarkupColumnType::Formula:
            return false;

        default:
            normalized = trimmed;
            return true;
    }
}

void PDFMarkupColumnSet::evaluate(const PDFMarkupColumnsPtr& columns, PDFMarkupsListItem& item, const Values& values)
{
    using Value = PDFExpression::Value;

    item.columns = columns;
    item.columnValues.clear();
    if (!columns || columns->empty())
    {
        return;
    }

    const PDFMarkupColumns& columnList = *columns;
    const size_t count = columnList.size();
    item.columnValues.resize(count);

    // Values of the input columns
    std::vector<Value> results(count);
    std::vector<int> states(count, 0);  // 0 = not evaluated, 1 = in progress, 2 = done

    for (size_t i = 0; i < count; ++i)
    {
        const PDFMarkupColumn& column = columnList[i];
        PDFMarkupColumnValue& columnValue = item.columnValues[i];
        columnValue.applies = column.appliesTo(item);

        if (!column.isInput())
        {
            continue;
        }

        auto it = values.find(column.id);
        columnValue.raw = it != values.cend() ? it->second : QString();
        if (columnValue.raw.isEmpty() && column.bluebeamIndex >= 0)
        {
            // Value of the Bluebeam custom column
            auto bluebeamIt = values.find(QString::fromLatin1(PDFBluebeam::VALUE_KEY_PREFIX) + QString::number(column.bluebeamIndex));
            if (bluebeamIt != values.cend())
            {
                columnValue.raw = PDFMarkupColumnSetHelper::normalizeBluebeamValue(column, bluebeamIt->second);
            }
        }
        states[i] = 2;

        if (!columnValue.applies)
        {
            continue;
        }

        const QString effective = columnValue.raw.isEmpty() ? column.defaultValue.trimmed() : columnValue.raw;
        if (effective.isEmpty())
        {
            if (column.type == PDFMarkupColumnType::Check)
            {
                columnValue.number = 0.0;
                results[i] = Value::createNumber(0.0);
            }
            continue;
        }

        switch (column.type)
        {
            case PDFMarkupColumnType::Number:
            {
                PDFReal number = 0.0;
                if (Value::createText(effective).toNumber(number))
                {
                    columnValue.number = number;
                    columnValue.text = formatNumber(column, number, true);
                    results[i] = Value::createNumber(number);
                }
                else
                {
                    columnValue.text = effective;
                    columnValue.error = PDFTranslationContext::tr("'%1' is not a number").arg(effective);
                    results[i] = Value::createError(columnValue.error);
                }
                break;
            }

            case PDFMarkupColumnType::Check:
            {
                const bool checked = Value::createText(effective).toBool();
                columnValue.number = checked ? 1.0 : 0.0;
                columnValue.text = checked ? PDFTranslationContext::tr("Yes") : QString();
                results[i] = Value::createNumber(columnValue.number);
                break;
            }

            default:
                columnValue.text = effective;
                results[i] = Value::createText(effective);
                break;
        }
    }

    // Formula columns, evaluated on demand (a formula can use other formulas)
    std::map<QString, size_t> columnIndices;
    for (size_t i = 0; i < count; ++i)
    {
        columnIndices[PDFMarkupColumnSetHelper::normalizeName(columnList[i].name)] = i;
    }

    std::vector<PDFExpression> expressions(count);
    std::function<Value(size_t)> evaluateColumn = [&](size_t index) -> Value
    {
        if (states[index] == 2)
        {
            return results[index];
        }
        if (states[index] == 1)
        {
            return Value::createError(PDFTranslationContext::tr("Circular reference of the column '%1'").arg(columnList[index].name));
        }

        states[index] = 1;
        Value result;
        if (item.columnValues[index].applies)
        {
            expressions[index] = PDFExpression::parse(columnList[index].formula);
            result = expressions[index].evaluate([&](const QString& name) -> Value
            {
                auto it = columnIndices.find(PDFMarkupColumnSetHelper::normalizeName(name));
                if (it != columnIndices.cend())
                {
                    return evaluateColumn(it->second);
                }

                bool found = false;
                return getBuiltInValue(item, name, found);
            });
        }
        states[index] = 2;
        results[index] = result;
        return result;
    };

    for (size_t i = 0; i < count; ++i)
    {
        const PDFMarkupColumn& column = columnList[i];
        if (column.isInput())
        {
            continue;
        }

        const Value result = evaluateColumn(i);
        PDFMarkupColumnValue& columnValue = item.columnValues[i];
        switch (result.type)
        {
            case Value::Type::Number:
                columnValue.number = result.number;
                columnValue.text = formatNumber(column, result.number, true);
                break;
            case Value::Type::Text:
                columnValue.text = result.text;
                break;
            case Value::Type::Error:
                columnValue.text = QStringLiteral("#ERROR");
                columnValue.error = result.text;
                break;
            default:
                break;
        }
    }
}

QString PDFMarkupColumnSet::validate(const PDFMarkupColumns& columns)
{
    const QStringList builtInNames = getBuiltInNames();
    std::set<QString> names;
    std::set<QString> ids;

    for (const PDFMarkupColumn& column : columns)
    {
        const QString name = column.name.simplified();
        if (name.isEmpty())
        {
            return PDFTranslationContext::tr("A column has no name.");
        }
        if (name.contains(QChar('[')) || name.contains(QChar(']')) || name.contains(QChar('{')) || name.contains(QChar('}')) || name.contains(QChar(':')))
        {
            return PDFTranslationContext::tr("Name of the column '%1' can't contain the characters [ ] { } :").arg(name);
        }
        if (builtInNames.contains(name, Qt::CaseInsensitive) || name.compare(QLatin1String("pi"), Qt::CaseInsensitive) == 0 ||
            name.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0 || name.compare(QLatin1String("false"), Qt::CaseInsensitive) == 0)
        {
            return PDFTranslationContext::tr("'%1' is a name of a measured value, choose another name of the column.").arg(name);
        }
        if (!names.insert(name.toLower()).second)
        {
            return PDFTranslationContext::tr("There are two columns named '%1'.").arg(name);
        }
        if (column.id.isEmpty() || !ids.insert(column.id).second)
        {
            return PDFTranslationContext::tr("Column '%1' has no unique id.").arg(name);
        }
        if (column.type == PDFMarkupColumnType::Choice && column.choices.isEmpty())
        {
            return PDFTranslationContext::tr("Choice column '%1' has no values to choose from.").arg(name);
        }
        if (column.isInput() && !column.defaultValue.trimmed().isEmpty())
        {
            QString normalized;
            if (!normalizeValue(column, column.defaultValue, normalized))
            {
                return PDFTranslationContext::tr("Default value '%1' is not valid for the column '%2'.").arg(column.defaultValue, name);
            }
        }
    }

    // Formulas: syntax, names
    std::map<QString, size_t> indices;
    for (size_t i = 0; i < columns.size(); ++i)
    {
        indices[PDFMarkupColumnSetHelper::normalizeName(columns[i].name)] = i;
    }

    std::vector<std::vector<size_t>> dependencies(columns.size());
    for (size_t i = 0; i < columns.size(); ++i)
    {
        const PDFMarkupColumn& column = columns[i];
        if (column.isInput())
        {
            continue;
        }

        const PDFExpression expression = PDFExpression::parse(column.formula);
        if (!expression.isValid())
        {
            return PDFTranslationContext::tr("Formula of the column '%1': %2").arg(column.name, expression.getError());
        }

        for (const QString& variable : expression.getVariables())
        {
            auto it = indices.find(PDFMarkupColumnSetHelper::normalizeName(variable));
            if (it != indices.cend())
            {
                dependencies[i].push_back(it->second);
            }
            else if (!builtInNames.contains(variable.simplified(), Qt::CaseInsensitive))
            {
                return PDFTranslationContext::tr("Formula of the column '%1' uses an unknown name '%2'.").arg(column.name, variable);
            }
        }
    }

    // Circular references (depth first search)
    std::vector<int> states(columns.size(), 0);
    std::function<bool(size_t)> hasCycle = [&](size_t index) -> bool
    {
        if (states[index] == 1)
        {
            return true;
        }
        if (states[index] == 2)
        {
            return false;
        }
        states[index] = 1;
        for (size_t dependency : dependencies[index])
        {
            if (hasCycle(dependency))
            {
                return true;
            }
        }
        states[index] = 2;
        return false;
    };

    for (size_t i = 0; i < columns.size(); ++i)
    {
        if (hasCycle(i))
        {
            return PDFTranslationContext::tr("Formula of the column '%1' refers to itself (circular reference).").arg(columns[i].name);
        }
    }

    return QString();
}

QString PDFMarkupColumnSet::createId(const PDFMarkupColumns& columns)
{
    for (int i = 1;; ++i)
    {
        const QString id = QString("C%1").arg(i);
        if (std::none_of(columns.cbegin(), columns.cend(), [&id](const PDFMarkupColumn& column) { return column.id == id; }))
        {
            return id;
        }
    }
}

QString PDFMarkupColumnSet::getTypeName(PDFMarkupColumnType type)
{
    switch (type)
    {
        case PDFMarkupColumnType::Text: return PDFTranslationContext::tr("Text");
        case PDFMarkupColumnType::Number: return PDFTranslationContext::tr("Number");
        case PDFMarkupColumnType::Choice: return PDFTranslationContext::tr("Choice");
        case PDFMarkupColumnType::Date: return PDFTranslationContext::tr("Date");
        case PDFMarkupColumnType::Check: return PDFTranslationContext::tr("Check");
        case PDFMarkupColumnType::Formula: return PDFTranslationContext::tr("Formula");
        default: break;
    }
    return QString();
}

QString PDFMarkupColumnSet::getTotalName(PDFMarkupColumnTotal total)
{
    switch (total)
    {
        case PDFMarkupColumnTotal::None: return PDFTranslationContext::tr("None");
        case PDFMarkupColumnTotal::Sum: return PDFTranslationContext::tr("Sum");
        case PDFMarkupColumnTotal::Average: return PDFTranslationContext::tr("Average");
        default: break;
    }
    return QString();
}

QString PDFMarkupColumnSet::getPresetName(Preset preset)
{
    switch (preset)
    {
        case Preset::TrenchVolume: return PDFTranslationContext::tr("Trench Volume (length x width x depth)");
        case Preset::AreaVolume: return PDFTranslationContext::tr("Area Volume (area x depth)");
        case Preset::LaborHours: return PDFTranslationContext::tr("Labor Hours (count x hours per unit)");
        case Preset::WireLength: return PDFTranslationContext::tr("Wire Length (length x conductors + waste)");
        default: break;
    }
    return QString();
}

QString PDFMarkupColumnSet::getPresetDescription(Preset preset)
{
    switch (preset)
    {
        case Preset::TrenchVolume:
            return PDFTranslationContext::tr("Trench Width and Trench Depth in inches on the length measurements and Trench Volume in cubic yards, summed in the takeoff summary.");
        case Preset::AreaVolume:
            return PDFTranslationContext::tr("Depth in inches on the area measurements and Volume in cubic yards (excavation, concrete, stone base), summed in the takeoff summary.");
        case Preset::LaborHours:
            return PDFTranslationContext::tr("Hours per Unit on each markup (per fixture, per foot) and Labor Hours: count markers x hours, lengths x hours per foot.");
        case Preset::WireLength:
            return PDFTranslationContext::tr("Conductors and Waste % on the length measurements and Wire Length in feet (length x conductors + waste).");
        default:
            break;
    }
    return QString();
}

void PDFMarkupColumnSet::addPreset(PDFMarkupColumns& columns, Preset preset)
{
    using Helper = PDFMarkupColumnSetHelper;

    auto addColumn = [&columns](PDFMarkupColumn column)
    {
        if (Helper::findColumn(columns, column.name) >= 0)
        {
            return;
        }
        column.id = createId(columns);
        columns.push_back(std::move(column));
    };

    switch (preset)
    {
        case Preset::TrenchVolume:
        {
            const std::vector<PDFMarkupKind> kinds = { PDFMarkupKind::Length };
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Trench Width"), PDFMarkupColumnType::Number, PDFTranslationContext::tr("in"), 1,
                                           PDFMarkupColumnTotal::None, QStringLiteral("12"), kinds));
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Trench Depth"), PDFMarkupColumnType::Number, PDFTranslationContext::tr("in"), 1,
                                           PDFMarkupColumnTotal::None, QStringLiteral("24"), kinds));
            const QString width = columns[size_t(Helper::findColumn(columns, PDFTranslationContext::tr("Trench Width")))].name;
            const QString depth = columns[size_t(Helper::findColumn(columns, PDFTranslationContext::tr("Trench Depth")))].name;
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Trench Volume"), PDFMarkupColumnType::Formula, PDFTranslationContext::tr("cu yd"), 2,
                                           PDFMarkupColumnTotal::Sum, QString(), kinds,
                                           QString("LengthFt * [%1] / 12 * [%2] / 12 / 27").arg(width, depth)));
            break;
        }

        case Preset::AreaVolume:
        {
            const std::vector<PDFMarkupKind> kinds = { PDFMarkupKind::Area };
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Depth"), PDFMarkupColumnType::Number, PDFTranslationContext::tr("in"), 1,
                                           PDFMarkupColumnTotal::None, QStringLiteral("4"), kinds));
            const QString depth = columns[size_t(Helper::findColumn(columns, PDFTranslationContext::tr("Depth")))].name;
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Volume"), PDFMarkupColumnType::Formula, PDFTranslationContext::tr("cu yd"), 2,
                                           PDFMarkupColumnTotal::Sum, QString(), kinds,
                                           QString("AreaSqFt * [%1] / 12 / 27").arg(depth)));
            break;
        }

        case Preset::LaborHours:
        {
            const std::vector<PDFMarkupKind> kinds = { PDFMarkupKind::Count, PDFMarkupKind::Length, PDFMarkupKind::Area };
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Hours per Unit"), PDFMarkupColumnType::Number, PDFTranslationContext::tr("hr"), 3,
                                           PDFMarkupColumnTotal::None, QString(), kinds));
            const QString hours = columns[size_t(Helper::findColumn(columns, PDFTranslationContext::tr("Hours per Unit")))].name;
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Labor Hours"), PDFMarkupColumnType::Formula, PDFTranslationContext::tr("hr"), 2,
                                           PDFMarkupColumnTotal::Sum, QString(), kinds,
                                           QString("If(Kind = \"%1\", AreaSqFt, If(Kind = \"%2\", LengthFt, Count)) * [%3]")
                                               .arg(PDFMarkupsList::getKindName(PDFMarkupKind::Area), PDFMarkupsList::getKindName(PDFMarkupKind::Length), hours)));
            break;
        }

        case Preset::WireLength:
        {
            const std::vector<PDFMarkupKind> kinds = { PDFMarkupKind::Length };
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Conductors"), PDFMarkupColumnType::Number, QString(), 0,
                                           PDFMarkupColumnTotal::None, QStringLiteral("3"), kinds));
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Waste %"), PDFMarkupColumnType::Number, QStringLiteral("%"), 1,
                                           PDFMarkupColumnTotal::None, QStringLiteral("10"), kinds));
            const QString conductors = columns[size_t(Helper::findColumn(columns, PDFTranslationContext::tr("Conductors")))].name;
            const QString waste = columns[size_t(Helper::findColumn(columns, PDFTranslationContext::tr("Waste %")))].name;
            addColumn(Helper::createColumn(PDFTranslationContext::tr("Wire Length"), PDFMarkupColumnType::Formula, PDFTranslationContext::tr("ft"), 0,
                                           PDFMarkupColumnTotal::Sum, QString(), kinds,
                                           QString("LengthFt * [%1] * (1 + [%2] / 100)").arg(conductors, waste)));
            break;
        }

        default:
            Q_ASSERT(false);
            break;
    }
}

QByteArray PDFMarkupColumnSet::toJson(const PDFMarkupColumns& columns)
{
    QJsonArray array;
    for (const PDFMarkupColumn& column : columns)
    {
        array.append(column.toJson());
    }

    QJsonObject object;
    object["version"] = 1;
    object["columns"] = array;
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFMarkupColumns PDFMarkupColumnSet::fromJson(const QByteArray& data, bool* ok)
{
    PDFMarkupColumns columns;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    const bool isValid = error.error == QJsonParseError::NoError && document.isObject() && document.object()["columns"].isArray();
    if (ok)
    {
        *ok = isValid;
    }
    if (!isValid)
    {
        return columns;
    }

    std::set<QString> ids;
    for (const QJsonValue& value : document.object()["columns"].toArray())
    {
        PDFMarkupColumn column = PDFMarkupColumn::fromJson(value.toObject());
        if (column.name.isEmpty())
        {
            continue;
        }
        if (column.id.isEmpty() || ids.count(column.id))
        {
            column.id = createId(columns);
        }
        ids.insert(column.id);
        columns.push_back(std::move(column));
    }

    return columns;
}

void PDFMarkupColumnSet::merge(PDFMarkupColumns& columns, const PDFMarkupColumns& importedColumns)
{
    for (PDFMarkupColumn column : importedColumns)
    {
        const int index = PDFMarkupColumnSetHelper::findColumn(columns, column.name);
        if (index >= 0)
        {
            column.id = columns[size_t(index)].id;
            columns[size_t(index)] = std::move(column);
        }
        else
        {
            const bool idUsed = column.id.isEmpty() || std::any_of(columns.cbegin(), columns.cend(), [&column](const PDFMarkupColumn& existing) { return existing.id == column.id; });
            if (idUsed)
            {
                column.id = createId(columns);
            }
            columns.push_back(std::move(column));
        }
    }
}

void PDFMarkupColumnSet::mergeDocumentColumns(PDFDocumentBuilder* target, PDFDocumentBuilder* source)
{
    const PDFMarkupColumns sourceColumns = PDFMarkupColumnSetHelper::readColumns(source->getStorage());
    PDFMarkupColumns columns = PDFMarkupColumnSetHelper::readColumns(target->getStorage());
    if (sourceColumns.empty() && columns.empty())
    {
        return;
    }

    std::set<QString> targetIds;
    for (const PDFMarkupColumn& column : columns)
    {
        targetIds.insert(column.id);
    }

    // Ids of the columns of the source document in the target document
    std::map<QString, QString> ids;
    const size_t targetColumnCount = columns.size();
    for (PDFMarkupColumn column : sourceColumns)
    {
        const QString sourceId = column.id;
        const int index = PDFMarkupColumnSetHelper::findColumn(columns, column.name);
        if (index >= 0)
        {
            column.id = columns[size_t(index)].id;
        }
        else
        {
            // The id must differ also from the ids of the columns not added yet
            PDFMarkupColumns usedColumns = columns;
            usedColumns.insert(usedColumns.end(), sourceColumns.cbegin(), sourceColumns.cend());
            if (targetIds.count(column.id))
            {
                column.id = createId(usedColumns);
            }
            columns.push_back(column);
        }
        ids[sourceId] = column.id;
    }

    if (columns.size() != targetColumnCount)
    {
        setColumns(target, columns);
    }

    // Values of the markups
    const PDFInteger objectCount = PDFInteger(source->getStorage()->getObjects().size());
    for (PDFInteger i = 0; i < objectCount; ++i)
    {
        const PDFObjectStorage::Entry& entry = source->getStorage()->getObjects()[size_t(i)];
        if (!entry.object.isDictionary() || !entry.object.getDictionary()->hasKey(VALUES_KEY))
        {
            continue;
        }

        const PDFObjectReference annotation(i, entry.generation);
        const Values values = getValues(source->getStorage(), annotation);
        Values newValues;
        for (const auto& [id, value] : values)
        {
            auto it = ids.find(id);
            if (it != ids.cend())
            {
                newValues[it->second] = value;
            }
            else if (!targetIds.count(id))
            {
                // Values of a removed column must not appear in another column
                newValues[id] = value;
            }
        }

        if (newValues != values)
        {
            PDFMarkupColumnSetHelper::setValues(source, annotation, newValues);
        }
    }
}

QString PDFMarkupColumnSet::getDefaultFileName()
{
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("markup-columns.json"));
}

}   // namespace pdf
