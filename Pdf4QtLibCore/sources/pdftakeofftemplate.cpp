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

#include "pdftakeofftemplate.h"
#include "pdfexpression.h"
#include "pdfspaces.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <map>
#include <set>

namespace pdf
{

/// Helper functions of the takeoff templates
class PDFTakeoffTemplateHelper
{
public:
    PDFTakeoffTemplateHelper() = delete;

    /// Returns the key of a name, with which the names are compared (case and spaces ignored)
    static QString getNameKey(const QString& name) { return name.simplified().remove(QChar(' ')).toCaseFolded(); }

    /// Returns the key of a takeoff item (kind and path)
    static QString getItemKey(const PDFTakeoffItem& item)
    {
        return QString("%1:%2").arg(PDFTakeoffItems::getKindKey(item.kind), getNameKey(PDFTakeoffItemLibrary::normalizeFolder(item.folder) + QChar('/') + item.name));
    }

    /// Returns the key of a cost item (name and unit)
    static QString getCostItemKey(const PDFCostItem& item) { return QString("%1:%2").arg(getNameKey(item.name), getNameKey(item.unit)); }

    /// Returns the key of an assembly (name and basis)
    static QString getAssemblyKey(const PDFAssembly& assembly) { return QString("%1:%2").arg(getNameKey(assembly.name)).arg(int(assembly.basis)); }

    /// Returns true, if the basis of the assembly measures the kind of the takeoff item
    static bool isBasisOfKind(PDFAssemblyBasis basis, PDFTakeoffItemKind kind)
    {
        switch (kind)
        {
            case PDFTakeoffItemKind::Count:
                return basis == PDFAssemblyBasis::Count || basis == PDFAssemblyBasis::Column;
            case PDFTakeoffItemKind::Length:
                return basis == PDFAssemblyBasis::Length || basis == PDFAssemblyBasis::Column;
            case PDFTakeoffItemKind::Area:
                return basis == PDFAssemblyBasis::Area || basis == PDFAssemblyBasis::Column;
            default:
                break;
        }
        return false;
    }

    /// Returns true, if the folder is one of the folders or lies in one of them
    static bool isInFolders(const QString& folder, const QStringList& folders)
    {
        for (const QString& parent : folders)
        {
            if (parent.isEmpty() || folder == parent || folder.startsWith(parent + QChar('/')))
            {
                return true;
            }
        }
        return false;
    }

    /// Converts a JSON object into the data of a file (for the fromJson functions of the libraries)
    static QByteArray toData(const QJsonValue& value) { return QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact); }

    /// Returns the id, which is not used yet
    template<typename Predicate>
    static QString getUnusedId(const QString& id, Predicate isUsed)
    {
        return (id.isEmpty() || isUsed(id)) ? PDFEstimateLibrary::createId() : id;
    }
};

