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

#include "pdftakeoffitems.h"
#include "pdfutils.h"
#include "pdftakeoffruns.h"
#include "pdfannotation.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfestimate.h"
#include "pdfspaces.h"
#include "pdfmarkupcolumns.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTransform>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <map>
#include <set>

namespace pdf
{

/// Helper functions of the takeoff items
class PDFTakeoffItemsHelper
{
public:
    PDFTakeoffItemsHelper() = delete;

    /// Key of the fixture type of the fixture count markers
    static constexpr const char* FIXTURE_TYPE_KEY = "PDF4QT_FixtureType";
    static constexpr const char* FIXTURE_DESCRIPTION_KEY = "PDF4QT_FixtureDescription";
    static constexpr const char* FIXTURE_SHAPE_KEY = "PDF4QT_FixtureShape";
    static constexpr const char* FIXTURE_SIZE_KEY = "PDF4QT_FixtureSize";

    /// Opacity of the interior of a count marker (the same as the fixture count uses)
    static constexpr PDFReal MARKER_FILL_OPACITY = 0.35;

    /// Writes the item entry (and the subject, the style) into the annotation
    /// Returns true, if the fixture type of the count marker follows its item: the
    /// marker has no type or the type is the name of its current item
    static bool isFixtureTypeOfItem(const PDFObjectStorage* storage, const PDFDictionary* dictionary);

    static void writeItem(PDFDocumentBuilder* builder, const PDFDictionary* dictionary, PDFObjectReference annotation, const PDFTakeoffItem& item, bool restyle);

    /// Returns the key of a name for comparing (case and spaces ignored)
    static QString getNameKey(const QString& name);

    /// Returns true, if the name is a built-in name of the formulas (a property of
    /// such a name would be hidden by the quantity)
    static bool isBuiltInName(const QString& name);

    /// Caption of the column of the pick list of a property in the table of the items
    static constexpr const char* PICK_LIST_CAPTION = "[pick list]";

    /// Returns the outline of a polygonal marker shape
    static QPolygonF getShapePolygon(PDFTakeoffMarkerShape shape, const QRectF& rect, int pageRotation);

    /// Writes the properties as an array of dictionaries << /N (name) /V (value) /U (unit) >>
    static void writeProperties(PDFObjectFactory& factory, const PDFTakeoffPropertyList& properties, bool withUnits);

    /// Reads the properties written by writeProperties
    static PDFTakeoffPropertyList readProperties(const PDFObjectStorage* storage, const PDFObject& object);
};

void PDFTakeoffItemsHelper::writeProperties(PDFObjectFactory& factory, const PDFTakeoffPropertyList& properties, bool withUnits)
{
    factory.beginArray();
    for (const PDFTakeoffProperty& property : properties)
    {
        factory.beginDictionary();
        factory.beginDictionaryItem("N");
        factory << property.name.trimmed();
        factory.endDictionaryItem();
        factory.beginDictionaryItem("V");
        factory << property.value.trimmed();
        factory.endDictionaryItem();
        if (withUnits && !property.unit.trimmed().isEmpty())
        {
            factory.beginDictionaryItem("U");
            factory << property.unit.trimmed();
            factory.endDictionaryItem();
        }
        if (withUnits && property.hasChoices())
        {
            factory.beginDictionaryItem("C");
            factory.beginArray();
            for (const QString& choice : property.choices)
            {
                factory << choice;
            }
            factory.endArray();
            factory.endDictionaryItem();
        }
        factory.endDictionary();
    }
    factory.endArray();
}

PDFTakeoffPropertyList PDFTakeoffItemsHelper::readProperties(const PDFObjectStorage* storage, const PDFObject& object)
{
    PDFTakeoffPropertyList properties;
    const PDFObject& arrayObject = storage->getObject(object);
    if (!arrayObject.isArray())
    {
        return properties;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    const PDFArray* array = arrayObject.getArray();
    for (size_t i = 0, count = array->getCount(); i < count; ++i)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(array->getItem(i));
        if (!dictionary)
        {
            continue;
        }

        PDFTakeoffProperty property;
        property.name = loader.readTextStringFromDictionary(dictionary, "N", QString()).trimmed();
        property.value = loader.readTextStringFromDictionary(dictionary, "V", QString()).trimmed();
        property.unit = loader.readTextStringFromDictionary(dictionary, "U", QString()).trimmed();
        property.choices = PDFTakeoffProperty::parseChoices(loader.readTextStringList(dictionary->get("C")).join(QChar('\n')));
        if (!property.name.isEmpty())
        {
            properties.push_back(std::move(property));
        }
    }

    return properties;
}

QString PDFTakeoffItemsHelper::getNameKey(const QString& name)
{
    return name.simplified().remove(QChar(' ')).toCaseFolded();
}

bool PDFTakeoffItemsHelper::isBuiltInName(const QString& name)
{
    const QString simplifiedName = name.simplified();
    return PDFMarkupColumnSet::getBuiltInNames().contains(simplifiedName, Qt::CaseInsensitive) ||
           simplifiedName.compare(QLatin1String("Qty"), Qt::CaseInsensitive) == 0 ||
           simplifiedName.compare(QLatin1String("Quantity"), Qt::CaseInsensitive) == 0;
}

QPolygonF PDFTakeoffItemsHelper::getShapePolygon(PDFTakeoffMarkerShape shape, const QRectF& rect, int pageRotation)
{
    const QRectF r = rect.normalized();
    QPolygonF polygon;

    switch (shape)
    {
        case PDFTakeoffMarkerShape::Diamond:
            polygon << QPointF(r.center().x(), r.top()) << QPointF(r.right(), r.center().y())
                    << QPointF(r.center().x(), r.bottom()) << QPointF(r.left(), r.center().y());
            break;

        case PDFTakeoffMarkerShape::Triangle:
            // The y axis of the page goes up, the apex is at the greater y coordinate
            polygon << QPointF(r.left(), r.top()) << QPointF(r.right(), r.top()) << QPointF(r.center().x(), r.bottom());
            break;

        default:
            polygon << r.topLeft() << r.topRight() << r.bottomRight() << r.bottomLeft();
            break;
    }

    pageRotation = ((pageRotation % 360) + 360) % 360;
    if (pageRotation != 0)
    {
        // The page is displayed rotated clockwise, so the shape is rotated counterclockwise
        // in the page coordinate system, then it is upright on the screen
        QTransform matrix;
        matrix.translate(r.center().x(), r.center().y());
        matrix.rotate(pageRotation);
        matrix.translate(-r.center().x(), -r.center().y());
        polygon = matrix.map(polygon);
    }

    return polygon;
}

bool PDFTakeoffItemsHelper::isFixtureTypeOfItem(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
{
    PDFDocumentDataLoaderDecorator loader(storage);
    const QString fixtureType = loader.readTextStringFromDictionary(dictionary, FIXTURE_TYPE_KEY, QString()).trimmed();
    if (fixtureType.isEmpty())
    {
        return true;
    }

    const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(storage, dictionary);
    return assignment.isValid() && assignment.name.trimmed().compare(fixtureType, Qt::CaseInsensitive) == 0;
}

void PDFTakeoffItemsHelper::writeItem(PDFDocumentBuilder* builder, const PDFDictionary* dictionary, PDFObjectReference annotation, const PDFTakeoffItem& item, bool restyle)
{
    PDFObjectFactory factory;
    factory.beginDictionary();

    factory.beginDictionaryItem(PDFTakeoffItems::TAKEOFF_ITEM_KEY);
    factory.beginDictionary();
    factory.beginDictionaryItem("ID");
    factory << item.id;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Name");
    factory << item.name.trimmed();
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Folder");
    factory << item.folder;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Kind");
    factory << WrapName(PDFTakeoffItems::getKindKey(item.kind).toLatin1());
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Assembly");
    if (item.assemblyId.isEmpty())
    {
        factory << nullptr;
    }
    else
    {
        factory << item.assemblyId;
    }
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Properties");
    if (item.properties.empty())
    {
        factory << nullptr;
    }
    else
    {
        writeProperties(factory, item.properties, true);
    }
    factory.endDictionaryItem();
    factory.beginDictionaryItem("Run");
    if (item.isRun())
    {
        factory << true;
    }
    else
    {
        factory << nullptr;
    }
    factory.endDictionaryItem();

    // An indirect item entry is replaced by the direct one, its own values of the markup are kept
    if (dictionary->get(PDFTakeoffItems::TAKEOFF_ITEM_KEY).isReference())
    {
        const PDFTakeoffItemAssignment assignment = PDFTakeoffItems::getAssignment(builder->getStorage(), dictionary);
        if (!assignment.inputs.empty())
        {
            factory.beginDictionaryItem("Inputs");
            writeProperties(factory, assignment.inputs, false);
            factory.endDictionaryItem();
        }
    }
    factory.endDictionary();
    factory.endDictionaryItem();

    factory.beginDictionaryItem("Subj");
    factory << item.name.trimmed();
    factory.endDictionaryItem();

    // Count markers of the fixture count are counted by the fixture type. A marker
    // placed by the count tool of an item has the name of the item as its type and
    // follows the item. A marker of its own type (A, B, W of the luminaire schedule,
    // found by Find Similar) keeps it, so a generic item (Pole Light) assigned to
    // the markers of more types does not merge their counts.
    if (dictionary->hasKey(FIXTURE_TYPE_KEY) && PDFTakeoffItemsHelper::isFixtureTypeOfItem(builder->getStorage(), dictionary))
    {
        factory.beginDictionaryItem(FIXTURE_TYPE_KEY);
        factory << item.name.trimmed();
        factory.endDictionaryItem();

        // The description of the marker stays, when the item has none
        if (!item.description.isEmpty())
        {
            factory.beginDictionaryItem(FIXTURE_DESCRIPTION_KEY);
            factory << item.description;
            factory.endDictionaryItem();
        }
    }

    if (restyle && item.color.isValid())
    {
        factory.beginDictionaryItem("C");
        factory << WrapAnnotationColor(item.color);
        factory.endDictionaryItem();

        // Interior keeps its opacity (ca), only its color follows the item
        if (dictionary->hasKey("IC"))
        {
            factory.beginDictionaryItem("IC");
            factory << WrapAnnotationColor(item.color);
            factory.endDictionaryItem();
        }

        // Count markers keep the width of their border, it is a part of the marker
        if (item.lineWidth > 0.0 && !dictionary->hasKey(FIXTURE_TYPE_KEY) && item.kind != PDFTakeoffItemKind::Count)
        {
            factory.beginDictionaryItem("BS");
            factory.beginDictionary();
            factory.beginDictionaryItem("W");
            factory << item.lineWidth;
            factory.endDictionaryItem();
            factory.endDictionary();
            factory.endDictionaryItem();
        }
    }

    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());
    builder->updateAnnotationAppearanceStreams(annotation);
}

bool PDFTakeoffProperty::isFormula() const
{
    return value.trimmed().startsWith(QChar('='));
}

QString PDFTakeoffProperty::getFormula() const
{
    const QString trimmedValue = value.trimmed();
    return trimmedValue.startsWith(QChar('=')) ? trimmedValue.mid(1).trimmed() : QString();
}

QJsonObject PDFTakeoffProperty::toJson() const
{
    QJsonObject object;
    object["name"] = name.trimmed();
    object["value"] = value.trimmed();
    if (!unit.trimmed().isEmpty())
    {
        object["unit"] = unit.trimmed();
    }
    if (hasChoices())
    {
        object["choices"] = QJsonArray::fromStringList(choices);
    }
    return object;
}

PDFTakeoffProperty PDFTakeoffProperty::fromJson(const QJsonObject& object)
{
    PDFTakeoffProperty property;
    property.name = object["name"].toString().trimmed();
    const QJsonValue value = object["value"];
    property.value = value.isDouble() ? QString::number(value.toDouble(), 'g', 12) : value.toString().trimmed();
    property.unit = object["unit"].toString().trimmed();
    QStringList choices;
    for (const QJsonValue& choiceValue : object["choices"].toArray())
    {
        choices << (choiceValue.isDouble() ? QString::number(choiceValue.toDouble(), 'g', 12) : choiceValue.toString());
    }
    property.choices = parseChoices(choices.join(QChar('\n')));
    return property;
}

bool PDFTakeoffProperty::isAllowedValue(const QString& value) const
{
    const QString trimmedValue = value.trimmed();
    return !hasChoices() || trimmedValue.isEmpty() || choices.contains(trimmedValue, Qt::CaseInsensitive);
}

QString PDFTakeoffProperty::getChoice(const QString& value) const
{
    const QString trimmedValue = value.trimmed();
    for (const QString& choice : choices)
    {
        if (choice.compare(trimmedValue, Qt::CaseInsensitive) == 0)
        {
            return choice;
        }
    }
    return trimmedValue;
}

QString PDFTakeoffProperty::getChoicesText() const
{
    return choices.join(QStringLiteral("; "));
}

QStringList PDFTakeoffProperty::parseChoices(const QString& text)
{
    QStringList result;
    QString normalized = text;
    normalized.replace(QChar('\r'), QChar('\n'));
    normalized.replace(QChar(';'), QChar('\n'));
    for (const QString& part : normalized.split(QChar('\n'), Qt::SkipEmptyParts))
    {
        const QString choice = part.simplified();
        if (!choice.isEmpty() && !result.contains(choice, Qt::CaseInsensitive))
        {
            result << choice;
        }
    }
    return result;
}

const PDFTakeoffProperty* PDFTakeoffItem::findProperty(const QString& propertyName) const
{
    const QString key = PDFTakeoffItemsHelper::getNameKey(propertyName);
    auto it = std::find_if(properties.cbegin(), properties.cend(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffItemsHelper::getNameKey(property.name) == key; });
    return it != properties.cend() ? &*it : nullptr;
}

QString PDFTakeoffItem::getPath() const
{
    const QString trimmedName = name.trimmed();
    return folder.isEmpty() ? trimmedName : QString("%1/%2").arg(folder, trimmedName);
}

QJsonObject PDFTakeoffItem::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    object["name"] = name;
    object["kind"] = PDFTakeoffItems::getKindKey(kind);
    if (!folder.isEmpty())
    {
        object["folder"] = folder;
    }
    if (!description.isEmpty())
    {
        object["description"] = description;
    }
    object["color"] = color.name(QColor::HexRgb);
    object["lineWidth"] = lineWidth;
    if (kind == PDFTakeoffItemKind::Count)
    {
        object["shape"] = PDFTakeoffItems::getShapeKey(shape);
        object["markerSize"] = markerSize;
    }
    if (!assemblyId.isEmpty())
    {
        object["assembly"] = assemblyId;
    }
    if (isRun())
    {
        object["run"] = true;
    }
    if (!properties.empty())
    {
        QJsonArray propertiesArray;
        for (const PDFTakeoffProperty& property : properties)
        {
            propertiesArray.append(property.toJson());
        }
        object["properties"] = propertiesArray;
    }
    return object;
}

