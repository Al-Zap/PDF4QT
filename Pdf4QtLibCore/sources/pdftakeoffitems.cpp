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
#include "pdfannotation.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdfestimate.h"
#include "pdfspaces.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <numbers>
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
    static void writeItem(PDFDocumentBuilder* builder, const PDFDictionary* dictionary, PDFObjectReference annotation, const PDFTakeoffItem& item, bool restyle);

    /// Returns the key of a name for comparing (case and spaces ignored)
    static QString getNameKey(const QString& name);

    /// Returns the outline of a polygonal marker shape
    static QPolygonF getShapePolygon(PDFTakeoffMarkerShape shape, const QRectF& rect, int pageRotation);
};

QString PDFTakeoffItemsHelper::getNameKey(const QString& name)
{
    return name.simplified().remove(QChar(' ')).toCaseFolded();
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
    factory.endDictionary();
    factory.endDictionaryItem();

    factory.beginDictionaryItem("Subj");
    factory << item.name.trimmed();
    factory.endDictionaryItem();

    // Count markers of the fixture count are counted by the fixture type
    if (dictionary->hasKey(FIXTURE_TYPE_KEY))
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
    return object;
}

PDFTakeoffItem PDFTakeoffItem::fromJson(const QJsonObject& object)
{
    PDFTakeoffItem item;
    item.id = object["id"].toString();
    item.name = object["name"].toString().trimmed();
    item.kind = PDFTakeoffItems::getKindFromKey(object["kind"].toString());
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
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("takeoff-items.json"));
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

    auto addItem = [&](const QString& name, const QString& folder, PDFTakeoffItemKind kind, QColor color, PDFTakeoffMarkerShape shape, const QString& description)
    {
        PDFTakeoffItem item;
        item.id = PDFEstimateLibrary::createId();
        item.name = name;
        item.folder = normalizeFolder(folder);
        item.kind = kind;
        item.color = color;
        item.shape = shape;
        item.description = description;

        item.assemblyId = PDFTakeoffItems::findAssemblyForItem(estimateLibrary, name, kind);

        library.items.push_back(std::move(item));
    };

    const QString siteLighting = PDFTranslationContext::tr("Site Lighting");
    const QString siteWork = PDFTranslationContext::tr("Site Work");

    addItem(QStringLiteral("SL1"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Poles"), PDFTakeoffItemKind::Count, QColor(220, 30, 30), PDFTakeoffMarkerShape::Circle,
            PDFTranslationContext::tr("Pole light with the base"));
    addItem(QStringLiteral("WP1"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Building Mounted"), PDFTakeoffItemKind::Count, QColor(30, 90, 220), PDFTakeoffMarkerShape::Triangle,
            PDFTranslationContext::tr("Wall pack"));
    addItem(PDFTranslationContext::tr("Pull Box"), siteLighting + QStringLiteral("/") + PDFTranslationContext::tr("Boxes"), PDFTakeoffItemKind::Count, QColor(140, 60, 180), PDFTakeoffMarkerShape::Square,
            QString());
    addItem(PDFTranslationContext::tr("Trench"), siteWork + QStringLiteral("/") + PDFTranslationContext::tr("Trenching"), PDFTakeoffItemKind::Length, QColor(230, 120, 0), PDFTakeoffMarkerShape::Circle,
            PDFTranslationContext::tr("Trench with conduit and wire"));
    addItem(PDFTranslationContext::tr("Asphalt Restoration"), siteWork + QStringLiteral("/") + PDFTranslationContext::tr("Restoration"), PDFTakeoffItemKind::Area, QColor(90, 90, 90), PDFTakeoffMarkerShape::Circle,
            QString());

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

            itemsArray.append(object);
        }
    }

    QJsonObject result;
    result["items"] = itemsArray;
    return result;
}

}   // namespace pdf