QByteArray PDFTakeoffTemplate::toJson() const
{
    QJsonObject object;
    object["format"] = QString::fromLatin1(PDFTakeoffTemplateManager::FORMAT);
    object["version"] = 1;
    object["name"] = name.trimmed();
    if (!description.trimmed().isEmpty())
    {
        object["description"] = description.trimmed();
    }
    object["takeoffItems"] = QJsonDocument::fromJson(takeoffItems.toJson()).object();
    object["priceLibrary"] = QJsonDocument::fromJson(priceLibrary.toJson()).object();
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFTakeoffTemplate PDFTakeoffTemplate::fromJson(const QByteArray& data, bool* ok)
{
    PDFTakeoffTemplate result;
    if (ok)
    {
        *ok = false;
    }

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
    {
        return result;
    }

    const QJsonObject object = document.object();
    if (object["format"].toString() != QLatin1String(PDFTakeoffTemplateManager::FORMAT))
    {
        return result;
    }

    result.name = object["name"].toString().simplified();
    result.description = object["description"].toString().trimmed();

    bool itemsOk = true;
    if (object["takeoffItems"].isObject())
    {
        result.takeoffItems = PDFTakeoffItemLibrary::fromJson(PDFTakeoffTemplateHelper::toData(object["takeoffItems"]), &itemsOk);
    }

    // A template without prices has an empty price library
    const QJsonObject priceObject = object["priceLibrary"].toObject();
    if (priceObject.contains("items") || priceObject.contains("assemblies"))
    {
        bool pricesOk = true;
        result.priceLibrary = PDFEstimateLibrary::fromJson(PDFTakeoffTemplateHelper::toData(priceObject), &pricesOk);
        itemsOk = itemsOk && pricesOk;
    }

    if (ok)
    {
        *ok = itemsOk;
    }
    return result;
}

PDFTakeoffTemplate PDFTakeoffTemplate::load(const QString& fileName, bool* ok)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        if (ok)
        {
            *ok = false;
        }
        return PDFTakeoffTemplate();
    }

    bool isValid = false;
    PDFTakeoffTemplate result = fromJson(file.readAll(), &isValid);
    result.fileName = fileName;
    if (result.name.isEmpty())
    {
        result.name = QFileInfo(fileName).completeBaseName();
    }

    if (ok)
    {
        *ok = isValid;
    }
    return result;
}

bool PDFTakeoffTemplate::save(const PDFTakeoffTemplate& takeoffTemplate, const QString& fileName)
{
    QDir().mkpath(QFileInfo(fileName).absolutePath());

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly))
    {
        return false;
    }

    file.write(takeoffTemplate.toJson());
    return file.commit();
}

QString PDFTakeoffTemplateApplyResult::getSummary() const
{
    QStringList parts;
    auto addPart = [&parts](int added, int updated, int kept, const QString& what)
    {
        if (added + updated + kept == 0)
        {
            return;
        }

        QStringList counts;
        if (added > 0)
        {
            counts << PDFTranslationContext::tr("%1 added").arg(added);
        }
        if (updated > 0)
        {
            counts << PDFTranslationContext::tr("%1 updated").arg(updated);
        }
        if (kept > 0)
        {
            counts << PDFTranslationContext::tr("%1 already in your library").arg(kept);
        }
        parts << QString("%1: %2").arg(what, counts.join(QLatin1String(", ")));
    };

    addPart(addedItems, updatedItems, keptItems, PDFTranslationContext::tr("Takeoff items"));
    addPart(addedAssemblies, updatedAssemblies, keptAssemblies, PDFTranslationContext::tr("Assemblies"));
    addPart(addedCostItems, updatedCostItems, keptCostItems, PDFTranslationContext::tr("Cost items"));
    addPart(addedCrews, 0, 0, PDFTranslationContext::tr("Crews"));
    addPart(addedLaborFactors, 0, 0, PDFTranslationContext::tr("Labor factors"));

    if (parts.isEmpty())
    {
        return PDFTranslationContext::tr("The template is empty.");
    }
    return parts.join(QChar('\n'));
}

PDFTakeoffTemplates PDFTakeoffTemplateManager::getBuiltInTemplates()
{
    PDFTakeoffTemplates templates;

    QDir directory(QStringLiteral(":/takeoff-templates"));
    const QStringList fileNames = directory.entryList({ QString("*.%1").arg(QLatin1String(FILE_EXTENSION)) }, QDir::Files, QDir::Name);
    for (const QString& fileName : fileNames)
    {
        bool ok = false;
        PDFTakeoffTemplate takeoffTemplate = PDFTakeoffTemplate::load(directory.filePath(fileName), &ok);
        if (ok)
        {
            takeoffTemplate.builtIn = true;
            templates.push_back(std::move(takeoffTemplate));
        }
    }

    return templates;
}

QString PDFTakeoffTemplateManager::getUserTemplateDirectory()
{
    return QFileInfo(PDFTakeoffItemLibrary::getDefaultFileName()).dir().filePath(QStringLiteral("takeoff-templates"));
}