PDFTakeoffItem PDFTakeoffItem::fromJson(const QJsonObject& object)
{
    PDFTakeoffItem item;
    item.id = object["id"].toString();
    item.name = object["name"].toString().trimmed();
    item.kind = PDFTakeoffItems::getKindFromKey(object["kind"].toString());
    item.run = item.kind == PDFTakeoffItemKind::Length && object["run"].toBool(false);
    item.folder = PDFTakeoffItemLibrary::normalizeFolder(object["folder"].toString());
    item.description = object["description"].toString();

    const QColor color = QColor::fromString(object["color"].toString());
    if (color.isValid())
    {
        item.color = color;
    }

    const PDFReal lineWidth = object["lineWidth"].toDouble(item.lineWidth);
    if (std::isfinite(lineWidth) && lineWidth >= 0.0 && lineWidth <= 100.0)
    {
        item.lineWidth = lineWidth;
    }

    item.shape = PDFTakeoffItems::getShapeFromKey(object["shape"].toString());
    const PDFReal markerSize = object["markerSize"].toDouble(item.markerSize);
    if (std::isfinite(markerSize) && markerSize >= 1.0 && markerSize <= 1000.0)
    {
        item.markerSize = markerSize;
    }

    item.assemblyId = object["assembly"].toString();

    for (const QJsonValue& value : object["properties"].toArray())
    {
        PDFTakeoffProperty property = PDFTakeoffProperty::fromJson(value.toObject());
        if (!property.name.isEmpty() && !item.findProperty(property.name))
        {
            item.properties.push_back(std::move(property));
        }
    }

    return item;
}

const PDFTakeoffItem* PDFTakeoffItemLibrary::findItem(const QString& id) const
{
    if (id.isEmpty())
    {
        return nullptr;
    }

    auto it = std::find_if(items.cbegin(), items.cend(), [&id](const PDFTakeoffItem& item) { return item.id == id; });
    return it != items.cend() ? &*it : nullptr;
}

const PDFTakeoffItem* PDFTakeoffItemLibrary::findItemByName(const QString& name) const
{
    const QString key = PDFTakeoffItemsHelper::getNameKey(name);
    if (key.isEmpty())
    {
        return nullptr;
    }

    auto it = std::find_if(items.cbegin(), items.cend(), [&key](const PDFTakeoffItem& item) { return PDFTakeoffItemsHelper::getNameKey(item.name) == key; });
    return it != items.cend() ? &*it : nullptr;
}

QStringList PDFTakeoffItemLibrary::getAllFolders() const
{
    std::set<QString> result;
    auto addFolder = [&result](const QString& folder)
    {
        const QStringList parts = normalizeFolder(folder).split(QChar('/'), Qt::SkipEmptyParts);
        for (qsizetype i = 1; i <= parts.size(); ++i)
        {
            result.insert(parts.mid(0, i).join(QChar('/')));
        }
    };

    for (const QString& folder : folders)
    {
        addFolder(folder);
    }

    for (const PDFTakeoffItem& item : items)
    {
        addFolder(item.folder);
    }

    QStringList list(result.cbegin(), result.cend());
    std::sort(list.begin(), list.end(), [](const QString& left, const QString& right) { return PDFSpaces::compareNames(left, right) < 0; });
    return list;
}

std::vector<const PDFTakeoffItem*> PDFTakeoffItemLibrary::getItemsOfFolder(const QString& folder) const
{
    const QString normalizedFolder = normalizeFolder(folder);

    std::vector<const PDFTakeoffItem*> result;
    for (const PDFTakeoffItem& item : items)
    {
        if (item.folder == normalizedFolder)
        {
            result.push_back(&item);
        }
    }

    std::stable_sort(result.begin(), result.end(), [](const PDFTakeoffItem* left, const PDFTakeoffItem* right) { return PDFSpaces::compareNames(left->name, right->name) < 0; });
    return result;
}

void PDFTakeoffItemLibrary::setItem(const PDFTakeoffItem& item)
{
    PDFTakeoffItem normalizedItem = item;
    normalizedItem.name = normalizedItem.name.trimmed();
    normalizedItem.folder = normalizeFolder(normalizedItem.folder);

    auto it = std::find_if(items.begin(), items.end(), [&item](const PDFTakeoffItem& currentItem) { return currentItem.id == item.id; });
    if (it != items.end())
    {
        *it = std::move(normalizedItem);
    }
    else
    {
        items.push_back(std::move(normalizedItem));
    }
}

void PDFTakeoffItemLibrary::removeItem(const QString& id)
{
    std::erase_if(items, [&id](const PDFTakeoffItem& item) { return item.id == id; });
}

void PDFTakeoffItemLibrary::renameFolder(const QString& folder, const QString& newFolder)
{
    const QString oldPath = normalizeFolder(folder);
    const QString newPath = normalizeFolder(newFolder);
    if (oldPath.isEmpty() || oldPath == newPath)
    {
        return;
    }

    auto rename = [&](const QString& path) -> QString
    {
        if (path == oldPath)
        {
            return newPath;
        }

        if (path.startsWith(oldPath + QChar('/')))
        {
            return normalizeFolder(newPath + path.mid(oldPath.size()));
        }

        return path;
    };

    QStringList newFolders;
    for (const QString& currentFolder : std::as_const(folders))
    {
        const QString renamed = rename(normalizeFolder(currentFolder));
        if (!renamed.isEmpty() && !newFolders.contains(renamed))
        {
            newFolders << renamed;
        }
    }
    if (!newPath.isEmpty() && !newFolders.contains(newPath))
    {
        newFolders << newPath;
    }
    folders = std::move(newFolders);

    for (PDFTakeoffItem& item : items)
    {
        item.folder = rename(item.folder);
    }
}

void PDFTakeoffItemLibrary::removeFolder(const QString& folder)
{
    const QString path = normalizeFolder(folder);
    if (path.isEmpty())
    {
        return;
    }

    auto isInFolder = [&path](const QString& currentPath)
    {
        const QString normalizedPath = normalizeFolder(currentPath);
        return normalizedPath == path || normalizedPath.startsWith(path + QChar('/'));
    };

    folders.removeIf(isInFolder);
    std::erase_if(items, [&isInFolder](const PDFTakeoffItem& item) { return isInFolder(item.folder); });
}

int PDFTakeoffItemLibrary::merge(const PDFTakeoffItemList& newItems)
{
    int count = 0;
    for (const PDFTakeoffItem& item : newItems)
    {
        if (item.isValid() && !findItem(item.id))
        {
            setItem(item);
            ++count;
        }
    }
    return count;
}

QByteArray PDFTakeoffItemLibrary::toJson() const
{
    QJsonObject object;
    object["version"] = 1;

    QJsonArray foldersArray;
    for (const QString& folder : folders)
    {
        foldersArray.append(folder);
    }
    object["folders"] = foldersArray;

    QJsonArray itemsArray;
    for (const PDFTakeoffItem& item : items)
    {
        itemsArray.append(item.toJson());
    }
    object["items"] = itemsArray;

    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

QString PDFTakeoffItemLibrary::getTableItemId(const QString& folder, const QString& name)
{
    const QString key = QString("%1/%2").arg(normalizeFolder(folder), name.simplified()).toCaseFolded();
    return QString("table-%1").arg(QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(16)));
}

std::vector<QStringList> PDFTakeoffItemLibrary::toTable(const PDFEstimateLibrary* estimateLibrary) const
{
    // Property columns in the order of their first use: a column for each name and
    // unit (Depth (ft), Depth (in)), so every item keeps the unit of its value, and
    // a column of the pick list of the property, when an item has one
    struct PropertyColumn
    {
        QString name;
        QString key;
        QStringList units;
        bool hasChoices = false;
    };
    std::vector<PropertyColumn> propertyColumns;
    for (const PDFTakeoffItem& item : items)
    {
        for (const PDFTakeoffProperty& property : item.properties)
        {
            const QString key = PDFTakeoffItemsHelper::getNameKey(property.name);
            auto it = std::find_if(propertyColumns.begin(), propertyColumns.end(), [&key](const PropertyColumn& column) { return column.key == key; });
            if (it == propertyColumns.end())
            {
                PropertyColumn column;
                column.name = property.name.simplified();
                column.key = key;
                it = propertyColumns.insert(propertyColumns.end(), std::move(column));
            }

            const QString unit = property.unit.simplified();
            if (!it->units.contains(unit))
            {
                it->units << unit;
            }
            it->hasChoices = it->hasChoices || property.hasChoices();
        }
    }

    std::vector<QStringList> table;
    QStringList header = { QStringLiteral("Folder"), QStringLiteral("Name"), QStringLiteral("Kind"), QStringLiteral("Unit"), QStringLiteral("Color"),
                           QStringLiteral("Assembly"), QStringLiteral("Description"), QStringLiteral("Shape"), QStringLiteral("Size"),
                           QStringLiteral("Run"), QStringLiteral("Line Width") };
    for (const PropertyColumn& column : propertyColumns)
    {
        for (const QString& unit : column.units)
        {
            header << (unit.isEmpty() ? column.name : QString("%1 (%2)").arg(column.name, unit));
        }
        if (column.hasChoices)
        {
            header << QString("%1 %2").arg(column.name, QLatin1String(PDFTakeoffItemsHelper::PICK_LIST_CAPTION));
        }
    }
    table.push_back(header);

    std::vector<const PDFTakeoffItem*> sortedItems;
    for (const PDFTakeoffItem& item : items)
    {
        sortedItems.push_back(&item);
    }
    std::stable_sort(sortedItems.begin(), sortedItems.end(), [](const PDFTakeoffItem* left, const PDFTakeoffItem* right)
    {
        return PDFStringUtils::isNaturallyLess(left->getPath(), right->getPath());
    });

    for (const PDFTakeoffItem* item : sortedItems)
    {
        QString assemblyName;
        if (estimateLibrary && !item->assemblyId.isEmpty())
        {
            if (const PDFAssembly* assembly = estimateLibrary->findAssembly(item->assemblyId))
            {
                assemblyName = assembly->name;
            }
        }

        static const char* units[] = { "EA", "LF", "SF" };
        QStringList row = { item->folder, item->name, PDFTakeoffItems::getKindKey(item->kind),
                            item->kind != PDFTakeoffItemKind::LastKind ? QString::fromLatin1(units[int(item->kind)]) : QString(),
                            item->color.isValid() ? item->color.name() : QString(), assemblyName, item->description,
                            item->kind == PDFTakeoffItemKind::Count ? PDFTakeoffItems::getShapeKey(item->shape) : QString(),
                            item->kind == PDFTakeoffItemKind::Count ? QString::number(item->markerSize) : QString(),
                            item->isRun() ? QStringLiteral("yes") : QString(),
                            QString::number(item->lineWidth) };
        for (const PropertyColumn& column : propertyColumns)
        {
            const PDFTakeoffProperty* property = item->findProperty(column.name);
            for (const QString& unit : column.units)
            {
                row << ((property && property->unit.simplified() == unit) ? property->value : QString());
            }
            if (column.hasChoices)
            {
                row << (property ? property->getChoicesText() : QString());
            }
        }
        table.push_back(row);
    }

    return table;
}

