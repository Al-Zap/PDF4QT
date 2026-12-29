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

#include "pdftypicalmultipliers.h"
#include "pdfdocument.h"
#include "pdfdocumentbuilder.h"
#include "pdftakeoffitems.h"

#include <algorithm>
#include <set>

namespace pdf
{

class PDFTypicalMultipliersHelper
{
public:
    PDFTypicalMultipliersHelper() = delete;

    /// Writes the multiplier into the dictionary of the object (page or annotation)
    static void writeMultiplier(PDFDocumentBuilder* builder, PDFObjectReference reference, int multiplier)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(PDFTypicalMultipliers::MULTIPLIER_KEY);
        if (multiplier == 1)
        {
            factory << nullptr;
        }
        else
        {
            factory << PDFInteger(multiplier);
        }
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->mergeTo(reference, factory.takeObject());
    }

    static const PDFDictionary* getCatalogDictionary(const PDFObjectStorage* storage)
    {
        const PDFDictionary* trailerDictionary = storage->getDictionaryFromObject(storage->getTrailerDictionary());
        return trailerDictionary ? storage->getDictionaryFromObject(trailerDictionary->get("Root")) : nullptr;
    }

    /// Reads the multipliers of the takeoff items from the catalog
    static std::vector<PDFTypicalMultipliers::ItemMultiplier> readItems(const PDFObjectStorage* storage)
    {
        std::vector<PDFTypicalMultipliers::ItemMultiplier> items;
        const PDFDictionary* catalogDictionary = getCatalogDictionary(storage);
        if (!catalogDictionary)
        {
            return items;
        }

        PDFDocumentDataLoaderDecorator loader(storage);
        const PDFObject& itemsObject = storage->getObject(catalogDictionary->get(PDFTypicalMultipliers::ITEM_MULTIPLIERS_KEY));
        const PDFArray* array = itemsObject.isArray() ? itemsObject.getArray() : nullptr;
        for (size_t i = 0, count = array ? array->getCount() : 0; i < count; ++i)
        {
            const PDFDictionary* dictionary = storage->getDictionaryFromObject(array->getItem(i));
            if (!dictionary)
            {
                continue;
            }

            PDFTypicalMultipliers::ItemMultiplier item;
            item.id = loader.readTextStringFromDictionary(dictionary, "ID", QString()).trimmed();
            item.name = loader.readTextStringFromDictionary(dictionary, "Name", QString()).trimmed();
            item.multiplier = PDFTypicalMultipliers::normalize(loader.readIntegerFromDictionary(dictionary, "Multiplier", 1));

            const bool isDuplicate = std::any_of(items.cbegin(), items.cend(), [&item](const auto& other) { return other.id == item.id; });
            if (!item.id.isEmpty() && item.multiplier != 1 && !isDuplicate)
            {
                items.push_back(std::move(item));
            }
        }

        return items;
    }

    /// Writes the multipliers of the takeoff items into the catalog
    static void writeItems(PDFDocumentBuilder* builder, const std::vector<PDFTypicalMultipliers::ItemMultiplier>& items)
    {
        PDFObjectFactory factory;
        factory.beginDictionary();
        factory.beginDictionaryItem(PDFTypicalMultipliers::ITEM_MULTIPLIERS_KEY);
        if (items.empty())
        {
            factory << nullptr;
        }
        else
        {
            factory.beginArray();
            for (const PDFTypicalMultipliers::ItemMultiplier& item : items)
            {
                factory.beginDictionary();
                factory.beginDictionaryItem("ID");
                factory << item.id;
                factory.endDictionaryItem();
                factory.beginDictionaryItem("Name");
                factory << item.name;
                factory.endDictionaryItem();
                factory.beginDictionaryItem("Multiplier");
                factory << PDFInteger(item.multiplier);
                factory.endDictionaryItem();
                factory.endDictionary();
            }
            factory.endArray();
        }
        factory.endDictionaryItem();
        factory.endDictionary();
        builder->mergeTo(builder->getCatalogReference(), factory.takeObject());
    }
};

PDFTypicalMultipliers PDFTypicalMultipliers::read(const PDFDocument* document, const PDFSpaceList* spaces)
{
    PDFTypicalMultipliers multipliers;
    if (!document)
    {
        return multipliers;
    }

    const PDFObjectStorage* storage = &document->getStorage();
    const PDFCatalog* catalog = document->getCatalog();

    // Sheets
    const size_t pageCount = catalog->getPageCount();
    multipliers.m_sheets.assign(pageCount, 1);
    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        const PDFDictionary* pageDictionary = storage->getDictionaryFromObject(storage->getObject(page->getPageReference()));
        multipliers.m_sheets[pageIndex] = readMultiplier(storage, pageDictionary);
    }

    // Spaces - the first space of the name with a multiplier gives the multiplier
    PDFSpaceList collectedSpaces;
    if (!spaces)
    {
        collectedSpaces = PDFSpaces::collect(document);
        spaces = &collectedSpaces;
    }
    for (const PDFSpace& space : *spaces)
    {
        const int multiplier = readMultiplier(storage, storage->getDictionaryFromObject(storage->getObject(space.annotation)));
        if (multiplier != 1 && !multipliers.m_spaces.count(space.name))
        {
            multipliers.m_spaces[space.name] = multiplier;
        }
    }

    // Takeoff items
    multipliers.m_items = PDFTypicalMultipliersHelper::readItems(storage);

    return multipliers;
}