PDFTakeoffTemplates PDFTakeoffTemplateManager::getUserTemplates(const QString& directory)
{
    PDFTakeoffTemplates templates;

    QDir dir(directory.isEmpty() ? getUserTemplateDirectory() : directory);
    const QStringList fileNames = dir.entryList({ QString("*.%1").arg(QLatin1String(FILE_EXTENSION)) }, QDir::Files);
    for (const QString& fileName : fileNames)
    {
        bool ok = false;
        PDFTakeoffTemplate takeoffTemplate = PDFTakeoffTemplate::load(dir.filePath(fileName), &ok);
        if (ok)
        {
            templates.push_back(std::move(takeoffTemplate));
        }
    }

    std::stable_sort(templates.begin(), templates.end(), [](const PDFTakeoffTemplate& left, const PDFTakeoffTemplate& right)
    {
        return PDFSpaces::compareNames(left.name, right.name) < 0;
    });

    return templates;
}

QString PDFTakeoffTemplateManager::getUserTemplateFileName(const QString& name, const QString& directory)
{
    QString baseName = name.simplified();
    for (QChar& character : baseName)
    {
        if (character.unicode() < 32 || QStringLiteral("\\/:*?\"<>|").contains(character))
        {
            character = QChar('_');
        }
    }

    // Names, which are not valid file names on Windows (dots at the end, ...)
    while (baseName.endsWith(QChar('.')) || baseName.endsWith(QChar(' ')))
    {
        baseName.chop(1);
    }
    if (baseName.isEmpty())
    {
        baseName = QStringLiteral("Template");
    }

    const QDir dir(directory.isEmpty() ? getUserTemplateDirectory() : directory);
    return dir.filePath(QString("%1.%2").arg(baseName, QLatin1String(FILE_EXTENSION)));
}

PDFTakeoffTemplate PDFTakeoffTemplateManager::createTemplate(const QString& name,
                                                             const QString& description,
                                                             const PDFTakeoffItemLibrary& takeoffItems,
                                                             const PDFEstimateLibrary& priceLibrary,
                                                             const QStringList& folders)
{
    PDFTakeoffTemplate result;
    result.name = name.simplified();
    result.description = description.trimmed();

    QStringList normalizedFolders;
    for (const QString& folder : folders)
    {
        normalizedFolders << PDFTakeoffItemLibrary::normalizeFolder(folder);
    }

    if (normalizedFolders.isEmpty())
    {
        result.takeoffItems = takeoffItems;
        result.priceLibrary = priceLibrary;
        return result;
    }

    // Takeoff items and the folders of the user in the selected folders
    for (const PDFTakeoffItem& item : takeoffItems.items)
    {
        if (PDFTakeoffTemplateHelper::isInFolders(item.folder, normalizedFolders))
        {
            result.takeoffItems.items.push_back(item);
        }
    }
    for (const QString& folder : takeoffItems.folders)
    {
        if (PDFTakeoffTemplateHelper::isInFolders(folder, normalizedFolders))
        {
            result.takeoffItems.folders << folder;
        }
    }

    // Assemblies pricing the items: linked assembly, otherwise the assemblies of the name of the item
    std::set<QString> assemblyIds;
    for (const PDFTakeoffItem& item : result.takeoffItems.items)
    {
        if (const PDFAssembly* assembly = item.assemblyId.isEmpty() ? nullptr : priceLibrary.findAssembly(item.assemblyId))
        {
            assemblyIds.insert(assembly->id);
            continue;
        }

        for (const PDFAssembly* assembly : priceLibrary.findAssembliesByName(item.name))
        {
            assemblyIds.insert(assembly->id);
        }
    }

    std::set<QString> costItemIds;
    for (const PDFAssembly& assembly : priceLibrary.assemblies)
    {
        if (assemblyIds.count(assembly.id))
        {
            result.priceLibrary.assemblies.push_back(assembly);
            for (const PDFAssemblyComponent& component : assembly.components)
            {
                costItemIds.insert(component.itemId);
            }
        }
    }

    std::set<QString> crewIds;
    for (const PDFCostItem& item : priceLibrary.items)
    {
        if (costItemIds.count(item.id))
        {
            result.priceLibrary.items.push_back(item);
            if (const PDFLaborCrew* crew = priceLibrary.getItemCrew(item))
            {
                crewIds.insert(crew->id);
            }
        }
    }

    for (const PDFLaborCrew& crew : priceLibrary.crews)
    {
        if (crewIds.count(crew.id) || crew.id == priceLibrary.defaultCrewId)
        {
            result.priceLibrary.crews.push_back(crew);
        }
    }
    result.priceLibrary.defaultCrewId = priceLibrary.findCrew(priceLibrary.defaultCrewId) ? priceLibrary.defaultCrewId : QString();
    if (result.priceLibrary.defaultCrewId.isEmpty() && !result.priceLibrary.crews.empty() && !priceLibrary.crews.empty())
    {
        // Items without a crew are installed by the first crew of the library
        result.priceLibrary.defaultCrewId = priceLibrary.crews.front().id;
    }
    result.priceLibrary.laborFactors = priceLibrary.laborFactors;
    result.priceLibrary.materialTaxPercent = priceLibrary.materialTaxPercent;
    result.priceLibrary.markupPercent = priceLibrary.markupPercent;

    return result;
}