PDFTakeoffItemLibrary PDFTakeoffItemLibrary::fromTable(const std::vector<QStringList>& rows,
                                                       const PDFEstimateLibrary* estimateLibrary,
                                                       QString* errorMessage,
                                                       int* skippedRows,
                                                       PDFTakeoffTableInfo* info)
{
    PDFTakeoffItemLibrary library;
    if (skippedRows)
    {
        *skippedRows = 0;
    }
    if (info)
    {
        info->items.clear();
        info->notes.clear();
    }

    QStringList notes;

    enum Field { Name, Folder, Kind, Unit, Color, Assembly, Description, Shape, Size, Run, LineWidth, Property };
    auto getField = [](const QString& caption)
    {
        QString key = caption.simplified().toCaseFolded();
        key.remove(QChar(' '));
        key.remove(QChar('_'));
        key.remove(QChar('.'));
        static const std::vector<std::pair<QStringList, Field>> fields = {
            { { "name", "item", "itemname", "takeoffitem", "takeoffitemname", "condition", "conditionname" }, Name },
            { { "folder", "category", "group", "path", "section", "division" }, Folder },
            { { "kind", "type", "takeofftype", "itemtype", "measurement", "measure" }, Kind },
            { { "unit", "uom", "units", "unitofmeasure" }, Unit },
            { { "color", "colour" }, Color },
            { { "assembly", "assemblyname" }, Assembly },
            { { "description", "desc", "notes", "note" }, Description },
            { { "shape", "markershape", "symbol" }, Shape },
            { { "size", "markersize" }, Size },
            { { "run", "conduitrun", "wirerun" }, Run },
            { { "linewidth", "lineweight" }, LineWidth } };
        for (const auto& [names, field] : fields)
        {
            if (names.contains(key))
            {
                return field;
            }
        }
        return Property;
    };

    // Header: the first row with a column of the names (a description column is the name, when there is no name)
    size_t headerRow = rows.size();
    for (size_t i = 0; i < rows.size() && i < 20 && headerRow == rows.size(); ++i)
    {
        for (const QString& cell : rows[i])
        {
            if (getField(cell) == Name)
            {
                headerRow = i;
                break;
            }
        }
    }
    bool descriptionIsName = false;
    if (headerRow == rows.size())
    {
        for (size_t i = 0; i < rows.size() && i < 20 && headerRow == rows.size(); ++i)
        {
            for (const QString& cell : rows[i])
            {
                if (getField(cell) == Description)
                {
                    headerRow = i;
                    descriptionIsName = true;
                    break;
                }
            }
        }
    }

    if (headerRow == rows.size())
    {
        if (errorMessage)
        {
            *errorMessage = PDFTranslationContext::tr("The table has no column of the names of the items (Name, Item or Takeoff Item).");
        }
        return library;
    }

    struct Column
    {
        Field field = Property;
        QString propertyName;
        QString propertyKey;
        QString propertyUnit;
        bool isChoices = false;     ///< Pick list of the property
    };
    std::vector<Column> columns;
    std::map<Field, int> fieldColumns;
    for (const QString& caption : rows[headerRow])
    {
        Column column;
        column.field = getField(caption);
        if (descriptionIsName && column.field == Description)
        {
            column.field = Name;
        }

        if (column.field == Property)
        {
            // "Wire [pick list]" is the pick list of the property Wire
            QString name = caption.simplified();
            static const QRegularExpression pickListExpression(QStringLiteral("\\s*\\[\\s*pick\\s*list\\s*\\]$"), QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch pickListMatch = pickListExpression.match(name);
            if (pickListMatch.hasMatch())
            {
                column.isChoices = true;
                name = name.left(pickListMatch.capturedStart()).trimmed();
            }

            // "Depth (in)" is the property Depth in inches
            const qsizetype open = name.lastIndexOf(QChar('('));
            if (open > 0 && name.endsWith(QChar(')')))
            {
                column.propertyUnit = name.mid(open + 1, name.size() - open - 2).trimmed();
                name = name.left(open).trimmed();
            }

            if (PDFTakeoffItemsHelper::isBuiltInName(name))
            {
                // The quantity of the name would hide the property in the formulas (Qty and
                // Length of a bid tab), and the dialog of the item refuses such a property
                notes << PDFTranslationContext::tr("Column '%1' was not imported, its name is a built-in name of the formulas.").arg(caption.simplified());
                name.clear();
            }

            column.propertyName = name;
            column.propertyKey = PDFTakeoffItemsHelper::getNameKey(name);
        }
        else if (!fieldColumns.count(column.field))
        {
            fieldColumns[column.field] = int(columns.size());
        }
        columns.push_back(column);
    }

    // A volume is an area with a depth, or a length with a width and a depth
    auto getKind = [](const QString& text, bool hasWidth)
    {
        QString key = text.simplified().toCaseFolded();
        key.remove(QChar(' '));
        key.remove(QChar('.'));
        static const QStringList counts = { "count", "each", "ea", "eac", "pcs", "pc", "no", "qty", "piece", "pieces", "unit", "units" };
        static const QStringList lengths = { "length", "linear", "lf", "lft", "ft", "feet", "foot", "m", "meter", "meters", "metre", "metres", "line", "run", "segment",
                                             "lineal", "lnft", "linft", "linearft", "linearfeet", "linearfoot", "linealft", "linealfeet", "linealfoot",
                                             "yd", "yds", "yard", "yards", "mi", "mile", "miles", "km", "in", "inch", "inches", "lm", "linm", "linearm",
                                             "linearmeter", "linearmeters", "linearmetre", "linearmetres" };
        static const QStringList areas = { "area", "sf", "sqft", "squarefeet", "squarefoot", "sy", "sqyd", "sqyds", "squareyard", "squareyards", "yd2", "yd²",
                                           "sqm", "sm", "m2", "m²", "squaremeter", "squaremeters", "squaremetre", "squaremetres", "ft2", "ft²",
                                           "sqin", "in2", "in²", "surface", "ac", "acre", "acres", "ha", "msf", "csf", "sqs" };
        static const QStringList volumes = { "cy", "cuyd", "cubicyard", "cubicyards", "cf", "cuft", "cubicfoot", "cubicfeet", "m3", "m³", "cum", "volume" };
        if (counts.contains(key)) { return PDFTakeoffItemKind::Count; }
        if (lengths.contains(key)) { return PDFTakeoffItemKind::Length; }
        if (areas.contains(key)) { return PDFTakeoffItemKind::Area; }
        if (volumes.contains(key)) { return hasWidth ? PDFTakeoffItemKind::Length : PDFTakeoffItemKind::Area; }
        return PDFTakeoffItemKind::LastKind;
    };

    std::set<QString> ids;
    for (size_t i = headerRow + 1; i < rows.size(); ++i)
    {
        QStringList row = rows[i];
        for (QString& text : row)
        {
            text = text.trimmed();
            if (text.size() > 1 && text.front() == QChar('\'') && QStringLiteral("=+-@").contains(text[1]))
            {
                // Text protected against the formulas of the spreadsheets by the CSV export
                // (a formula of a property, a name such as "+20% Spare")
                text.remove(0, 1);
            }
        }

        auto cell = [&row, &fieldColumns](Field field)
        {
            auto it = fieldColumns.find(field);
            return it != fieldColumns.cend() && it->second < row.size() ? row[it->second] : QString();
        };

        const QString name = cell(Name).simplified();
        if (std::all_of(row.cbegin(), row.cend(), [](const QString& text) { return text.isEmpty(); }))
        {
            continue;
        }

        PDFTakeoffItem item;
        PDFTakeoffTableInfo::ItemFields fields;
        item.name = name;
        item.folder = normalizeFolder(cell(Folder).replace(QChar('\\'), QChar('/')).replace(QChar('>'), QChar('/')));
        item.id = getTableItemId(item.folder, item.name);
        if (name.isEmpty() || !ids.insert(item.id).second)
        {
            if (skippedRows)
            {
                ++*skippedRows;
            }
            continue;
        }

        bool hasWidth = false;
        for (size_t columnIndex = 0; columnIndex < columns.size() && columnIndex < size_t(row.size()); ++columnIndex)
        {
            hasWidth = hasWidth || (columns[columnIndex].propertyName.compare(QLatin1String(PDFTakeoffSlope::WIDTH_PROPERTY), Qt::CaseInsensitive) == 0 && !row[int(columnIndex)].isEmpty());
        }

        const QString rowNumber = QString::number(i + 1);

        item.kind = getKind(cell(Kind), hasWidth);
        if (item.kind == PDFTakeoffItemKind::LastKind)
        {
            item.kind = getKind(cell(Unit), hasWidth);
        }
        fields.kind = item.kind != PDFTakeoffItemKind::LastKind;
        if (item.kind == PDFTakeoffItemKind::LastKind)
        {
            item.kind = PDFTakeoffItemKind::Count;
        }

        const QString colorText = cell(Color);
        const QColor color = QColor::fromString(colorText.startsWith(QChar('#')) ? colorText : colorText.simplified().remove(QChar(' ')).toLower());
        if (color.isValid())
        {
            item.color = color;
            fields.color = true;
        }

        item.description = descriptionIsName ? QString() : cell(Description);
        fields.description = !descriptionIsName && fieldColumns.count(Description);
        if (!cell(Shape).isEmpty())
        {
            item.shape = PDFTakeoffItems::getShapeFromKey(cell(Shape));
            fields.shape = true;
        }
        bool sizeOk = false;
        const PDFReal size = cell(Size).toDouble(&sizeOk);
        if (sizeOk && size >= 2.0 && size <= 200.0)
        {
            item.markerSize = size;
            fields.markerSize = true;
        }
        bool lineWidthOk = false;
        const PDFReal lineWidth = cell(LineWidth).toDouble(&lineWidthOk);
        if (lineWidthOk && lineWidth > 0.0 && lineWidth <= 20.0)
        {
            item.lineWidth = lineWidth;
            fields.lineWidth = true;
        }

        fields.run = fieldColumns.count(Run) > 0;
        const QString runText = cell(Run).toCaseFolded();
        item.run = item.kind == PDFTakeoffItemKind::Length &&
                   (runText == QLatin1String("yes") || runText == QLatin1String("y") || runText == QLatin1String("true") || runText == QLatin1String("x") || runText == QLatin1String("1"));

        // Assembly of the price library by its name
        const QString assemblyName = cell(Assembly);
        if (estimateLibrary && !assemblyName.isEmpty())
        {
            const std::vector<const PDFAssembly*> assemblies = estimateLibrary->findAssembliesByName(assemblyName);
            if (!assemblies.empty())
            {
                item.assemblyId = assemblies.front()->id;
                fields.assembly = true;
            }
            else
            {
                notes << PDFTranslationContext::tr("Row %1: the assembly '%2' is not in the price library.").arg(rowNumber, assemblyName);
            }
        }
        else if (estimateLibrary)
        {
            item.assemblyId = PDFTakeoffItems::findAssemblyForItem(estimateLibrary, item.name, item.kind);
            fields.assembly = fieldColumns.count(Assembly) > 0;
            fields.assemblyEmpty = fields.assembly;
        }

        // Properties: the first column of a name with a value (Depth (ft), Depth (in))
        std::set<QString> valueKeys;
        std::vector<std::pair<QString, QString>> emptyNames;
        for (size_t columnIndex = 0; columnIndex < columns.size(); ++columnIndex)
        {
            const Column& column = columns[columnIndex];
            if (column.field != Property || column.propertyName.isEmpty() || column.isChoices)
            {
                continue;
            }

            QString value = columnIndex < size_t(row.size()) ? row[int(columnIndex)] : QString();
            if (value.isEmpty())
            {
                emptyNames.emplace_back(column.propertyKey, column.propertyName);
                continue;
            }

            const bool isFirstValue = valueKeys.insert(column.propertyKey).second;
            if (!isFirstValue)
            {
                continue;
            }

            const PDFTakeoffTableInfo::Cell tableCell{ int(i), int(columnIndex) };
            if (info && info->dateCells.count(tableCell))
            {
                // 6/12 or 3:1 typed into Excel became a date or a time, the cell holds its serial number
                notes << PDFTranslationContext::tr("Row %1: the value of '%2' is a date or a time in the spreadsheet, it was not imported. Format the cell as a text and type the value again.").arg(rowNumber, column.propertyName);
                continue;
            }

            if (column.propertyKey == PDFTakeoffItemsHelper::getNameKey(QString::fromLatin1(PDFTakeoffSlope::SLOPE_PROPERTY)) && !value.startsWith(QChar('=')))
            {
                bool isNumber = false;
                const PDFReal number = value.toDouble(&isNumber);
                if (isNumber && info && info->percentCells.count(tableCell))
                {
                    // 8% typed into Excel is the number 0.08 shown as a percent
                    value = QString("%1%").arg(QString::number(number * 100.0, 'g', 12));
                }

                // A plain number is a percent; more than 1000 % is not a slope of a takeoff
                // (a serial number of a date, a value of another column)
                PDFReal grade = 0.0;
                if (!PDFTakeoffSlope::parseSlope(value, grade) || (isNumber && std::abs(number) > 1000.0 && !value.endsWith(QChar('%'))))
                {
                    notes << PDFTranslationContext::tr("Row %1: the slope '%2' is not valid, it was not imported. Write it as 8%, 15°, 6/12 or 3:1.").arg(rowNumber, value);
                    continue;
                }
            }
            else if (column.propertyUnit == QLatin1String("%") && info && info->percentCells.count(tableCell))
            {
                // 5% in the column Waste (%) is 5, the cell holds 0.05
                value = QString::number(value.toDouble() * 100.0, 'g', 12);
            }

            PDFTakeoffProperty property;
            property.name = column.propertyName;
            property.value = value;
            property.unit = column.propertyUnit;

            const QString error = PDFTakeoffItems::validateProperties({ property });
            if (!error.isEmpty())
            {
                // A formula of the spreadsheet stored as a text (=B2*C2 is fine for us, =B2* is not)
                notes << PDFTranslationContext::tr("Row %1: %2 The value was not imported.").arg(rowNumber, error);
                continue;
            }
            item.properties.push_back(std::move(property));
        }

        for (const auto& [key, propertyName] : emptyNames)
        {
            if (!valueKeys.count(key) && !fields.emptyProperties.contains(propertyName))
            {
                fields.emptyProperties << propertyName;
            }
        }

        // Pick lists of the properties
        for (size_t columnIndex = 0; columnIndex < columns.size() && columnIndex < size_t(row.size()); ++columnIndex)
        {
            const Column& column = columns[columnIndex];
            const QStringList choices = column.isChoices ? PDFTakeoffProperty::parseChoices(row[int(columnIndex)]) : QStringList();
            if (column.field != Property || column.propertyName.isEmpty() || choices.isEmpty())
            {
                continue;
            }

            auto propertyIt = std::find_if(item.properties.begin(), item.properties.end(), [&column](const PDFTakeoffProperty& property)
            {
                return PDFTakeoffItemsHelper::getNameKey(property.name) == column.propertyKey;
            });
            if (propertyIt == item.properties.end())
            {
                // Property with a pick list and without a value: the unit of its column of the values
                PDFTakeoffProperty property;
                property.name = column.propertyName;
                for (const Column& valueColumn : columns)
                {
                    if (valueColumn.field == Property && !valueColumn.isChoices && valueColumn.propertyKey == column.propertyKey)
                    {
                        property.unit = valueColumn.propertyUnit;
                        break;
                    }
                }
                propertyIt = item.properties.insert(item.properties.end(), std::move(property));
            }

            if (propertyIt->hasChoices())
            {
                continue;
            }

            propertyIt->choices = choices;
            const QString error = PDFTakeoffItems::validateProperties({ *propertyIt });
            if (!error.isEmpty())
            {
                notes << PDFTranslationContext::tr("Row %1: %2 The pick list was not imported.").arg(rowNumber, error);
                propertyIt->choices.clear();
            }
            else
            {
                propertyIt->value = propertyIt->getChoice(propertyIt->value);
            }
        }

        if (item.isRun())
        {
            // Properties of the runs without a value (panel, circuit) are not in the table
            const size_t propertyCount = item.properties.size();
            PDFTakeoffRuns::addMissingRunProperties(item.properties);
            for (size_t propertyIndex = propertyCount; propertyIndex < item.properties.size(); ++propertyIndex)
            {
                fields.defaultProperties << item.properties[propertyIndex].name;
            }
        }

        library.items.push_back(std::move(item));
        if (info)
        {
            info->items.push_back(std::move(fields));
        }
    }

    for (const PDFTakeoffItem& item : library.items)
    {
        if (!item.folder.isEmpty() && !library.folders.contains(item.folder))
        {
            library.folders << item.folder;
        }
    }

    if (info)
    {
        info->notes = std::move(notes);
    }

    if (library.items.empty() && errorMessage)
    {
        *errorMessage = PDFTranslationContext::tr("The table has no takeoff items.");
    }
    return library;
}

bool PDFTakeoffItemLibrary::updateItemFromTable(PDFTakeoffItem& item,
                                                const PDFTakeoffItem& tableItem,
                                                const PDFTakeoffTableInfo::ItemFields& fields,
                                                bool isUsed,
                                                QStringList* notes)
{
    PDFTakeoffItem updatedItem = item;
    updatedItem.name = tableItem.name;
    updatedItem.folder = tableItem.folder;

    if (fields.kind && tableItem.kind != updatedItem.kind)
    {
        if (isUsed)
        {
            // As in the dialog of the item: the markups of the item are of its kind
            if (notes)
            {
                *notes << PDFTranslationContext::tr("The kind of the item '%1' was not changed, the item has markups in the document.").arg(item.name);
            }
        }
        else
        {
            updatedItem.kind = tableItem.kind;
        }
    }

    if (fields.color)
    {
        updatedItem.color = tableItem.color;
    }
    if (fields.description)
    {
        updatedItem.description = tableItem.description;
    }
    if (fields.assembly)
    {
        updatedItem.assemblyId = fields.assemblyEmpty ? QString() : tableItem.assemblyId;
    }
    if (fields.shape)
    {
        updatedItem.shape = tableItem.shape;
    }
    if (fields.markerSize)
    {
        updatedItem.markerSize = tableItem.markerSize;
    }
    if (fields.lineWidth)
    {
        updatedItem.lineWidth = tableItem.lineWidth;
    }

    auto findProperty = [&updatedItem](const QString& name)
    {
        const QString key = PDFTakeoffItemsHelper::getNameKey(name);
        return std::find_if(updatedItem.properties.begin(), updatedItem.properties.end(), [&key](const PDFTakeoffProperty& property)
        {
            return PDFTakeoffItemsHelper::getNameKey(property.name) == key;
        });
    };

    for (const PDFTakeoffProperty& property : tableItem.properties)
    {
        if (fields.defaultProperties.contains(property.name))
        {
            continue;
        }

        auto it = findProperty(property.name);
        if (it == updatedItem.properties.end())
        {
            updatedItem.properties.push_back(property);
            continue;
        }

        it->value = property.value;
        if (!property.unit.isEmpty())
        {
            // A column without a unit ("Depth") keeps the unit of the property
            it->unit = property.unit;
        }
        if (property.hasChoices())
        {
            it->choices = property.choices;
        }
    }

    // Cells cleared in the table: the property stays with an empty value
    for (const QString& name : fields.emptyProperties)
    {
        auto it = findProperty(name);
        if (it != updatedItem.properties.end())
        {
            it->value.clear();
        }
    }

    if (fields.run)
    {
        const bool isRun = tableItem.run && updatedItem.kind == PDFTakeoffItemKind::Length;
        if (isRun != updatedItem.isRun())
        {
            updatedItem.run = isRun;
            if (isRun)
            {
                PDFTakeoffRuns::addMissingRunProperties(updatedItem.properties);
            }
        }
    }

    if (updatedItem == item)
    {
        return false;
    }

    const QString error = PDFTakeoffItems::validateProperties(updatedItem.properties);
    if (!error.isEmpty())
    {
        if (notes)
        {
            *notes << PDFTranslationContext::tr("The item '%1' was not updated: %2").arg(item.name, error);
        }
        return false;
    }

    item = std::move(updatedItem);
    return true;
}

PDFTakeoffItemLibrary PDFTakeoffItemLibrary::fromJson(const QByteArray& data, bool* ok)
{
    PDFTakeoffItemLibrary library;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (ok)
    {
        *ok = error.error == QJsonParseError::NoError && document.isObject();
    }

    if (!document.isObject())
    {
        return library;
    }

    const QJsonObject object = document.object();
    for (const QJsonValue& value : object["folders"].toArray())
    {
        const QString folder = normalizeFolder(value.toString());
        if (!folder.isEmpty() && !library.folders.contains(folder))
        {
            library.folders << folder;
        }
    }

    std::set<QString> ids;
    for (const QJsonValue& value : object["items"].toArray())
    {
        PDFTakeoffItem item = PDFTakeoffItem::fromJson(value.toObject());

        // Invalid items and duplicate ids are skipped
        if (item.isValid() && ids.insert(item.id).second)
        {
            library.items.push_back(std::move(item));
        }
    }

    return library;
}

QString PDFTakeoffItemLibrary::getDefaultFileName()
{
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("takeoff-items.json"));
}