bool PDFTypicalMultipliers::isEmpty() const
{
    return m_spaces.empty() && m_items.empty() && std::all_of(m_sheets.cbegin(), m_sheets.cend(), [](int multiplier) { return multiplier == 1; });
}

int PDFTypicalMultipliers::getSheetMultiplier(PDFInteger pageIndex) const
{
    return pageIndex >= 0 && pageIndex < PDFInteger(m_sheets.size()) ? m_sheets[size_t(pageIndex)] : 1;
}

int PDFTypicalMultipliers::getSpaceMultiplier(const QString& spaceName) const
{
    auto it = m_spaces.find(spaceName);
    return it != m_spaces.cend() ? it->second : 1;
}

int PDFTypicalMultipliers::getItemMultiplier(const QString& itemId) const
{
    auto it = std::find_if(m_items.cbegin(), m_items.cend(), [&itemId](const ItemMultiplier& item) { return item.id == itemId; });
    return it != m_items.cend() ? it->multiplier : 1;
}

int PDFTypicalMultipliers::getMultiplier(PDFInteger pageIndex, const QString& spaceName, const QString& itemId) const
{
    qint64 multiplier = getSheetMultiplier(pageIndex);
    if (!spaceName.isEmpty())
    {
        multiplier *= getSpaceMultiplier(spaceName);
    }
    if (!itemId.isEmpty())
    {
        multiplier *= getItemMultiplier(itemId);
    }
    return int(qBound(qint64(1), multiplier, qint64(MAX_MULTIPLIER)));
}

QString PDFTypicalMultipliers::formatMultiplier(int multiplier)
{
    return PDFTranslationContext::tr("x%1").arg(multiplier);
}

int PDFTypicalMultipliers::normalize(PDFInteger multiplier)
{
    return int(qBound(PDFInteger(1), multiplier, PDFInteger(MAX_MULTIPLIER)));
}

int PDFTypicalMultipliers::readMultiplier(const PDFObjectStorage* storage, const PDFDictionary* dictionary)
{
    if (!storage || !dictionary)
    {
        return 1;
    }

    PDFDocumentDataLoaderDecorator loader(storage);
    return normalize(loader.readIntegerFromDictionary(dictionary, MULTIPLIER_KEY, 1));
}

void PDFTypicalMultipliers::setSheetMultiplier(PDFDocumentBuilder* builder, PDFObjectReference page, int multiplier)
{
    if (page.isValid())
    {
        PDFTypicalMultipliersHelper::writeMultiplier(builder, page, normalize(multiplier));
    }
}

int PDFTypicalMultipliers::setSpaceMultiplier(PDFDocumentBuilder* builder, const PDFSpaceList& spaces, const QString& spaceName, int multiplier)
{
    int count = 0;
    multiplier = normalize(multiplier);
    const PDFObjectStorage* storage = builder->getStorage();
    for (const PDFSpace& space : spaces)
    {
        if (space.name != spaceName)
        {
            continue;
        }

        if (readMultiplier(storage, storage->getDictionaryFromObject(storage->getObject(space.annotation))) != multiplier)
        {
            PDFTypicalMultipliersHelper::writeMultiplier(builder, space.annotation, multiplier);
            ++count;
        }
    }
    return count;
}

void PDFTypicalMultipliers::setItemMultiplier(PDFDocumentBuilder* builder, const QString& itemId, const QString& itemName, int multiplier)
{
    if (itemId.isEmpty())
    {
        return;
    }

    std::vector<ItemMultiplier> items = PDFTypicalMultipliersHelper::readItems(builder->getStorage());
    auto it = std::find_if(items.begin(), items.end(), [&itemId](const ItemMultiplier& item) { return item.id == itemId; });
    multiplier = normalize(multiplier);

    if (multiplier == 1)
    {
        if (it != items.end())
        {
            items.erase(it);
        }
    }
    else if (it != items.end())
    {
        it->name = itemName.trimmed();
        it->multiplier = multiplier;
    }
    else
    {
        items.push_back(ItemMultiplier{ itemId, itemName.trimmed(), multiplier });
    }

    PDFTypicalMultipliersHelper::writeItems(builder, items);
}