PDFTakeoffTemplateApplyResult PDFTakeoffTemplateManager::apply(const PDFTakeoffTemplate& takeoffTemplate,
                                                               PDFTakeoffItemLibrary& takeoffItems,
                                                               PDFEstimateLibrary& priceLibrary,
                                                               bool update)
{
    PDFTakeoffTemplateApplyResult result;
    const PDFEstimateLibrary& templatePrices = takeoffTemplate.priceLibrary;

    // Crews (by the id, then by the name)
    std::map<QString, QString> crewMap;
    const bool hadCrews = !priceLibrary.crews.empty();
    for (const PDFLaborCrew& crew : templatePrices.crews)
    {
        auto it = std::find_if(priceLibrary.crews.begin(), priceLibrary.crews.end(), [&crew](const PDFLaborCrew& userCrew) { return userCrew.id == crew.id; });
        if (it == priceLibrary.crews.end())
        {
            const QString key = PDFTakeoffTemplateHelper::getNameKey(crew.name);
            it = std::find_if(priceLibrary.crews.begin(), priceLibrary.crews.end(), [&key](const PDFLaborCrew& userCrew) { return PDFTakeoffTemplateHelper::getNameKey(userCrew.name) == key; });
        }

        if (it != priceLibrary.crews.end())
        {
            if (update)
            {
                it->rate = crew.rate;
                it->placeholder = crew.placeholder;
            }
            crewMap[crew.id] = it->id;
        }
        else
        {
            priceLibrary.crews.push_back(crew);
            crewMap[crew.id] = crew.id;
            ++result.addedCrews;
        }
    }

    auto mapCrew = [&crewMap](const QString& crewId) -> QString
    {
        auto it = crewMap.find(crewId);
        return it != crewMap.end() ? it->second : QString();
    };

    if ((!hadCrews || update) && !templatePrices.defaultCrewId.isEmpty())
    {
        const QString defaultCrewId = mapCrew(templatePrices.defaultCrewId);
        if (!defaultCrewId.isEmpty())
        {
            priceLibrary.defaultCrewId = defaultCrewId;
        }
    }

    // Labor factors (by the name)
    for (const PDFLaborFactor& factor : templatePrices.laborFactors)
    {
        const QString key = PDFTakeoffTemplateHelper::getNameKey(factor.name);
        auto it = std::find_if(priceLibrary.laborFactors.begin(), priceLibrary.laborFactors.end(), [&key](const PDFLaborFactor& userFactor) { return PDFTakeoffTemplateHelper::getNameKey(userFactor.name) == key; });
        if (it != priceLibrary.laborFactors.end())
        {
            if (update)
            {
                it->percent = factor.percent;
                it->wholeJob = factor.wholeJob;
            }
            continue;
        }

        PDFLaborFactor newFactor = factor;
        newFactor.id = PDFTakeoffTemplateHelper::getUnusedId(factor.id, [&priceLibrary](const QString& id)
        {
            return std::any_of(priceLibrary.laborFactors.cbegin(), priceLibrary.laborFactors.cend(), [&id](const PDFLaborFactor& userFactor) { return userFactor.id == id; });
        });
        priceLibrary.laborFactors.push_back(std::move(newFactor));
        ++result.addedLaborFactors;
    }

    // Cost items (by the id, then by the name and the unit)
    std::map<QString, QString> costItemMap;
    for (const PDFCostItem& item : templatePrices.items)
    {
        auto it = std::find_if(priceLibrary.items.begin(), priceLibrary.items.end(), [&item](const PDFCostItem& userItem) { return userItem.id == item.id; });
        if (it == priceLibrary.items.end())
        {
            const QString key = PDFTakeoffTemplateHelper::getCostItemKey(item);
            it = std::find_if(priceLibrary.items.begin(), priceLibrary.items.end(), [&key](const PDFCostItem& userItem) { return PDFTakeoffTemplateHelper::getCostItemKey(userItem) == key; });
        }

        PDFCostItem newItem = item;
        newItem.crewId = mapCrew(item.crewId);

        if (it != priceLibrary.items.end())
        {
            if (update)
            {
                newItem.id = it->id;
                if (*it != newItem)
                {
                    *it = newItem;
                    ++result.updatedCostItems;
                }
                else
                {
                    ++result.keptCostItems;
                }
            }
            else
            {
                ++result.keptCostItems;
            }
            costItemMap[item.id] = it->id;
        }
        else
        {
            priceLibrary.items.push_back(newItem);
            costItemMap[item.id] = newItem.id;
            ++result.addedCostItems;
        }
    }

    // Assemblies (by the id, then by the name and the basis)
    std::map<QString, QString> assemblyMap;
    for (const PDFAssembly& assembly : templatePrices.assemblies)
    {
        PDFAssembly newAssembly = assembly;
        for (PDFAssemblyComponent& component : newAssembly.components)
        {
            auto itemIt = costItemMap.find(component.itemId);
            if (itemIt != costItemMap.end())
            {
                component.itemId = itemIt->second;
            }
        }

        auto it = std::find_if(priceLibrary.assemblies.begin(), priceLibrary.assemblies.end(), [&assembly](const PDFAssembly& userAssembly) { return userAssembly.id == assembly.id; });
        if (it == priceLibrary.assemblies.end())
        {
            const QString key = PDFTakeoffTemplateHelper::getAssemblyKey(assembly);
            it = std::find_if(priceLibrary.assemblies.begin(), priceLibrary.assemblies.end(), [&key](const PDFAssembly& userAssembly) { return PDFTakeoffTemplateHelper::getAssemblyKey(userAssembly) == key; });
        }

        if (it != priceLibrary.assemblies.end())
        {
            if (update)
            {
                newAssembly.id = it->id;
                if (*it != newAssembly)
                {
                    *it = newAssembly;
                    ++result.updatedAssemblies;
                }
                else
                {
                    ++result.keptAssemblies;
                }
            }
            else
            {
                ++result.keptAssemblies;
            }
            assemblyMap[assembly.id] = it->id;
        }
        else
        {
            priceLibrary.assemblies.push_back(newAssembly);
            assemblyMap[assembly.id] = newAssembly.id;
            ++result.addedAssemblies;
        }
    }

    if (update)
    {
        priceLibrary.materialTaxPercent = templatePrices.materialTaxPercent;
        priceLibrary.markupPercent = templatePrices.markupPercent;
    }

    // Takeoff items (by the id, then by the kind and the path)
    for (const PDFTakeoffItem& item : takeoffTemplate.takeoffItems.items)
    {
        PDFTakeoffItem newItem = item;
        newItem.folder = PDFTakeoffItemLibrary::normalizeFolder(item.folder);
        if (!item.assemblyId.isEmpty())
        {
            auto assemblyIt = assemblyMap.find(item.assemblyId);
            newItem.assemblyId = assemblyIt != assemblyMap.end() ? assemblyIt->second : (priceLibrary.findAssembly(item.assemblyId) ? item.assemblyId : QString());
        }

        const PDFTakeoffItem* existingItem = takeoffItems.findItem(item.id);
        if (!existingItem)
        {
            const QString key = PDFTakeoffTemplateHelper::getItemKey(newItem);
            auto it = std::find_if(takeoffItems.items.cbegin(), takeoffItems.items.cend(), [&key](const PDFTakeoffItem& userItem) { return PDFTakeoffTemplateHelper::getItemKey(userItem) == key; });
            existingItem = it != takeoffItems.items.cend() ? &*it : nullptr;
        }

        if (existingItem)
        {
            newItem.id = existingItem->id;
            if (update && *existingItem != newItem)
            {
                takeoffItems.setItem(newItem);
                ++result.updatedItems;
            }
            else
            {
                ++result.keptItems;
            }
        }
        else
        {
            takeoffItems.setItem(newItem);
            ++result.addedItems;
        }
    }

    for (const QString& folder : takeoffTemplate.takeoffItems.folders)
    {
        const QString normalizedFolder = PDFTakeoffItemLibrary::normalizeFolder(folder);
        if (!normalizedFolder.isEmpty() && !takeoffItems.folders.contains(normalizedFolder))
        {
            takeoffItems.folders << normalizedFolder;
        }
    }

    return result;
}