PDFTakeoffItemLibrary PDFTakeoffItemLibrary::load(const QString& fileName, bool* ok)
{
    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (ok)
    {
        *ok = !file.exists();
    }

    if (!file.open(QFile::ReadOnly))
    {
        return PDFTakeoffItemLibrary();
    }

    return fromJson(file.readAll(), ok);
}

bool PDFTakeoffItemLibrary::save(const PDFTakeoffItemLibrary& library, const QString& fileName)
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

PDFTakeoffItemLibrary PDFTakeoffItemLibrary::createExample(const PDFEstimateLibrary* estimateLibrary)
{
    PDFTakeoffItemLibrary library;

    auto addItem = [&](const QString& name, const QString& folder, PDFTakeoffItemKind kind, QColor color, PDFTakeoffMarkerShape shape, const QString& description,
                       PDFTakeoffPropertyList properties = PDFTakeoffPropertyList())
    {
        PDFTakeoffItem item;
        item.id = PDFEstimateLibrary::createId();
        item.name = name;
        item.folder = normalizeFolder(folder);
        item.kind = kind;
        item.color = color;
        item.shape = shape;
        item.description = description;
        item.properties = std::move(properties);

        item.assemblyId = PDFTakeoffItems::findAssemblyForItem(estimateLibrary, name, kind);

        library.items.push_back(std::move(item));
    };

    const QString siteLighting = PDFTranslationContext::tr("Site Lighting");
    const QString siteWork = PDFTranslationContext::tr("Site Work");

    // Concrete of the pole base, spoil of the trench and asphalt of the patch by formulas
    addItem(QStringLiteral("SL1"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Poles"), PDFTakeoffItemKind::Count, QColor(220, 30, 30), PDFTakeoffMarkerShape::Circle,
            PDFTranslationContext::tr("Pole light with the base"),
            { { PDFTranslationContext::tr("Base Diameter"), QStringLiteral("24"), PDFTranslationContext::tr("in") },
              { PDFTranslationContext::tr("Base Depth"), QStringLiteral("8"), PDFTranslationContext::tr("ft") },
              { PDFTranslationContext::tr("Concrete"), QString("= Pi * ([%1] / 24) ^ 2 * [%2] / 27").arg(PDFTranslationContext::tr("Base Diameter"), PDFTranslationContext::tr("Base Depth")), PDFTranslationContext::tr("CY") } });
    addItem(QStringLiteral("WP1"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Building Mounted"), PDFTakeoffItemKind::Count, QColor(30, 90, 220), PDFTakeoffMarkerShape::Triangle,
            PDFTranslationContext::tr("Wall pack"));
    addItem(PDFTranslationContext::tr("Pull Box"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Boxes"), PDFTakeoffItemKind::Count, QColor(140, 60, 180), PDFTakeoffMarkerShape::Square,
            QString());
    addItem(PDFTranslationContext::tr("Trench"), siteWork + QStringLiteral("/") + PDFTranslationContext::tr("Trenching"), PDFTakeoffItemKind::Length, QColor(230, 120, 0), PDFTakeoffMarkerShape::Circle,
            PDFTranslationContext::tr("Trench with conduit and wire"),
            { { PDFTranslationContext::tr("Width"), QStringLiteral("12"), PDFTranslationContext::tr("in") },
              { PDFTranslationContext::tr("Depth"), QStringLiteral("24"), PDFTranslationContext::tr("in") },
              { PDFTranslationContext::tr("Spoil"), QString("= [LengthFt] * [%1] / 12 * [%2] / 12 / 27").arg(PDFTranslationContext::tr("Width"), PDFTranslationContext::tr("Depth")), PDFTranslationContext::tr("CY") } });
    PDFTakeoffItem run = PDFTakeoffRuns::createRunItem(PDFTranslationContext::tr("Conduit Run"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Runs"));
    run.assemblyId = PDFTakeoffItems::findAssemblyForItem(estimateLibrary, run.name, run.kind);
    library.items.push_back(std::move(run));
    addItem(PDFTranslationContext::tr("Asphalt Restoration"), siteWork + QStringLiteral("/") + PDFTranslationContext::tr("Restoration"), PDFTakeoffItemKind::Area, QColor(90, 90, 90), PDFTakeoffMarkerShape::Circle,
            QString(),
            { { PDFTranslationContext::tr("Thickness"), QStringLiteral("3"), PDFTranslationContext::tr("in") },
              { PDFTranslationContext::tr("Asphalt"), QString("= [AreaSqFt] * [%1] / 12 * 145 / 2000").arg(PDFTranslationContext::tr("Thickness")), PDFTranslationContext::tr("tons") } });

    return library;
}

QString PDFTakeoffItemLibrary::normalizeFolder(const QString& folder)
{
    QStringList parts;
    for (const QString& part : folder.split(QChar('/'), Qt::SkipEmptyParts))
    {
        const QString simplifiedPart = part.simplified();
        if (!simplifiedPart.isEmpty())
        {
            parts << simplifiedPart;
        }
    }
    return parts.join(QChar('/'));
}

PDFTakeoffItemAssignment PDFTakeoffItems::getAssignment(const PDFObjectStorage* storage, const PDFDictionary* annotationDictionary)
{
    PDFTakeoffItemAssignment assignment;
    if (!storage || !annotationDictionary || !annotationDictionary->hasKey(TAKEOFF_ITEM_KEY))
    {
        return assignment;
    }

    const PDFDictionary* dictionary = storage->getDictionaryFromObject(annotationDictionary->get(TAKEOFF_ITEM_KEY));
    if (!dictionary)
    {
        return assignment;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    assignment.id = loader.readTextStringFromDictionary(dictionary, "ID", QString()).trimmed();
    assignment.name = loader.readTextStringFromDictionary(dictionary, "Name", QString()).trimmed();
    assignment.folder = PDFTakeoffItemLibrary::normalizeFolder(loader.readTextStringFromDictionary(dictionary, "Folder", QString()));
    assignment.assemblyId = loader.readTextStringFromDictionary(dictionary, "Assembly", QString()).trimmed();
    assignment.kind = getKindFromKey(QString::fromLatin1(loader.readNameFromDictionary(dictionary, "Kind")));
    assignment.properties = PDFTakeoffItemsHelper::readProperties(storage, dictionary->get("Properties"));
    assignment.inputs = PDFTakeoffItemsHelper::readProperties(storage, dictionary->get("Inputs"));
    assignment.run = assignment.kind == PDFTakeoffItemKind::Length && loader.readBooleanFromDictionary(dictionary, "Run", false);
    return assignment;
}

PDFTakeoffItemAssignment PDFTakeoffItems::getAssignment(const PDFDocument* document, PDFObjectReference annotation)
{
    if (!document)
    {
        return PDFTakeoffItemAssignment();
    }

    const PDFObjectStorage* storage = &document->getStorage();
    return getAssignment(storage, storage->getDictionaryFromObject(storage->getObject(annotation)));
}

bool PDFTakeoffItems::isCompatible(PDFTakeoffItemKind itemKind, PDFMarkupKind markupKind)
{
    switch (itemKind)
    {
        case PDFTakeoffItemKind::Count:
            return markupKind == PDFMarkupKind::Count || markupKind == PDFMarkupKind::Stamp || markupKind == PDFMarkupKind::Note ||
                   markupKind == PDFMarkupKind::Ellipse || markupKind == PDFMarkupKind::Rectangle;

        case PDFTakeoffItemKind::Length:
            return markupKind == PDFMarkupKind::Length || markupKind == PDFMarkupKind::Line || markupKind == PDFMarkupKind::Arrow ||
                   markupKind == PDFMarkupKind::Polyline;

        case PDFTakeoffItemKind::Area:
            return markupKind == PDFMarkupKind::Area || markupKind == PDFMarkupKind::Polygon || markupKind == PDFMarkupKind::Rectangle ||
                   markupKind == PDFMarkupKind::Cloud;

        default:
            break;
    }

    return false;
}

std::vector<PDFObjectReference> PDFTakeoffItems::assignItem(PDFDocumentBuilder* builder,
                                                            const PDFDocument* document,
                                                            const std::vector<PDFObjectReference>& annotations,
                                                            const PDFTakeoffItem& item,
                                                            bool restyle)
{
    std::vector<PDFObjectReference> result;
    if (!builder || !document || !item.isValid())
    {
        return result;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    for (const PDFObjectReference& annotation : annotations)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        if (!dictionary)
        {
            continue;
        }

        // The kind is decided without the item, which the markup can already have
        if (!isCompatible(item.kind, PDFMarkupsList::getMarkupKind(storage, annotation, true)))
        {
            continue;
        }

        PDFTakeoffItemsHelper::writeItem(builder, dictionary, annotation, item, restyle);
        result.push_back(annotation);
    }

    return result;
}

int PDFTakeoffItems::clearItem(PDFDocumentBuilder* builder, const PDFDocument* document, const std::vector<PDFObjectReference>& annotations)
{
    if (!builder || !document)
    {
        return 0;
    }

    int count = 0;
    const PDFObjectStorage* storage = &document->getStorage();
    for (const PDFObjectReference& annotation : annotations)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        if (!dictionary || !dictionary->hasKey(TAKEOFF_ITEM_KEY))
        {
            continue;
        }

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(TAKEOFF_ITEM_KEY);
        factory << nullptr;
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->mergeTo(annotation, factory.takeObject());
        ++count;
    }

    return count;
}

int PDFTakeoffItems::setInputs(PDFDocumentBuilder* builder,
                               const PDFDocument* document,
                               const std::vector<PDFObjectReference>& annotations,
                               const PDFTakeoffPropertyList& inputs)
{
    return document ? setInputs(builder, &document->getStorage(), annotations, inputs) : 0;
}

int PDFTakeoffItems::setInputs(PDFDocumentBuilder* builder,
                               const PDFObjectStorage* storage,
                               const std::vector<PDFObjectReference>& annotations,
                               const PDFTakeoffPropertyList& inputs)
{
    if (!builder || !storage)
    {
        return 0;
    }

    int count = 0;
    for (const PDFObjectReference& annotation : annotations)
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        const PDFTakeoffItemAssignment assignment = getAssignment(storage, dictionary);
        if (!assignment.isValid())
        {
            continue;
        }

        PDFTakeoffPropertyList newInputs = assignment.inputs;
        for (const PDFTakeoffProperty& input : inputs)
        {
            const QString key = PDFTakeoffItemsHelper::getNameKey(input.name);
            if (key.isEmpty())
            {
                continue;
            }

            auto it = std::find_if(newInputs.begin(), newInputs.end(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffItemsHelper::getNameKey(property.name) == key; });
            if (input.value.trimmed().isEmpty())
            {
                if (it != newInputs.end())
                {
                    newInputs.erase(it);
                }
            }
            else if (it != newInputs.end())
            {
                it->value = input.value.trimmed();
            }
            else
            {
                PDFTakeoffProperty newInput;
                newInput.name = input.name.trimmed();
                newInput.value = input.value.trimmed();
                newInputs.push_back(std::move(newInput));
            }
        }

        if (newInputs == assignment.inputs)
        {
            continue;
        }

        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(TAKEOFF_ITEM_KEY);
        factory.beginDictionary();
        factory.beginDictionaryItem("Inputs");
        if (newInputs.empty())
        {
            factory << nullptr;
        }
        else
        {
            PDFTakeoffItemsHelper::writeProperties(factory, newInputs, false);
        }
        factory.endDictionaryItem();
        factory.endDictionary();
        factory.endDictionaryItem();
        factory.endDictionary();

        // The item entry can be an indirect object, then the merge would replace the reference
        if (dictionary->get(TAKEOFF_ITEM_KEY).isReference())
        {
            const PDFObjectReference itemReference = dictionary->get(TAKEOFF_ITEM_KEY).getReference();
            PDFObjectFactory itemFactory;
            itemFactory.beginDictionary();
            itemFactory.beginDictionaryItem("Inputs");
            if (newInputs.empty())
            {
                itemFactory << nullptr;
            }
            else
            {
                PDFTakeoffItemsHelper::writeProperties(itemFactory, newInputs, false);
            }
            itemFactory.endDictionaryItem();
            itemFactory.endDictionary();
            builder->mergeTo(itemReference, itemFactory.takeObject());
        }
        else
        {
            builder->mergeTo(annotation, factory.takeObject());
        }
        ++count;
    }

    return count;
}

QString PDFTakeoffItems::validateProperties(const PDFTakeoffPropertyList& properties)
{
    std::set<QString> names;
    for (const PDFTakeoffProperty& property : properties)
    {
        const QString key = PDFTakeoffItemsHelper::getNameKey(property.name);
        if (key.isEmpty())
        {
            return PDFTranslationContext::tr("A property has no name.");
        }

        if (!names.insert(key).second)
        {
            return PDFTranslationContext::tr("Property '%1' is defined twice.").arg(property.name.trimmed());
        }

        // Built-in names win in the formulas, a property of such a name would be hidden
        const QString name = property.name.simplified();
        if (PDFTakeoffItemsHelper::isBuiltInName(name))
        {
            return PDFTranslationContext::tr("'%1' is a built-in name of the formulas, choose another name of the property.").arg(name);
        }

        if (property.isFormula())
        {
            const QString formula = property.getFormula();
            if (formula.isEmpty())
            {
                return PDFTranslationContext::tr("Formula of the property '%1' is empty.").arg(property.name.trimmed());
            }

            const PDFExpression expression = PDFExpression::parse(formula);
            if (!expression.isValid())
            {
                return PDFTranslationContext::tr("Formula of the property '%1': %2").arg(property.name.trimmed(), expression.getError());
            }
        }

        // A pick list is a list of values, a formula has no place in it
        if (property.hasChoices())
        {
            if (property.isFormula())
            {
                return PDFTranslationContext::tr("Property '%1' has a pick list, its value can't be a formula.").arg(property.name.trimmed());
            }

            for (const QString& choice : property.choices)
            {
                if (choice.startsWith(QChar('=')))
                {
                    return PDFTranslationContext::tr("Pick list of the property '%1' contains the formula '%2'.").arg(property.name.trimmed(), choice);
                }
            }

            if (!property.isAllowedValue(property.value))
            {
                return PDFTranslationContext::tr("Value '%1' of the property '%2' is not in its pick list (%3).").arg(property.value.trimmed(), property.name.trimmed(), property.getChoicesText());
            }
        }
    }

    return QString();
}

std::vector<PDFObjectReference> PDFTakeoffItems::getItemAnnotations(const PDFDocument* document, const QString& itemId)
{
    std::vector<PDFObjectReference> result;
    if (!document || itemId.isEmpty())
    {
        return result;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
            if (getAssignment(storage, dictionary).id == itemId)
            {
                result.push_back(annotation);
            }
        }
    }

    return result;
}

int PDFTakeoffItems::updateItemMarkups(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFTakeoffItem& item)
{
    return int(assignItem(builder, document, getItemAnnotations(document, item.id), item, true).size());
}

PDFObjectReference PDFTakeoffItems::createCountMarker(PDFDocumentBuilder* builder,
                                                      PDFObjectReference page,
                                                      QPointF center,
                                                      const PDFTakeoffItem& item,
                                                      int pageRotation,
                                                      const QString& author)
{
    if (!builder || !item.isValid())
    {
        return PDFObjectReference();
    }

    constexpr PDFReal borderWidth = 1.0;
    const PDFReal size = item.markerSize;
    const QRectF rect(center.x() - size * 0.5, center.y() - size * 0.5, size, size);
    const QString subject = item.name.trimmed();
    const QString contents = item.description.isEmpty() ? subject : QString("%1 - %2").arg(subject, item.description);

    PDFObjectReference annotation;
    switch (item.shape)
    {
        case PDFTakeoffMarkerShape::Square:
            annotation = builder->createAnnotationSquare(page, rect, borderWidth, item.color, item.color, author, subject, contents);
            break;

        case PDFTakeoffMarkerShape::Diamond:
        case PDFTakeoffMarkerShape::Triangle:
            annotation = builder->createAnnotationPolygon(page, PDFTakeoffItemsHelper::getShapePolygon(item.shape, rect, pageRotation), borderWidth, item.color, item.color, author, subject, contents);
            break;

        default:
            annotation = builder->createAnnotationCircle(page, rect, borderWidth, item.color, item.color, author, subject, contents);
            break;
    }

    // The marker is also a marker of the fixture count, so the count panel, the
    // legends and Find Similar treat it as the fixtures counted there
    PDFObjectFactory factory;
    factory.beginDictionary();
    factory.beginDictionaryItem(PDFTakeoffItemsHelper::FIXTURE_TYPE_KEY);
    factory << subject;
    factory.endDictionaryItem();
    if (!item.description.isEmpty())
    {
        factory.beginDictionaryItem(PDFTakeoffItemsHelper::FIXTURE_DESCRIPTION_KEY);
        factory << item.description;
        factory.endDictionaryItem();
    }
    factory.beginDictionaryItem(PDFTakeoffItemsHelper::FIXTURE_SHAPE_KEY);
    factory << WrapName(getShapeKey(item.shape).toLatin1());
    factory.endDictionaryItem();
    factory.beginDictionaryItem(PDFTakeoffItemsHelper::FIXTURE_SIZE_KEY);
    factory << size;
    factory.endDictionaryItem();
    factory.beginDictionaryItem("ca");
    factory << PDFTakeoffItemsHelper::MARKER_FILL_OPACITY;
    factory.endDictionaryItem();
    factory.endDictionary();
    builder->mergeTo(annotation, factory.takeObject());

    const PDFObjectStorage* storage = builder->getStorage();
    PDFTakeoffItemsHelper::writeItem(builder, storage->getDictionaryFromObject(storage->getObject(annotation)), annotation, item, false);
    return annotation;
}

std::vector<PDFObjectReference> PDFTakeoffItems::findNewAnnotations(const PDFDocument* oldDocument, const PDFDocument* newDocument)
{
    std::vector<PDFObjectReference> result;
    if (!oldDocument || !newDocument)
    {
        return result;
    }

    std::set<PDFObjectReference> oldAnnotations;
    const PDFCatalog* oldCatalog = oldDocument->getCatalog();
    for (size_t pageIndex = 0, pageCount = oldCatalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        const std::vector<PDFObjectReference>& annotations = oldCatalog->getPage(pageIndex)->getAnnotations();
        oldAnnotations.insert(annotations.cbegin(), annotations.cend());
    }

    const PDFCatalog* newCatalog = newDocument->getCatalog();
    for (size_t pageIndex = 0, pageCount = newCatalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotation : newCatalog->getPage(pageIndex)->getAnnotations())
        {
            if (!oldAnnotations.count(annotation))
            {
                result.push_back(annotation);
            }
        }
    }

    return result;
}

std::vector<PDFObjectReference> PDFTakeoffItems::assignToNewMarkups(PDFDocumentBuilder* builder,
                                                                    const PDFDocument* oldDocument,
                                                                    const PDFDocument* newDocument,
                                                                    const PDFTakeoffItem& item)
{
    std::vector<PDFObjectReference> candidates;
    if (!item.isValid())
    {
        return candidates;
    }

    const PDFObjectStorage* storage = newDocument ? &newDocument->getStorage() : nullptr;
    for (const PDFObjectReference& annotation : findNewAnnotations(oldDocument, newDocument))
    {
        const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotation));
        if (!dictionary || dictionary->hasKey(TAKEOFF_ITEM_KEY))
        {
            continue;
        }

        // Replies and popups are not markups of their own
        PDFAnnotationPtr parsedAnnotation = PDFAnnotation::parse(storage, annotation);
        const PDFMarkupAnnotation* markupAnnotation = parsedAnnotation ? parsedAnnotation->asMarkupAnnotation() : nullptr;
        if (!markupAnnotation || markupAnnotation->getInReplyTo().isValid())
        {
            continue;
        }

        // Only the markups of the tool of the item (measurements of its kind, count markers),
        // not pasted markups, clouds of the plan review, spaces or tables
        if (getItemKind(PDFMarkupsList::getMarkupKind(storage, annotation, true)) != item.kind)
        {
            continue;
        }

        candidates.push_back(annotation);
    }

    return assignItem(builder, newDocument, candidates, item, true);
}