void PDFTypicalMultipliers::mergeItemMultipliers(PDFDocumentBuilder* target, const PDFObjectStorage* source)
{
    const std::vector<ItemMultiplier> sourceItems = PDFTypicalMultipliersHelper::readItems(source);
    if (sourceItems.empty())
    {
        return;
    }

    // Items of the target document: with a multiplier, or used by the markups (once)
    std::vector<ItemMultiplier> items = PDFTypicalMultipliersHelper::readItems(target->getStorage());
    std::set<QString> usedIds;
    for (const ItemMultiplier& item : items)
    {
        usedIds.insert(item.id);
    }
    for (const PDFObjectStorage::Entry& entry : target->getStorage()->getObjects())
    {
        if (entry.object.isDictionary() && entry.object.getDictionary()->hasKey(PDFTakeoffItems::TAKEOFF_ITEM_KEY))
        {
            usedIds.insert(PDFTakeoffItems::getAssignment(target->getStorage(), entry.object.getDictionary()).id);
        }
    }

    const size_t targetItemCount = items.size();
    for (const ItemMultiplier& item : sourceItems)
    {
        if (!usedIds.count(item.id))
        {
            items.push_back(item);
        }
    }

    if (items.size() != targetItemCount)
    {
        PDFTypicalMultipliersHelper::writeItems(target, items);
    }
}

bool PDFTypicalMultipliers::write(PDFDocumentBuilder* builder, const PDFDocument* document, const PDFTypicalMultipliers& multipliers)
{
    if (!builder || !document)
    {
        return false;
    }

    const PDFSpaceList spaces = PDFSpaces::collect(document);
    const PDFTypicalMultipliers current = read(document, &spaces);
    bool changed = false;

    // Sheets
    const PDFCatalog* catalog = document->getCatalog();
    for (size_t pageIndex = 0, pageCount = catalog->getPageCount(); pageIndex < pageCount; ++pageIndex)
    {
        const int multiplier = multipliers.getSheetMultiplier(PDFInteger(pageIndex));
        if (multiplier != current.getSheetMultiplier(PDFInteger(pageIndex)))
        {
            setSheetMultiplier(builder, catalog->getPage(pageIndex)->getPageReference(), multiplier);
            changed = true;
        }
    }

    // Spaces - a changed multiplier goes to every space of the name (a space of the
    // name drawn later, without a multiplier, gets it too); unchanged names are not touched
    for (const QString& name : PDFSpaces::getSpaceNames(spaces))
    {
        const int multiplier = multipliers.getSpaceMultiplier(name);
        if (multiplier != current.getSpaceMultiplier(name) && setSpaceMultiplier(builder, spaces, name, multiplier) > 0)
        {
            changed = true;
        }
    }

    // Takeoff items - compared by the id and the multiplier (order and names don't matter)
    auto getItemMap = [](const std::vector<ItemMultiplier>& items)
    {
        std::map<QString, int> map;
        for (const ItemMultiplier& item : items)
        {
            map[item.id] = item.multiplier;
        }
        return map;
    };
    if (getItemMap(current.m_items) != getItemMap(multipliers.m_items))
    {
        PDFTypicalMultipliersHelper::writeItems(builder, multipliers.m_items);
        changed = true;
    }

    return changed;
}

void PDFTypicalMultipliers::setSheet(PDFInteger pageIndex, int multiplier)
{
    if (pageIndex < 0)
    {
        return;
    }

    if (PDFInteger(m_sheets.size()) <= pageIndex)
    {
        m_sheets.resize(size_t(pageIndex) + 1, 1);
    }
    m_sheets[size_t(pageIndex)] = normalize(multiplier);
}

void PDFTypicalMultipliers::setSpace(const QString& spaceName, int multiplier)
{
    multiplier = normalize(multiplier);
    if (multiplier == 1)
    {
        m_spaces.erase(spaceName);
    }
    else
    {
        m_spaces[spaceName] = multiplier;
    }
}

void PDFTypicalMultipliers::setItem(const QString& itemId, const QString& itemName, int multiplier)
{
    if (itemId.isEmpty())
    {
        return;
    }

    multiplier = normalize(multiplier);
    auto it = std::find_if(m_items.begin(), m_items.end(), [&itemId](const ItemMultiplier& item) { return item.id == itemId; });
    if (multiplier == 1)
    {
        if (it != m_items.end())
        {
            m_items.erase(it);
        }
    }
    else if (it != m_items.end())
    {
        it->name = itemName.trimmed();
        it->multiplier = multiplier;
    }
    else
    {
        m_items.push_back(ItemMultiplier{ itemId, itemName.trimmed(), multiplier });
    }
}

}   // namespace pdf