QStringList PDFTakeoffTemplateManager::validate(const PDFTakeoffTemplate& takeoffTemplate)
{
    QStringList problems;
    const PDFEstimateLibrary& prices = takeoffTemplate.priceLibrary;

    for (const PDFCostItem& item : prices.items)
    {
        if (!item.crewId.isEmpty() && !prices.findCrew(item.crewId))
        {
            problems << PDFTranslationContext::tr("Cost item '%1' has a crew, which the template does not have.").arg(item.name);
        }
    }

    for (const PDFAssembly& assembly : prices.assemblies)
    {
        if (assembly.components.empty())
        {
            problems << PDFTranslationContext::tr("Assembly '%1' has no items.").arg(assembly.name);
        }

        for (const PDFAssemblyComponent& component : assembly.components)
        {
            if (!prices.findItem(component.itemId))
            {
                problems << PDFTranslationContext::tr("Assembly '%1' uses a cost item, which the template does not have.").arg(assembly.name);
            }

            if (component.hasFormula())
            {
                const PDFExpression expression = PDFExpression::parse(component.formula);
                if (!expression.isValid())
                {
                    problems << PDFTranslationContext::tr("Assembly '%1': %2").arg(assembly.name, expression.getError());
                }
            }
        }
    }

    for (const PDFTakeoffItem& item : takeoffTemplate.takeoffItems.items)
    {
        if (!item.assemblyId.isEmpty())
        {
            const PDFAssembly* assembly = prices.findAssembly(item.assemblyId);
            if (!assembly)
            {
                problems << PDFTranslationContext::tr("Takeoff item '%1' is linked to an assembly, which the template does not have.").arg(item.getPath());
            }
            else if (!PDFTakeoffTemplateHelper::isBasisOfKind(assembly->basis, item.kind))
            {
                problems << PDFTranslationContext::tr("Takeoff item '%1' is linked to the assembly '%2', which does not measure its kind.").arg(item.getPath(), assembly->name);
            }
        }

        const QString propertiesError = PDFTakeoffItems::validateProperties(item.properties);
        if (!propertiesError.isEmpty())
        {
            problems << QString("%1: %2").arg(item.getPath(), propertiesError);
        }
    }

    return problems;
}

}   // namespace pdf