PDFTakeoffItemList PDFTakeoffItems::getDocumentItems(const PDFDocument* document)
{
    PDFTakeoffItemList result;
    if (!document)
    {
        return result;
    }

    std::set<QString> ids;
    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        for (const PDFObjectReference& annotationReference : catalog->getPage(pageIndex)->getAnnotations())
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(storage->getObject(annotationReference));
            const PDFTakeoffItemAssignment assignment = getAssignment(storage, dictionary);
            if (!assignment.isValid() || assignment.kind == PDFTakeoffItemKind::LastKind || !ids.insert(assignment.id).second)
            {
                continue;
            }

            PDFTakeoffItem item;
            item.id = assignment.id;
            item.name = assignment.name;
            item.folder = assignment.folder;
            item.kind = assignment.kind;
            item.assemblyId = assignment.assemblyId;
            item.properties = assignment.properties;
            item.run = assignment.run;

            PDFDocumentDataLoaderDecorator loader(storage);
            const std::vector<PDFReal> color = loader.readNumberArrayFromDictionary(dictionary, "C");
            if (color.size() == 3)
            {
                item.color = QColor::fromRgbF(float(color[0]), float(color[1]), float(color[2]));
            }

            const QByteArray shapeKey = loader.readNameFromDictionary(dictionary, PDFTakeoffItemsHelper::FIXTURE_SHAPE_KEY);
            if (!shapeKey.isEmpty())
            {
                item.shape = getShapeFromKey(QString::fromLatin1(shapeKey));
            }

            const PDFReal size = loader.readNumberFromDictionary(dictionary, PDFTakeoffItemsHelper::FIXTURE_SIZE_KEY, 0.0);
            if (size >= 1.0)
            {
                item.markerSize = size;
            }

            result.push_back(std::move(item));
        }
    }

    return result;
}

PDFTakeoffItemList PDFTakeoffItems::createItemsFromMarkups(const PDFMarkupsListItems& markups,
                                                           const PDFTakeoffItemLibrary& library,
                                                           const PDFEstimateLibrary* estimateLibrary,
                                                           const QString& folder)
{
    PDFTakeoffItemList result;
    std::set<QString> usedKeys;

    for (const PDFMarkupsListItem& markup : markups)
    {
        if (!markup.takeoffItemId.isEmpty())
        {
            continue;
        }

        const PDFTakeoffItemKind kind = getItemKind(markup.kind);
        if (kind == PDFTakeoffItemKind::LastKind)
        {
            continue;
        }

        const QString name = markup.getLabel().trimmed();
        const QString key = QString("%1|%2").arg(getKindKey(kind), PDFTakeoffItemsHelper::getNameKey(name));
        if (name.isEmpty() || usedKeys.count(key))
        {
            continue;
        }
        usedKeys.insert(key);

        const PDFTakeoffItem* existingItem = library.findItemByName(name);
        if (existingItem && existingItem->kind == kind)
        {
            continue;
        }

        PDFTakeoffItem item;
        item.id = PDFEstimateLibrary::createId();
        item.name = name;
        item.folder = PDFTakeoffItemLibrary::normalizeFolder(folder);
        item.kind = kind;
        if (markup.color.isValid())
        {
            item.color = markup.color;
        }

        item.assemblyId = PDFTakeoffItems::findAssemblyForItem(estimateLibrary, name, kind);

        result.push_back(std::move(item));
    }

    std::stable_sort(result.begin(), result.end(), [](const PDFTakeoffItem& left, const PDFTakeoffItem& right)
    {
        if (left.kind != right.kind)
        {
            return left.kind < right.kind;
        }
        return PDFSpaces::compareNames(left.name, right.name) < 0;
    });

    return result;
}

std::vector<PDFObjectReference> PDFTakeoffItems::findMarkupsOfLabel(const PDFMarkupsListItems& markups, const PDFTakeoffItem& item)
{
    std::vector<PDFObjectReference> result;
    const QString key = PDFTakeoffItemsHelper::getNameKey(item.name);

    for (const PDFMarkupsListItem& markup : markups)
    {
        if (markup.takeoffItemId.isEmpty() && getItemKind(markup.kind) == item.kind && PDFTakeoffItemsHelper::getNameKey(markup.getLabel()) == key)
        {
            result.push_back(markup.annotation);
        }
    }

    return result;
}

PDFTakeoffItemKind PDFTakeoffItems::getItemKind(PDFMarkupKind markupKind)
{
    switch (markupKind)
    {
        case PDFMarkupKind::Count:
            return PDFTakeoffItemKind::Count;
        case PDFMarkupKind::Length:
            return PDFTakeoffItemKind::Length;
        case PDFMarkupKind::Area:
            return PDFTakeoffItemKind::Area;
        default:
            break;
    }

    return PDFTakeoffItemKind::LastKind;
}

QString PDFTakeoffItems::getKindName(PDFTakeoffItemKind kind)
{
    switch (kind)
    {
        case PDFTakeoffItemKind::Count:
            return PDFTranslationContext::tr("Count");
        case PDFTakeoffItemKind::Length:
            return PDFTranslationContext::tr("Length");
        case PDFTakeoffItemKind::Area:
            return PDFTranslationContext::tr("Area");
        default:
            break;
    }

    return QString();
}

QString PDFTakeoffItems::getKindKey(PDFTakeoffItemKind kind)
{
    switch (kind)
    {
        case PDFTakeoffItemKind::Count:
            return QStringLiteral("count");
        case PDFTakeoffItemKind::Length:
            return QStringLiteral("length");
        case PDFTakeoffItemKind::Area:
            return QStringLiteral("area");
        default:
            break;
    }

    return QString();
}

PDFTakeoffItemKind PDFTakeoffItems::getKindFromKey(const QString& key)
{
    for (int i = 0; i < int(PDFTakeoffItemKind::LastKind); ++i)
    {
        if (key.compare(getKindKey(PDFTakeoffItemKind(i)), Qt::CaseInsensitive) == 0)
        {
            return PDFTakeoffItemKind(i);
        }
    }

    return PDFTakeoffItemKind::LastKind;
}

QString PDFTakeoffItems::getShapeName(PDFTakeoffMarkerShape shape)
{
    switch (shape)
    {
        case PDFTakeoffMarkerShape::Circle:
            return PDFTranslationContext::tr("Circle");
        case PDFTakeoffMarkerShape::Square:
            return PDFTranslationContext::tr("Square");
        case PDFTakeoffMarkerShape::Diamond:
            return PDFTranslationContext::tr("Diamond");
        case PDFTakeoffMarkerShape::Triangle:
            return PDFTranslationContext::tr("Triangle");
        default:
            break;
    }

    return QString();
}

QString PDFTakeoffItems::getShapeKey(PDFTakeoffMarkerShape shape)
{
    switch (shape)
    {
        case PDFTakeoffMarkerShape::Square:
            return QStringLiteral("Square");
        case PDFTakeoffMarkerShape::Diamond:
            return QStringLiteral("Diamond");
        case PDFTakeoffMarkerShape::Triangle:
            return QStringLiteral("Triangle");
        default:
            break;
    }

    return QStringLiteral("Circle");
}

PDFTakeoffMarkerShape PDFTakeoffItems::getShapeFromKey(const QString& key)
{
    for (int i = 0; i < int(PDFTakeoffMarkerShape::LastShape); ++i)
    {
        if (key.compare(getShapeKey(PDFTakeoffMarkerShape(i)), Qt::CaseInsensitive) == 0)
        {
            return PDFTakeoffMarkerShape(i);
        }
    }

    return PDFTakeoffMarkerShape::Circle;
}

QString PDFTakeoffItems::findAssemblyForItem(const PDFEstimateLibrary* estimateLibrary, const QString& name, PDFTakeoffItemKind kind)
{
    if (!estimateLibrary)
    {
        return QString();
    }

    const std::vector<const PDFAssembly*> assemblies = estimateLibrary->findAssembliesByName(name);
    if (assemblies.size() != 1)
    {
        return QString();
    }

    const PDFAssembly* assembly = assemblies.front();
    const bool basisMatches = (kind == PDFTakeoffItemKind::Count && assembly->basis == PDFAssemblyBasis::Count) ||
                              (kind == PDFTakeoffItemKind::Length && assembly->basis == PDFAssemblyBasis::Length) ||
                              (kind == PDFTakeoffItemKind::Area && assembly->basis == PDFAssemblyBasis::Area);
    return basisMatches ? assembly->id : QString();
}

QJsonObject PDFTakeoffItems::createLibraryDescription(const PDFTakeoffItemLibrary& library, const PDFEstimateLibrary* estimateLibrary)
{
    QStringList folders = library.getAllFolders();
    folders.prepend(QString());

    QJsonArray itemsArray;
    for (const QString& folder : std::as_const(folders))
    {
        for (const PDFTakeoffItem* item : library.getItemsOfFolder(folder))
        {
            QJsonObject object;
            object["id"] = item->id;
            object["name"] = item->name;
            object["path"] = item->getPath();
            object["kind"] = getKindKey(item->kind);
            if (!item->description.isEmpty())
            {
                object["description"] = item->description;
            }

            const PDFAssembly* assembly = estimateLibrary ? estimateLibrary->findAssembly(item->assemblyId) : nullptr;
            if (assembly)
            {
                object["assembly"] = assembly->name;
                object["unitPrice"] = estimateLibrary->getUnitPrice(*assembly);
            }

            if (!item->properties.empty())
            {
                QJsonArray propertiesArray;
                for (const PDFTakeoffProperty& property : item->properties)
                {
                    propertiesArray.append(property.toJson());
                }
                object["properties"] = propertiesArray;
            }

            itemsArray.append(object);
        }
    }

    QJsonObject result;
    result["items"] = itemsArray;
    return result;
}

PDFTakeoffFormulaContext::PDFTakeoffFormulaContext(const PDFMarkupsListItem& markup) :
    m_markup(&markup),
    m_properties(getEffectiveProperties(markup.takeoffProperties, markup.takeoffInputs))
{
    const bool isArea = markup.kind == PDFMarkupKind::Area && markup.hasArea();
    const bool isLength = markup.kind == PDFMarkupKind::Length && markup.hasLength();
    PDFTakeoffProperty volume = PDFTakeoffSlope::getVolumeProperty(m_properties, isLength, isArea,
                                                                   PDFTakeoffSlope::isMetricUnit(isArea ? markup.areaUnit : markup.lengthUnit));
    if (!volume.name.isEmpty())
    {
        m_properties.push_back(std::move(volume));
    }

    // Members and tiles of joists and grids are quantities of the takeoff
    auto addQuantity = [this](const QString& name)
    {
        const QString key = PDFTakeoffItemsHelper::getNameKey(name);
        if (std::none_of(m_properties.cbegin(), m_properties.cend(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffItemsHelper::getNameKey(property.name) == key; }))
        {
            m_properties.push_back(PDFTakeoffProperty{ name, QString("= [%1]").arg(name), PDFTranslationContext::tr("ea"), QStringList() });
        }
    };
    if (markup.layoutMembers > 0)
    {
        addQuantity(QStringLiteral("Members"));
    }
    if (markup.layoutTiles > 0)
    {
        addQuantity(QStringLiteral("Tiles"));
    }
}

PDFTakeoffFormulaContext::PDFTakeoffFormulaContext(const PDFMarkupsSummaryItem& row) :
    m_row(&row),
    m_properties(row.takeoffProperties)
{
    const bool isArea = row.kind == PDFMarkupKind::Area && row.hasArea;
    const bool isLength = row.kind == PDFMarkupKind::Length && row.hasLength;
    PDFTakeoffProperty volume = PDFTakeoffSlope::getVolumeProperty(m_properties, isLength, isArea,
                                                                   PDFTakeoffSlope::isMetricUnit(isArea ? row.areaUnit : row.lengthUnit));
    if (!volume.name.isEmpty())
    {
        m_properties.push_back(std::move(volume));
    }
}

void PDFTakeoffFormulaContext::setQuantity(PDFReal quantity)
{
    if (quantity != m_quantity && !(std::isnan(quantity) && std::isnan(m_quantity)))
    {
        m_quantity = quantity;
        m_propertyCache.clear();
    }
}

PDFTakeoffPropertyList PDFTakeoffFormulaContext::getEffectiveProperties(const PDFTakeoffPropertyList& properties, const PDFTakeoffPropertyList& inputs)
{
    PDFTakeoffPropertyList result = properties;
    for (const PDFTakeoffProperty& input : inputs)
    {
        const QString key = PDFTakeoffItemsHelper::getNameKey(input.name);
        auto it = std::find_if(result.begin(), result.end(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffItemsHelper::getNameKey(property.name) == key; });
        if (it != result.end())
        {
            it->value = input.value;
        }
        else if (!key.isEmpty())
        {
            result.push_back(input);
        }
    }
    return result;
}

PDFTakeoffFormulaContext::Value PDFTakeoffFormulaContext::getPlainValue(const QString& value)
{
    const QString trimmedValue = value.trimmed();
    if (trimmedValue.isEmpty())
    {
        return Value::createBlank();
    }

    PDFReal number = 0.0;
    const Value textValue = Value::createText(trimmedValue);
    if (textValue.toNumber(number))
    {
        return Value::createNumber(number);
    }

    return textValue;
}

const PDFExpression& PDFTakeoffFormulaContext::getExpression(const QString& formula) const
{
    auto it = m_expressions.find(formula);
    if (it == m_expressions.end())
    {
        it = m_expressions.emplace(formula, PDFExpression::parse(formula)).first;
    }
    return it->second;
}

PDFTakeoffFormulaContext::Value PDFTakeoffFormulaContext::evaluate(const QString& formula) const
{
    const QString trimmedFormula = formula.trimmed();
    if (trimmedFormula.isEmpty())
    {
        return Value::createBlank();
    }

    const PDFExpression& expression = getExpression(trimmedFormula);
    if (!expression.isValid())
    {
        return Value::createError(expression.getError());
    }

    return expression.evaluate([this](const QString& name) { return getVariable(name); });
}

PDFTakeoffFormulaContext::Value PDFTakeoffFormulaContext::getQuantityValue(const QString& key, bool& found) const
{
    found = true;
    if (key == QLatin1String("qty") || key == QLatin1String("quantity"))
    {
        return std::isnan(m_quantity) ? Value::createBlank() : Value::createNumber(m_quantity);
    }

    if (m_markup)
    {
        return PDFMarkupColumnSet::getBuiltInValue(*m_markup, key, found);
    }

    Q_ASSERT(m_row);
    const PDFMarkupsSummaryItem& row = *m_row;
    auto number = [](bool hasValue, PDFReal value) { return hasValue ? Value::createNumber(value) : Value::createBlank(); };
    auto length = [&](const QString& unit)
    {
        PDFReal result = 0.0;
        return row.hasLength && PDFEstimator::convertLength(row.length, row.lengthUnit, unit, result) ? Value::createNumber(result) : Value::createBlank();
    };
    auto perimeter = [&](const QString& unit) { return row.hasArea ? length(unit) : Value::createBlank(); };
    auto area = [&](const QString& unit)
    {
        PDFReal result = 0.0;
        return row.hasArea && PDFEstimator::convertArea(row.area, row.areaUnit, unit, result) ? Value::createNumber(result) : Value::createBlank();
    };

    if (key == QLatin1String("length")) { return number(row.hasLength, row.length); }
    if (key == QLatin1String("perimeter")) { return number(row.hasArea && row.hasLength, row.length); }
    if (key == QLatin1String("area")) { return number(row.hasArea, row.area); }
    if (key == QLatin1String("count")) { return Value::createNumber(PDFReal(row.count)); }
    if (key == QLatin1String("drops")) { return Value::createNumber(PDFReal(row.drops)); }
    if (key == QLatin1String("lengthft")) { return length(QStringLiteral("ft")); }
    if (key == QLatin1String("perimeterft")) { return perimeter(QStringLiteral("ft")); }
    if (key == QLatin1String("areasqft")) { return area(QStringLiteral("sq ft")); }
    if (key == QLatin1String("lengthm")) { return length(QStringLiteral("m")); }
    if (key == QLatin1String("perimeterm")) { return perimeter(QStringLiteral("m")); }
    if (key == QLatin1String("areasqm")) { return area(QStringLiteral("sq m")); }
    if (key == QLatin1String("type")) { return row.label.isEmpty() ? Value::createBlank() : Value::createText(row.label); }
    if (key == QLatin1String("space")) { return row.space.isEmpty() ? Value::createBlank() : Value::createText(row.space); }

    found = false;
    return Value::createBlank();
}

PDFTakeoffFormulaContext::Value PDFTakeoffFormulaContext::getColumnValue(const QString& name, bool& found) const
{
    found = false;
    const PDFMarkupColumnsPtr& columns = m_markup ? m_markup->columns : m_row->columns;
    if (!columns)
    {
        return Value::createBlank();
    }

    const QString key = PDFTakeoffItemsHelper::getNameKey(name);
    for (size_t i = 0; i < columns->size(); ++i)
    {
        if (PDFTakeoffItemsHelper::getNameKey((*columns)[i].name) != key)
        {
            continue;
        }

        found = true;
        if (m_markup)
        {
            if (i >= m_markup->columnValues.size() || !m_markup->columnValues[i].applies)
            {
                return Value::createBlank();
            }

            const PDFMarkupColumnValue& columnValue = m_markup->columnValues[i];
            if (!columnValue.error.isEmpty())
            {
                return Value::createError(columnValue.error);
            }
            if (columnValue.hasNumber())
            {
                return Value::createNumber(columnValue.number);
            }
            return columnValue.text.isEmpty() ? Value::createBlank() : Value::createText(columnValue.text);
        }

        const PDFReal total = i < m_row->columnTotals.size() ? m_row->columnTotals[i] : qQNaN();
        return std::isnan(total) ? Value::createBlank() : Value::createNumber(total);
    }

    return Value::createBlank();
}

PDFTakeoffFormulaContext::Value PDFTakeoffFormulaContext::getPropertyValue(const QString& propertyName, bool& found) const
{
    const QString key = PDFTakeoffItemsHelper::getNameKey(propertyName);
    auto it = std::find_if(m_properties.cbegin(), m_properties.cend(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffItemsHelper::getNameKey(property.name) == key; });
    found = it != m_properties.cend();
    if (!found)
    {
        return Value::createBlank();
    }

    if (!it->isFormula())
    {
        return getPlainValue(it->value);
    }

    auto cacheIt = m_propertyCache.find(key);
    if (cacheIt != m_propertyCache.cend())
    {
        return cacheIt->second;
    }

    if (m_evaluatingProperties.count(key))
    {
        return Value::createError(PDFTranslationContext::tr("Circular reference of the property '%1'").arg(it->name));
    }

    m_evaluatingProperties.insert(key);
    Value value = evaluate(it->getFormula());
    m_evaluatingProperties.erase(key);

    if (value.isError() && !value.text.startsWith(it->name))
    {
        value = Value::createError(QString("%1: %2").arg(it->name, value.text));
    }

    m_propertyCache[key] = value;
    return value;
}

PDFTakeoffFormulaContext::Value PDFTakeoffFormulaContext::getVariable(const QString& name) const
{
    const QString key = name.simplified().toLower();

    bool found = false;
    Value value = getQuantityValue(key, found);
    if (found)
    {
        return value;
    }

    value = getPropertyValue(name, found);
    if (found)
    {
        return value;
    }

    value = getColumnValue(name, found);
    if (found)
    {
        return value;
    }

    // Other built-in names of the markups (sheet, layer, author, ...) are blank for a row
    if (m_row && PDFMarkupColumnSet::getBuiltInNames().contains(name.simplified(), Qt::CaseInsensitive))
    {
        return Value::createBlank();
    }

    return Value::createError(PDFTranslationContext::tr("Unknown name '%1'").arg(name));
}

bool PDFTakeoffSlope::parseSlope(const QString& text, PDFReal& grade)
{
    grade = 0.0;
    QString slope = text.simplified().toLower();
    slope.remove(QChar(' '));
    if (slope.isEmpty())
    {
        return true;
    }

    // A decimal comma is accepted too (8,5 %)
    auto toNumber = [](QString value, PDFReal& number)
    {
        value.replace(QChar(','), QChar('.'));
        bool ok = false;
        number = value.toDouble(&ok);
        return ok && std::isfinite(number);
    };

    PDFReal value = 0.0;
    for (const QString& suffix : { QStringLiteral("°"), QStringLiteral("degrees"), QStringLiteral("degree"), QStringLiteral("deg") })
    {
        if (slope.endsWith(suffix))
        {
            if (!toNumber(slope.chopped(suffix.size()), value) || value < 0.0 || value >= 90.0)
            {
                return false;
            }
            grade = std::tan(qDegreesToRadians(value));
            return true;
        }
    }

    if (slope.endsWith(QChar('%')))
    {
        slope.chop(1);
    }
    else
    {
        // Pitch rise/run (6/12) or a ratio of the civil drawings: the larger number is the
        // horizontal run, so 3:1 (embankment), 1:12 (ramp) and 4:12 (pitch) are all slopes
        // of less than 45 degrees - a steeper slope is written as a percent or an angle
        for (QChar separator : { QChar('/'), QChar(':') })
        {
            const QStringList parts = slope.split(separator);
            if (parts.size() == 1)
            {
                continue;
            }

            PDFReal first = 0.0;
            PDFReal second = 0.0;
            if (parts.size() != 2 || !toNumber(parts[0], first) || !toNumber(parts[1], second) || first < 0.0 || second < 0.0)
            {
                return false;
            }

            // A ratio written with a colon is the run to the rise of the side slopes (3:1, 0.5:1),
            // the larger number is the run, when the ratio starts with the rise (ramps 1:12, pitches 4:12)
            const bool isRatio = separator == QChar(':');
            const bool isRunFirst = isRatio && (first >= second || (first < 1.0 && second == 1.0));
            const PDFReal rise = isRunFirst ? second : first;
            const PDFReal run = isRunFirst ? first : second;
            if (run <= 0.0 || (isRatio && first <= 0.0))
            {
                return false;
            }
            grade = rise / run;
            return true;
        }
    }

    // Percent (a plain number is a percent too)
    if (!toNumber(slope, value) || value < 0.0)
    {
        return false;
    }
    grade = value / 100.0;
    return true;
}

QString PDFTakeoffSlope::getGradeText(PDFReal grade)
{
    const PDFReal percent = grade * 100.0;
    const PDFReal angle = qRadiansToDegrees(std::atan(grade));
    return QString("%1 % (%2°)").arg(QString::number(percent, 'g', percent < 1000.0 ? 4 : 6), QString::number(angle, 'f', 1));
}

void PDFTakeoffSlope::applySlopes(PDFMarkupsListItems& items)
{
    for (PDFMarkupsListItem& item : items)
    {
        // Measured values are restored from the plan values first, so the slopes can be applied again
        if (!std::isnan(item.planLength))
        {
            item.length = item.planLength;
        }
        if (!std::isnan(item.planArea))
        {
            item.area = item.planArea;
        }
        item.slopeGrade = 0.0;

        const bool isLength = item.kind == PDFMarkupKind::Length && item.hasLength();
        const bool isArea = item.kind == PDFMarkupKind::Area && item.hasArea();
        if ((!isLength && !isArea) || (item.takeoffProperties.empty() && item.takeoffInputs.empty()))
        {
            continue;
        }

        PDFTakeoffFormulaContext context(item);
        bool found = false;
        const PDFExpression::Value value = context.getPropertyValue(QString::fromLatin1(SLOPE_PROPERTY), found);
        if (!found)
        {
            continue;
        }

        PDFReal grade = 0.0;
        if (value.isNumber())
        {
            // A number is in the unit of the property (Slope (deg)), otherwise in percent. A line drawn
            // downhill is as long as the same line drawn uphill.
            const QString key = PDFTakeoffItemsHelper::getNameKey(QString::fromLatin1(SLOPE_PROPERTY));
            auto it = std::find_if(item.takeoffProperties.cbegin(), item.takeoffProperties.cend(), [&key](const PDFTakeoffProperty& property) { return PDFTakeoffItemsHelper::getNameKey(property.name) == key; });
            const QString unit = it != item.takeoffProperties.cend() ? it->unit.simplified() : QString();
            const PDFReal number = std::abs(value.number);
            if (unit.isEmpty() || !parseSlope(QString::number(number, 'g', 15) + unit, grade))
            {
                grade = number / 100.0;
            }
        }
        else if (!value.isText() || !parseSlope(value.text, grade))
        {
            continue;
        }

        if (!std::isfinite(grade) || grade <= 0.0)
        {
            continue;
        }

        const PDFReal factor = getSlopeFactor(grade);
        item.slopeGrade = grade;
        if (isArea)
        {
            // Area of the pitched surface, the perimeter stays as drawn
            item.area *= factor;
        }
        else
        {
            item.length *= factor;
        }
    }
}

bool PDFTakeoffSlope::isVolumeUnit(const QString& unit)
{
    QString key = unit.simplified().toLower();
    key.remove(QChar(' '));
    key.remove(QChar('.'));
    static const QStringList units = { "cy", "cuyd", "cuyds", "yd3", "yd³", "cubicyard", "cubicyards", "cf", "cuft", "ft3", "ft³", "cubicfeet", "cubicfoot",
                                       "m3", "m³", "cum", "cubicmeter", "cubicmeters", "cubicmetre", "cubicmetres", "bcy", "lcy", "ccy" };
    return units.contains(key);
}

bool PDFTakeoffSlope::isMetricUnit(const QString& unit)
{
    QString key = unit.simplified().toLower();
    key.remove(QChar(' '));
    key.remove(QChar('.'));
    key.remove(QStringLiteral("sq"));
    key.remove(QChar('2'));
    key.remove(QChar(u'²'));
    return key == "m" || key == "cm" || key == "mm" || key == "km" || key == "ha" || key == "hectare" || key == "hectares";
}

PDFTakeoffProperty PDFTakeoffSlope::getVolumeProperty(const PDFTakeoffPropertyList& properties, bool hasLength, bool hasArea, bool metric)
{
    if (!hasLength && !hasArea)
    {
        return PDFTakeoffProperty();
    }

    const PDFTakeoffProperty* depth = nullptr;
    const PDFTakeoffProperty* width = nullptr;
    for (const PDFTakeoffProperty& property : properties)
    {
        const QString key = PDFTakeoffItemsHelper::getNameKey(property.name);
        if (key == PDFTakeoffItemsHelper::getNameKey(QString::fromLatin1(VOLUME_PROPERTY)) || (property.isFormula() && isVolumeUnit(property.unit)))
        {
            // The item computes its volume by itself (trench spoil, concrete of a base)
            return PDFTakeoffProperty();
        }

        if (key == PDFTakeoffItemsHelper::getNameKey(QString::fromLatin1(DEPTH_PROPERTY)))
        {
            depth = &property;
        }
        else if (key == PDFTakeoffItemsHelper::getNameKey(QString::fromLatin1(WIDTH_PROPERTY)))
        {
            width = &property;
        }
    }

    if (!depth || depth->value.trimmed().isEmpty() || (!hasArea && (!width || width->value.trimmed().isEmpty())))
    {
        return PDFTakeoffProperty();
    }

    // Conversion of a dimension in its unit to feet (or meters); an empty unit is the unit of the drawing.
    // A dimension in a unit of the other system (a depth in cm on a sheet measured in feet) is converted too.
    auto getFactor = [metric](const QString& unit, QString& factor)
    {
        QString key = unit.simplified().toLower();
        key.remove(QChar('.'));
        if (key.isEmpty())
        {
            factor = QString();
            return true;
        }

        static constexpr PDFReal METERS_PER_FOOT = 0.3048;
        static const std::vector<std::pair<QStringList, PDFReal>> feet = { { { "ft", "feet", "foot", "'" }, 1.0 }, { { "in", "inch", "inches", "\"" }, 1.0 / 12.0 }, { { "yd", "yard", "yards" }, 3.0 } };
        static const std::vector<std::pair<QStringList, PDFReal>> meters = { { { "m", "meter", "meters", "metre", "metres" }, 1.0 }, { { "cm" }, 0.01 }, { { "mm" }, 0.001 } };
        for (const bool isMetricUnit : { metric, !metric })
        {
            for (const auto& [names, unitValue] : (isMetricUnit ? meters : feet))
            {
                if (names.contains(key))
                {
                    PDFReal value = unitValue;
                    if (isMetricUnit != metric)
                    {
                        value = metric ? value * METERS_PER_FOOT : value / METERS_PER_FOOT;
                    }
                    factor = value == 1.0 ? QString() : QString(" * %1").arg(QString::number(value, 'g', 17));
                    return true;
                }
            }
        }
        return false;
    };

    QString depthFactor;
    QString widthFactor;
    if (!getFactor(depth->unit, depthFactor) || (!hasArea && !getFactor(width->unit, widthFactor)))
    {
        return PDFTakeoffProperty();
    }

    PDFTakeoffProperty volume;
    volume.name = QString::fromLatin1(VOLUME_PROPERTY);
    if (metric)
    {
        volume.unit = QStringLiteral("m³");
        volume.value = hasArea ? QString("= [AreaSqM] * [%1]%2").arg(depth->name, depthFactor)
                               : QString("= [LengthM] * [%1]%2 * [%3]%4").arg(width->name, widthFactor, depth->name, depthFactor);
    }
    else
    {
        volume.unit = QStringLiteral("CY");
        volume.value = hasArea ? QString("= [AreaSqFt] * [%1]%2 / 27").arg(depth->name, depthFactor)
                               : QString("= [LengthFt] * [%1]%2 * [%3]%4 / 27").arg(width->name, widthFactor, depth->name, depthFactor);
    }
    return volume;
}

}   // namespace pdf
