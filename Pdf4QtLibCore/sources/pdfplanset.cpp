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

#include "pdfplanset.h"
#include "pdfdocumentreader.h"
#include "pdfbatchprocessor.h"
#include "pdfsheetnames.h"
#include "pdfmarkupcolumns.h"
#include "pdfredact.h"
#include "pdffont.h"
#include "pdfcms.h"
#include "pdfcolorspaces.h"
#include "pdfoptionalcontent.h"
#include "pdfmeshqualitysettings.h"
#include "pdfutils.h"
#include "pdfconstants.h"
#include "pdfdocumentwriter.h"
#include "pdfoperationcontrol.h"
#include "pdftextlayoutgenerator.h"
#include "pdfexecutionpolicy.h"
#include "pdfdbgheap.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>

namespace pdf
{

QString PDFPlanSet::getDisplayName() const
{
    if (!m_name.trimmed().isEmpty())
    {
        return m_name.trimmed();
    }

    if (!m_fileName.isEmpty())
    {
        return QFileInfo(m_fileName).completeBaseName();
    }

    // A job, which has not been saved yet, is named by its first PDF (the file dialog offers this
    // name too), so the proposal never has a general name as the project
    if (!m_files.empty())
    {
        return QFileInfo(m_files.front().fileName).completeBaseName();
    }

    return tr("Plan Set");
}

const PDFPlanSetFile* PDFPlanSet::getFile(int index) const
{
    if (index >= 0 && index < int(m_files.size()))
    {
        return &m_files[index];
    }

    return nullptr;
}

bool PDFPlanSet::addFile(const QString& fileName, const QString& label, const QString& role)
{
    if (fileName.isEmpty() || indexOf(fileName) >= 0)
    {
        return false;
    }

    PDFPlanSetFile file;
    file.fileName = normalizePath(fileName);
    file.label = label.trimmed();
    file.role = role.trimmed();
    m_files.push_back(std::move(file));
    return true;
}

int PDFPlanSet::addFolder(const QString& directory, bool recursive)
{
    int count = 0;
    for (const QString& fileName : PDFBatchProcessor::findPdfFiles(directory, recursive))
    {
        if (addFile(fileName))
        {
            ++count;
        }
    }

    return count;
}

void PDFPlanSet::removeFile(int index)
{
    if (index >= 0 && index < int(m_files.size()))
    {
        m_files.erase(std::next(m_files.begin(), index));
    }
}

void PDFPlanSet::moveFile(int from, int to)
{
    const int count = int(m_files.size());
    if (from < 0 || from >= count || to < 0 || to >= count || from == to)
    {
        return;
    }

    PDFPlanSetFile file = std::move(m_files[from]);
    m_files.erase(std::next(m_files.begin(), from));
    m_files.insert(std::next(m_files.begin(), to), std::move(file));
}

void PDFPlanSet::setFileLabel(int index, const QString& label)
{
    if (index >= 0 && index < int(m_files.size()))
    {
        m_files[index].label = label.trimmed();
    }
}

int PDFPlanSet::indexOf(const QString& fileName) const
{
    for (size_t i = 0; i < m_files.size(); ++i)
    {
        if (isSameFile(m_files[i].fileName, fileName))
        {
            return int(i);
        }
    }

    return -1;
}

QString PDFPlanSet::getFileDisplayName(const PDFPlanSetFile& file)
{
    if (!file.label.isEmpty())
    {
        return file.label;
    }

    return QFileInfo(file.fileName).fileName();
}

bool PDFPlanSet::isSameFile(const QString& left, const QString& right)
{
    if (left.isEmpty() || right.isEmpty())
    {
        return false;
    }

#ifdef Q_OS_WIN
    const Qt::CaseSensitivity caseSensitivity = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity caseSensitivity = Qt::CaseSensitive;
#endif

    return normalizePath(left).compare(normalizePath(right), caseSensitivity) == 0;
}

QString PDFPlanSet::normalizePath(const QString& fileName)
{
    QFileInfo fileInfo(fileName);
    QString path = fileInfo.canonicalFilePath();
    if (path.isEmpty())
    {
        path = fileInfo.absoluteFilePath();
    }
    return QDir::cleanPath(path);
}

class PDFPlanSetJobHelper
{
public:
    PDFPlanSetJobHelper() = delete;

    /// Returns the key of a name of a property (case and spaces ignored)
    static QString getNameKey(const QString& name) { return name.simplified().remove(QChar(' ')).toCaseFolded(); }

    /// Bases of the assemblies, which can be picked for a takeoff label, with their keys in the set file
    static constexpr std::array<std::pair<PDFAssemblyBasis, const char*>, 3> LABEL_BASES = { {
        { PDFAssemblyBasis::Count, "count" },
        { PDFAssemblyBasis::Length, "length" },
        { PDFAssemblyBasis::Area, "area" }
    } };

    static bool isLabelBasis(PDFAssemblyBasis basis)
    {
        return std::any_of(LABEL_BASES.cbegin(), LABEL_BASES.cend(), [basis](const auto& item) { return item.first == basis; });
    }

    /// Returns the property of the list with the name, or nullptr
    static PDFTakeoffProperty* findProperty(PDFTakeoffPropertyList& properties, const QString& name)
    {
        const QString key = getNameKey(name);
        auto it = std::find_if(properties.begin(), properties.end(), [&key](const PDFTakeoffProperty& property) { return getNameKey(property.name) == key; });
        return it != properties.end() ? &*it : nullptr;
    }
};

bool PDFPlanSetJob::isEmpty() const
{
    return items.empty() && inputs.empty() && labelAssemblies.empty() && worksheet.isEmpty() && extraData.isEmpty();
}

const PDFTakeoffItem* PDFPlanSetJob::findItem(const QString& id) const
{
    auto it = std::find_if(items.cbegin(), items.cend(), [&id](const PDFTakeoffItem& item) { return item.id == id; });
    return it != items.cend() ? &*it : nullptr;
}

void PDFPlanSetJob::setItem(const PDFTakeoffItem& item)
{
    auto it = std::find_if(items.begin(), items.end(), [&item](const PDFTakeoffItem& existingItem) { return existingItem.id == item.id; });
    if (it != items.end())
    {
        *it = item;
    }
    else
    {
        items.push_back(item);
    }
}

void PDFPlanSetJob::removeItem(const QString& id)
{
    items.erase(std::remove_if(items.begin(), items.end(), [&id](const PDFTakeoffItem& item) { return item.id == id; }), items.end());
    inputs.erase(id);
}

PDFTakeoffPropertyList PDFPlanSetJob::getInputs(const QString& itemId) const
{
    auto it = inputs.find(itemId);
    return it != inputs.cend() ? it->second : PDFTakeoffPropertyList();
}

void PDFPlanSetJob::setInputs(const QString& itemId, const PDFTakeoffPropertyList& newInputs)
{
    PDFTakeoffPropertyList result;
    for (const PDFTakeoffProperty& input : newInputs)
    {
        if (input.name.trimmed().isEmpty() || input.value.trimmed().isEmpty())
        {
            continue;
        }

        PDFTakeoffProperty property;
        property.name = input.name.trimmed();
        property.value = input.value.trimmed();
        if (PDFTakeoffProperty* existing = PDFPlanSetJobHelper::findProperty(result, property.name))
        {
            *existing = std::move(property);
        }
        else
        {
            result.push_back(std::move(property));
        }
    }

    if (result.empty())
    {
        inputs.erase(itemId);
    }
    else
    {
        inputs[itemId] = std::move(result);
    }
}

QString PDFPlanSetJob::getLabelKey(const QString& label)
{
    return QStringLiteral("label:") + label.trimmed().toLower();
}

void PDFPlanSetJob::applyLabelValues(PDFMarkupsListItems& markups) const
{
    if (inputs.empty())
    {
        return;
    }

    for (PDFMarkupsListItem& markup : markups)
    {
        if (markup.takeoffItemId.isEmpty() && !markup.takeoffProperties.empty())
        {
            markup.takeoffProperties = getJobProperties(getLabelKey(markup.getLabel()), markup.takeoffProperties);
        }
    }
}

void PDFPlanSetJob::setLabelAssembly(const QString& label, PDFAssemblyBasis basis, const QString& assemblyId)
{
    const QString key = label.trimmed().toLower();
    if (!key.isEmpty() && PDFPlanSetJobHelper::isLabelBasis(basis))
    {
        labelAssemblies[std::make_pair(key, basis)] = assemblyId;
    }
}

void PDFPlanSetJob::applyLabelAssemblies(PDFEstimateLibrary& library) const
{
    for (const auto& [key, assemblyId] : labelAssemblies)
    {
        const PDFAssembly* assembly = library.findAssembly(assemblyId);
        if (assemblyId.isEmpty() || (assembly && assembly->basis == key.second))
        {
            library.setAliasAssembly(key.first, key.second, assemblyId);
        }
    }
}

std::vector<PDFEstimateLine> PDFPlanSetJob::getUnconfirmedPrices(const PDFEstimate& estimate, const PDFEstimateLibrary& library, const PDFMarkupsListItems& markups) const
{
    // Labels, which are not priced by the assembly of their takeoff item only
    std::set<QString> labels;
    for (const PDFMarkupsListItem& markup : markups)
    {
        if (PDFEstimator::isPriced(markup) && (markup.takeoffAssemblyId.isEmpty() || !library.findAssembly(markup.takeoffAssemblyId)))
        {
            labels.insert(markup.getLabel().trimmed().toLower());
        }
    }

    std::vector<PDFEstimateLine> result;
    std::set<std::pair<QString, PDFAssemblyBasis>> usedKeys;
    for (const PDFWorksheetRow& row : worksheet.calculate(estimate).rows)
    {
        if (row.excluded || row.estimateLineIndex < 0 || size_t(row.estimateLineIndex) >= estimate.lines.size())
        {
            continue;
        }

        const PDFEstimateLine& line = estimate.lines[row.estimateLineIndex];
        const PDFAssembly* assembly = library.findAssembly(line.assemblyId);
        if (!assembly || !assembly->hasAlias(line.takeoffLabel) || !PDFPlanSetJobHelper::isLabelBasis(assembly->basis))
        {
            continue;
        }

        const auto key = std::make_pair(line.takeoffLabel.trimmed().toLower(), assembly->basis);
        auto it = labelAssemblies.find(key);
        const bool isConfirmed = it != labelAssemblies.cend() && it->second == assembly->id;
        if (!isConfirmed && labels.count(key.first) && usedKeys.insert(key).second)
        {
            result.push_back(line);
        }
    }
    return result;
}

PDFTakeoffPropertyList PDFPlanSetJob::getJobProperties(const QString& itemId, const PDFTakeoffPropertyList& itemProperties) const
{
    PDFTakeoffPropertyList properties = itemProperties;
    auto it = inputs.find(itemId);
    if (it == inputs.cend())
    {
        return properties;
    }

    for (const PDFTakeoffProperty& input : it->second)
    {
        if (PDFTakeoffProperty* property = PDFPlanSetJobHelper::findProperty(properties, input.name))
        {
            property->value = property->hasChoices() ? property->getChoice(input.value) : input.value;
        }
    }
    return properties;
}

void PDFPlanSetJob::apply(PDFMarkupsListItems& markups) const
{
    if (items.empty() && inputs.empty())
    {
        return;
    }

    for (PDFMarkupsListItem& markup : markups)
    {
        if (markup.takeoffItemId.isEmpty())
        {
            continue;
        }

        if (const PDFTakeoffItem* item = findItem(markup.takeoffItemId))
        {
            markup.subject = item->name.trimmed();
            markup.takeoffItemPath = item->getPath();
            markup.takeoffAssemblyId = item->assemblyId;
            markup.takeoffProperties = item->properties;
        }

        markup.takeoffProperties = getJobProperties(markup.takeoffItemId, markup.takeoffProperties);
    }

    // Slopes can be job values too
    PDFTakeoffSlope::applySlopes(markups);

    // Formula columns use the lengths and areas along the slopes and the names of the items
    for (PDFMarkupsListItem& markup : markups)
    {
        if (markup.takeoffItemId.isEmpty() || !markup.columns || markup.columnValues.size() != markup.columns->size())
        {
            continue;
        }

        const PDFMarkupColumnsPtr columns = markup.columns;
        PDFMarkupColumnSet::Values values;
        for (size_t i = 0; i < columns->size(); ++i)
        {
            if (!markup.columnValues[i].raw.isEmpty())
            {
                values[(*columns)[i].id] = markup.columnValues[i].raw;
            }
        }
        PDFMarkupColumnSet::evaluate(columns, markup, values);
    }
}

PDFTakeoffItemList PDFPlanSetJob::getMarkupItems(const PDFMarkupsListItems& markups, const PDFTakeoffItemLibrary* library)
{
    PDFTakeoffItemList result;
    std::set<QString> ids;
    for (const PDFMarkupsListItem& markup : markups)
    {
        if (markup.takeoffItemId.isEmpty() || !ids.insert(markup.takeoffItemId).second)
        {
            continue;
        }

        if (const PDFTakeoffItem* libraryItem = library ? library->findItem(markup.takeoffItemId) : nullptr)
        {
            result.push_back(*libraryItem);
            continue;
        }

        PDFTakeoffItem item;
        item.id = markup.takeoffItemId;
        item.name = markup.subject.trimmed();
        const int slash = markup.takeoffItemPath.lastIndexOf(QChar('/'));
        item.folder = slash > 0 ? PDFTakeoffItemLibrary::normalizeFolder(markup.takeoffItemPath.left(slash)) : QString();
        item.kind = PDFTakeoffItems::getItemKind(markup.kind);
        if (item.kind == PDFTakeoffItemKind::LastKind)
        {
            item.kind = PDFTakeoffItemKind::Count;
        }
        if (markup.color.isValid())
        {
            item.color = markup.color;
        }
        item.assemblyId = markup.takeoffAssemblyId;
        item.properties = markup.takeoffProperties;
        item.run = markup.takeoffRun;
        if (item.isValid())
        {
            result.push_back(std::move(item));
        }
    }

    std::stable_sort(result.begin(), result.end(), [](const PDFTakeoffItem& left, const PDFTakeoffItem& right)
    {
        return QString::compare(left.getPath(), right.getPath(), Qt::CaseInsensitive) < 0;
    });
    return result;
}

int PDFPlanSetJob::addItems(const PDFTakeoffItemList& newItems)
{
    int count = 0;
    for (const PDFTakeoffItem& item : newItems)
    {
        if (item.isValid() && !findItem(item.id))
        {
            items.push_back(item);
            ++count;
        }
    }
    return count;
}

int PDFPlanSetJob::updateItemsFromLibrary(const PDFTakeoffItemLibrary& library)
{
    int count = 0;
    for (PDFTakeoffItem& item : items)
    {
        const PDFTakeoffItem* libraryItem = library.findItem(item.id);
        if (libraryItem && !(*libraryItem == item))
        {
            item = *libraryItem;
            ++count;
        }
    }
    return count;
}

PDFEstimateWorksheet PDFPlanSetJob::mergeWorksheets(const std::vector<PDFEstimateWorksheet>& worksheets)
{
    // Adds the lines of the source, which the target doesn't have yet
    auto mergeLines = [](QString& target, const QString& source)
    {
        QStringList lines = target.split(QChar('\n'), Qt::SkipEmptyParts);
        bool isChanged = false;
        for (const QString& line : source.split(QChar('\n'), Qt::SkipEmptyParts))
        {
            const QString text = line.trimmed();
            const bool isKnown = std::any_of(lines.cbegin(), lines.cend(), [&text](const QString& existing) { return existing.trimmed().compare(text, Qt::CaseInsensitive) == 0; });
            if (!text.isEmpty() && !isKnown)
            {
                lines << text;
                isChanged = true;
            }
        }
        if (isChanged)
        {
            target = lines.join(QChar('\n'));
        }
    };

    PDFEstimateWorksheet result;
    bool first = true;
    for (const PDFEstimateWorksheet& worksheet : worksheets)
    {
        if (worksheet.isEmpty())
        {
            continue;
        }

        if (first)
        {
            result = worksheet;
            first = false;
            continue;
        }

        for (const PDFWorksheetExtraLine& line : worksheet.extraLines)
        {
            auto it = std::find_if(result.extraLines.cbegin(), result.extraLines.cend(), [&line](const PDFWorksheetExtraLine& existing) { return existing.id == line.id; });
            if (it == result.extraLines.cend())
            {
                result.extraLines.push_back(line);
            }
        }

        for (const PDFWorksheetOverride& worksheetOverride : worksheet.overrides)
        {
            if (!result.findOverride(worksheetOverride.key))
            {
                result.overrides.push_back(worksheetOverride);
            }
        }

        for (const PDFWorksheetAlternate& alternate : worksheet.alternates)
        {
            if (!result.findAlternate(alternate.id))
            {
                result.alternates.push_back(alternate);
            }
        }

        // Header of the job from the first worksheet, missing parts from the others
        PDFWorksheetJob& job = result.job;
        auto fill = [](QString& target, const QString& source) { if (target.trimmed().isEmpty()) { target = source; } };
        fill(job.projectName, worksheet.job.projectName);
        fill(job.projectAddress, worksheet.job.projectAddress);
        fill(job.client, worksheet.job.client);
        fill(job.clientAddress, worksheet.job.clientAddress);
        fill(job.attention, worksheet.job.attention);
        fill(job.company, worksheet.job.company);
        fill(job.companyAddress, worksheet.job.companyAddress);
        fill(job.estimator, worksheet.job.estimator);
        fill(job.bidDate, worksheet.job.bidDate);
        fill(job.scope, worksheet.job.scope);
        fill(job.intro, worksheet.job.intro);
        fill(job.terms, worksheet.job.terms);
        fill(job.drawings, worksheet.job.drawings);
        fill(job.revision, worksheet.job.revision);

        // Lists have the lines of all worksheets, nothing the user wrote is lost
        const bool hasAddenda = !job.addenda.trimmed().isEmpty();
        const bool hasOtherAddenda = !worksheet.job.addenda.trimmed().isEmpty();
        if (hasOtherAddenda)
        {
            job.addendaReviewed = (!hasAddenda || job.addendaReviewed) && worksheet.job.addendaReviewed;
        }
        mergeLines(job.inclusions, worksheet.job.inclusions);
        mergeLines(job.exclusions, worksheet.job.exclusions);
        mergeLines(job.assumptions, worksheet.job.assumptions);
        mergeLines(job.addenda, worksheet.job.addenda);
        mergeLines(job.openQuestions, worksheet.job.openQuestions);
        job.itemizedProposal = job.itemizedProposal || worksheet.job.itemizedProposal;
        job.lumpSumQuote = job.lumpSumQuote || worksheet.job.lumpSumQuote;

        // Rates, which are not set yet
        auto fillRate = [](PDFReal& target, PDFReal source) { if (std::isnan(target)) { target = source; } };
        auto fillPercent = [](PDFReal& target, PDFReal source) { if (target == 0.0) { target = source; } };
        fillRate(result.materialTaxPercent, worksheet.materialTaxPercent);
        fillRate(result.overheadProfitPercent, worksheet.overheadProfitPercent);
        for (size_t i = 0; i < result.categoryMarkupPercents.size(); ++i)
        {
            fillPercent(result.categoryMarkupPercents[i], worksheet.categoryMarkupPercents[i]);
        }
        fillPercent(result.contingencyPercent, worksheet.contingencyPercent);
        fillPercent(result.bondPercent, worksheet.bondPercent);
        result.extraMobilizations = qMax(result.extraMobilizations, worksheet.extraMobilizations);
        result.notToExceed.insert(worksheet.notToExceed.cbegin(), worksheet.notToExceed.cend());
    }

    return result;
}

QJsonObject PDFPlanSetJob::toJson() const
{
    QJsonObject object = extraData;

    QJsonArray itemsArray;
    for (const PDFTakeoffItem& item : items)
    {
        itemsArray.append(item.toJson());
    }
    if (!itemsArray.isEmpty())
    {
        object.insert(QStringLiteral("items"), itemsArray);
    }
    else
    {
        object.remove(QStringLiteral("items"));
    }

    QJsonObject inputsObject;
    for (const auto& [itemId, itemInputs] : inputs)
    {
        QJsonArray inputsArray;
        for (const PDFTakeoffProperty& input : itemInputs)
        {
            inputsArray.append(input.toJson());
        }
        inputsObject.insert(itemId, inputsArray);
    }
    if (!inputsObject.isEmpty())
    {
        object.insert(QStringLiteral("inputs"), inputsObject);
    }
    else
    {
        object.remove(QStringLiteral("inputs"));
    }

    QJsonArray labelsArray;
    for (const auto& [key, assemblyId] : labelAssemblies)
    {
        for (const auto& [basis, basisKey] : PDFPlanSetJobHelper::LABEL_BASES)
        {
            if (basis == key.second)
            {
                QJsonObject labelObject;
                labelObject.insert(QStringLiteral("label"), key.first);
                labelObject.insert(QStringLiteral("basis"), QLatin1String(basisKey));
                labelObject.insert(QStringLiteral("assembly"), assemblyId);
                labelsArray.append(labelObject);
            }
        }
    }
    if (!labelsArray.isEmpty())
    {
        object.insert(QStringLiteral("labelAssemblies"), labelsArray);
    }
    else
    {
        object.remove(QStringLiteral("labelAssemblies"));
    }

    if (!worksheet.isEmpty())
    {
        object.insert(QStringLiteral("worksheet"), QJsonDocument::fromJson(worksheet.toJson()).object());
    }
    else
    {
        object.remove(QStringLiteral("worksheet"));
    }

    return object;
}

PDFPlanSetJob PDFPlanSetJob::fromJson(const QJsonObject& object)
{
    PDFPlanSetJob job;

    for (const QJsonValue& value : object.value(QStringLiteral("items")).toArray())
    {
        PDFTakeoffItem item = PDFTakeoffItem::fromJson(value.toObject());
        if (item.isValid() && !job.findItem(item.id))
        {
            job.items.push_back(std::move(item));
        }
    }

    const QJsonObject inputsObject = object.value(QStringLiteral("inputs")).toObject();
    for (auto it = inputsObject.constBegin(); it != inputsObject.constEnd(); ++it)
    {
        PDFTakeoffPropertyList itemInputs;
        for (const QJsonValue& value : it.value().toArray())
        {
            itemInputs.push_back(PDFTakeoffProperty::fromJson(value.toObject()));
        }
        job.setInputs(it.key(), itemInputs);
    }

    for (const QJsonValue& value : object.value(QStringLiteral("labelAssemblies")).toArray())
    {
        const QJsonObject labelObject = value.toObject();
        const QString basisKey = labelObject.value(QStringLiteral("basis")).toString();
        for (const auto& [basis, key] : PDFPlanSetJobHelper::LABEL_BASES)
        {
            if (basisKey == QLatin1String(key))
            {
                job.setLabelAssembly(labelObject.value(QStringLiteral("label")).toString(), basis, labelObject.value(QStringLiteral("assembly")).toString());
            }
        }
    }

    const QJsonValue worksheetValue = object.value(QStringLiteral("worksheet"));
    if (worksheetValue.isObject())
    {
        job.worksheet = PDFEstimateWorksheet::fromJson(QJsonDocument(worksheetValue.toObject()).toJson(QJsonDocument::Compact));
    }

    job.extraData = object;
    job.extraData.remove(QStringLiteral("items"));
    job.extraData.remove(QStringLiteral("inputs"));
    job.extraData.remove(QStringLiteral("labelAssemblies"));
    job.extraData.remove(QStringLiteral("worksheet"));
    return job;
}

PDFPlanSetJob PDFPlanSet::getJob() const
{
    return PDFPlanSetJob::fromJson(m_extraData.value(QStringLiteral("job")).toObject());
}

void PDFPlanSet::setJob(const PDFPlanSetJob& job)
{
    if (job.isEmpty())
    {
        m_extraData.remove(QStringLiteral("job"));
    }
    else
    {
        m_extraData.insert(QStringLiteral("job"), job.toJson());
    }
}

QJsonObject PDFPlanSet::toJson(const QString& baseDirectory) const
{
    QJsonObject object = m_extraData;
    object.insert(QStringLiteral("format"), getFormatName());
    object.insert(QStringLiteral("version"), FORMAT_VERSION);
    object.insert(QStringLiteral("name"), m_name);

    QDir directory(baseDirectory);
    QJsonArray files;
    for (const PDFPlanSetFile& file : m_files)
    {
        QJsonObject fileObject;
        fileObject.insert(QStringLiteral("path"), QDir::fromNativeSeparators(baseDirectory.isEmpty() ? file.fileName : directory.relativeFilePath(file.fileName)));
        fileObject.insert(QStringLiteral("absolutePath"), QDir::fromNativeSeparators(file.fileName));
        if (!file.label.isEmpty())
        {
            fileObject.insert(QStringLiteral("label"), file.label);
        }
        if (!file.role.isEmpty())
        {
            fileObject.insert(QStringLiteral("role"), file.role);
        }
        files.append(fileObject);
    }
    object.insert(QStringLiteral("files"), files);
    return object;
}

std::optional<PDFPlanSet> PDFPlanSet::fromJson(const QJsonObject& object, const QString& baseDirectory, QString* errorMessage)
{
    if (object.value(QStringLiteral("format")).toString() != getFormatName())
    {
        if (errorMessage)
        {
            *errorMessage = tr("The file is not a plan set.");
        }
        return std::nullopt;
    }

    if (object.value(QStringLiteral("version")).toInt(0) > FORMAT_VERSION)
    {
        if (errorMessage)
        {
            *errorMessage = tr("The plan set was written by a newer version of the application.");
        }
        return std::nullopt;
    }

    PDFPlanSet set;
    set.m_name = object.value(QStringLiteral("name")).toString();

    QDir directory(baseDirectory);
    const QJsonArray files = object.value(QStringLiteral("files")).toArray();
    for (const QJsonValue& value : files)
    {
        const QJsonObject fileObject = value.toObject();
        const QString path = fileObject.value(QStringLiteral("path")).toString();
        const QString absolutePath = fileObject.value(QStringLiteral("absolutePath")).toString();

        // Relative path wins (the folder of the set was moved or copied), the absolute
        // path is used, when the set file was moved alone.
        QString fileName;
        if (!path.isEmpty())
        {
            fileName = QDir::isAbsolutePath(path) ? path : directory.absoluteFilePath(path);
        }
        if ((fileName.isEmpty() || !QFileInfo::exists(fileName)) && !absolutePath.isEmpty() && QFileInfo::exists(absolutePath))
        {
            fileName = absolutePath;
        }

        if (!fileName.isEmpty())
        {
            set.addFile(fileName, fileObject.value(QStringLiteral("label")).toString(), fileObject.value(QStringLiteral("role")).toString());
        }
    }

    QJsonObject extraData = object;
    extraData.remove(QStringLiteral("format"));
    extraData.remove(QStringLiteral("version"));
    extraData.remove(QStringLiteral("name"));
    extraData.remove(QStringLiteral("files"));
    set.m_extraData = extraData;
    return set;
}

PDFPlanSet PDFPlanSet::merge(const PDFPlanSet& base, const PDFPlanSet& own, const PDFPlanSet& other)
{
    // Value changed by one program only is taken from it, this program wins otherwise
    auto mergeValue = [](const auto& baseValue, const auto& ownValue, const auto& otherValue) { return ownValue == baseValue ? otherValue : ownValue; };

    // Entries of a list or of a map found by their key: entries removed by one of the
    // programs are removed, entries added by one of them are added
    auto mergeEntry = [&mergeValue](const auto* baseEntry, const auto* ownEntry, const auto* otherEntry)
    {
        using Entry = std::remove_cv_t<std::remove_pointer_t<decltype(ownEntry)>>;
        auto toOptional = [](const Entry* entry) { return entry ? std::optional<Entry>(*entry) : std::optional<Entry>(); };
        return mergeValue(toOptional(baseEntry), toOptional(ownEntry), toOptional(otherEntry));
    };

    if (other == base || other == own)
    {
        return own;
    }
    if (own == base)
    {
        return other;
    }

    PDFPlanSet result = own;
    result.m_name = mergeValue(base.m_name, own.m_name, other.m_name);

    // Files
    if (own.m_files == base.m_files)
    {
        result.m_files = other.m_files;
    }
    else if (other.m_files != base.m_files)
    {
        result.m_files.clear();
        for (const PDFPlanSetFile& file : own.m_files)
        {
            if (std::optional<PDFPlanSetFile> merged = mergeEntry(base.getFile(base.indexOf(file.fileName)), &file, other.getFile(other.indexOf(file.fileName))))
            {
                result.m_files.push_back(std::move(*merged));
            }
        }
        for (const PDFPlanSetFile& file : other.m_files)
        {
            if (own.indexOf(file.fileName) < 0 && base.indexOf(file.fileName) < 0)
            {
                result.m_files.push_back(file);
            }
        }
    }

    // Entries of the set unknown to this class
    auto mergeObjects = [](const QJsonObject& baseObject, const QJsonObject& ownObject, const QJsonObject& otherObject)
    {
        QJsonObject object = ownObject;
        QStringList keys = ownObject.keys() + otherObject.keys();
        keys.removeDuplicates();
        for (const QString& key : keys)
        {
            // A missing entry is an undefined value
            if (ownObject.value(key) != baseObject.value(key))
            {
                continue;
            }
            if (otherObject.contains(key))
            {
                object.insert(key, otherObject.value(key));
            }
            else
            {
                object.remove(key);
            }
        }
        return object;
    };
    const QString jobKey = QStringLiteral("job");
    QJsonObject baseData = base.m_extraData;
    QJsonObject ownData = own.m_extraData;
    QJsonObject otherData = other.m_extraData;
    baseData.remove(jobKey);
    ownData.remove(jobKey);
    otherData.remove(jobKey);
    result.m_extraData = mergeObjects(baseData, ownData, otherData);

    // Job
    const PDFPlanSetJob baseJob = base.getJob();
    const PDFPlanSetJob ownJob = own.getJob();
    const PDFPlanSetJob otherJob = other.getJob();
    PDFPlanSetJob job;
    job.worksheet = PDFEstimateWorksheet::merge(baseJob.worksheet, ownJob.worksheet, otherJob.worksheet);
    job.extraData = mergeObjects(baseJob.extraData, ownJob.extraData, otherJob.extraData);
    for (const PDFTakeoffItem& item : ownJob.items)
    {
        if (std::optional<PDFTakeoffItem> merged = mergeEntry(baseJob.findItem(item.id), &item, otherJob.findItem(item.id)))
        {
            job.items.push_back(std::move(*merged));
        }
    }
    for (const PDFTakeoffItem& item : otherJob.items)
    {
        if (!ownJob.findItem(item.id) && !baseJob.findItem(item.id))
        {
            job.items.push_back(item);
        }
    }

    std::set<QString> inputIds;
    for (const PDFPlanSetJob* source : { &ownJob, &otherJob })
    {
        for (const auto& [id, inputs] : source->inputs)
        {
            inputIds.insert(id);
        }
    }
    for (const QString& id : inputIds)
    {
        PDFTakeoffPropertyList inputs = mergeValue(baseJob.getInputs(id), ownJob.getInputs(id), otherJob.getInputs(id));
        if (!inputs.empty())
        {
            job.inputs[id] = std::move(inputs);
        }
    }

    // Assemblies of the takeoff labels
    auto getLabelAssembly = [](const PDFPlanSetJob& source, const std::pair<QString, PDFAssemblyBasis>& key)
    {
        auto it = source.labelAssemblies.find(key);
        return it != source.labelAssemblies.cend() ? std::optional<QString>(it->second) : std::nullopt;
    };
    std::set<std::pair<QString, PDFAssemblyBasis>> labelKeys;
    for (const PDFPlanSetJob* source : { &ownJob, &otherJob })
    {
        for (const auto& [key, assemblyId] : source->labelAssemblies)
        {
            labelKeys.insert(key);
        }
    }
    for (const auto& key : labelKeys)
    {
        const std::optional<QString> assemblyId = mergeValue(getLabelAssembly(baseJob, key), getLabelAssembly(ownJob, key), getLabelAssembly(otherJob, key));
        if (assemblyId)
        {
            job.labelAssemblies[key] = *assemblyId;
        }
    }
    result.setJob(job);
    return result;
}

QString PDFPlanSet::getFileNameWithSuffix(const QString& fileName)
{
    // A name can contain a point (Phase 1.2), so only the suffix of the sets counts
    const QString suffix = QStringLiteral(".") + getFileSuffix();
    if (fileName.isEmpty() || fileName.endsWith(suffix, Qt::CaseInsensitive))
    {
        return fileName;
    }
    return fileName.endsWith(QLatin1Char('.')) ? fileName + getFileSuffix() : fileName + suffix;
}

bool PDFPlanSet::save(const QString& fileName, QString* errorMessage)
{
    const QString baseDirectory = QFileInfo(fileName).absolutePath();
    const QByteArray data = QJsonDocument(toJson(baseDirectory)).toJson(QJsonDocument::Indented);

    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly) || file.write(data) != data.size() || !file.commit())
    {
        if (errorMessage)
        {
            *errorMessage = tr("The plan set can't be written into the file '%1'. %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }
        return false;
    }

    m_fileName = normalizePath(fileName);
    return true;
}

std::optional<PDFPlanSet> PDFPlanSet::load(const QString& fileName, QString* errorMessage)
{
    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        if (errorMessage)
        {
            *errorMessage = tr("The plan set '%1' can't be opened. %2").arg(QDir::toNativeSeparators(fileName), file.errorString());
        }
        return std::nullopt;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        if (errorMessage)
        {
            *errorMessage = tr("The plan set '%1' is damaged. %2").arg(QDir::toNativeSeparators(fileName), parseError.errorString());
        }
        return std::nullopt;
    }

    std::optional<PDFPlanSet> set = fromJson(document.object(), QFileInfo(fileName).absolutePath(), errorMessage);
    if (set)
    {
        set->m_fileName = normalizePath(fileName);
    }
    return set;
}

int PDFPlanSetReplacePlan::getPairCount() const
{
    int count = 0;
    for (const PDFPlanSetReplaceFile& file : files)
    {
        count += int(file.pairs.size());
    }
    return count;
}

PDFDocumentPointer PDFPlanSetIndex::readDocument(const QString& fileName, QString* errorMessage)
{
    auto noPassword = [](bool* ok)
    {
        *ok = false;
        return QString();
    };

    PDFDocumentReader reader(nullptr, noPassword, true, false);
    PDFDocument document = reader.readFromFile(fileName);

    switch (reader.getReadingResult())
    {
        case PDFDocumentReader::Result::OK:
            return PDFDocumentPointer(new PDFDocument(std::move(document)));

        case PDFDocumentReader::Result::Cancelled:
            if (errorMessage)
            {
                *errorMessage = tr("The document is protected by a password. Open it in PDF4QT Editor, enter the password and save it without the password.");
            }
            break;

        case PDFDocumentReader::Result::Failed:
            if (errorMessage)
            {
                *errorMessage = reader.getErrorMessage().isEmpty() ? tr("The document can't be read.") : reader.getErrorMessage();
            }
            break;
    }

    return PDFDocumentPointer();
}

PDFPlanSetFileContent PDFPlanSetIndex::readContent(const PDFDocument* document, bool detectSheetNames)
{
    PDFPlanSetFileContent content;
    if (!document)
    {
        content.errorMessage = tr("No document.");
        return content;
    }

    content.pageCount = PDFInteger(document->getCatalog()->getPageCount());
    content.sheetNames = PDFMarkupsList::getSheetNames(document);
    content.markups = PDFMarkupsList::collect(document);
    content.worksheet = PDFEstimateWorksheet::load(document);

    // Sheets without a sheet number in the page label get it from the title block
    if (detectSheetNames && hasUnnamedSheet(content))
    {
        applyTitleBlockNames(content, findTitleBlockNames(document));
    }

    return content;
}

bool PDFPlanSetIndex::hasUnnamedSheet(const PDFPlanSetFileContent& content)
{
    return std::any_of(content.sheetNames.cbegin(), content.sheetNames.cend(), [](const QString& name) { return getSheetKey(name).isEmpty(); });
}

QStringList PDFPlanSetIndex::findTitleBlockNames(const PDFDocument* document, const PDFOperationControl* operationControl)
{
    if (!document)
    {
        return QStringList();
    }

    PDFTextLayoutStorage storage = createTextLayouts(document, operationControl);
    if (PDFOperationControl::isOperationCancelled(operationControl))
    {
        return QStringList();
    }

    const PDFSheetNames::SheetNames names = PDFSheetNames::findSheetNames(document, storage);
    QStringList result;
    result.reserve(int(names.size()));
    for (const PDFSheetNames::SheetName& name : names)
    {
        result << (name.number.trimmed().isEmpty() ? QString() : name.getName());
    }
    return result;
}

void PDFPlanSetIndex::applyTitleBlockNames(PDFPlanSetFileContent& content, const QStringList& titleBlockNames)
{
    for (int i = 0; i < content.sheetNames.size() && i < titleBlockNames.size(); ++i)
    {
        if (getSheetKey(content.sheetNames[i]).isEmpty() && !titleBlockNames[i].isEmpty())
        {
            content.sheetNames[i] = titleBlockNames[i];
        }
    }
}

QByteArray PDFPlanSetIndex::getDrawingKey(const PDFDocument* document, const QStringList& sheetNames)
{
    if (!document)
    {
        return QByteArray();
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    auto addData = [&hash](const QByteArray& data)
    {
        // Length first, so the concatenated parts are not ambiguous
        const qint64 length = data.size();
        hash.addData(QByteArrayView(reinterpret_cast<const char*>(&length), sizeof(length)));
        hash.addData(data);
    };
    const PDFObjectStorage* storage = &document->getStorage();
    auto getStream = [storage](const PDFObject& object) -> const PDFStream*
    {
        const PDFObject& dereferencedObject = storage->getObject(object);
        return dereferencedObject.isStream() ? dereferencedObject.getStream() : nullptr;
    };
    auto addStream = [&addData](const PDFStream* stream)
    {
        // Raw (encoded) data are enough, the same data with another filter is not expected
        addData(stream ? *stream->getContent() : QByteArray());
    };

    addData(sheetNames.join(QChar('\n')).toUtf8());

    const PDFCatalog* catalog = document->getCatalog();
    const size_t pageCount = catalog->getPageCount();
    addData(QByteArray::number(qint64(pageCount)));

    for (size_t pageIndex = 0; pageIndex < pageCount; ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        if (!page)
        {
            addData(QByteArray("-"));
            continue;
        }

        const QRectF mediaBox = page->getMediaBox();
        const QRectF cropBox = page->getCropBox();
        addData(QStringLiteral("%1 %2 %3 %4 %5 %6 %7 %8 %9").arg(mediaBox.left()).arg(mediaBox.top()).arg(mediaBox.width()).arg(mediaBox.height())
                                                           .arg(cropBox.left()).arg(cropBox.top()).arg(cropBox.width()).arg(cropBox.height())
                                                           .arg(int(page->getPageRotation())).toLatin1());

        // Content streams of the page
        const PDFObject& contents = storage->getObject(page->getContents());
        if (contents.isArray())
        {
            for (const PDFObject& item : *contents.getArray())
            {
                addStream(getStream(item));
            }
        }
        else
        {
            addStream(getStream(contents));
        }

        // Resources and the form XObjects of the page (images are identified by their references)
        const PDFObject resources = storage->getObject(page->getResources());
        addData(PDFDocumentWriter::getSerializedObject(resources));
        if (const PDFDictionary* resourcesDictionary = storage->getDictionaryFromObject(resources))
        {
            if (const PDFDictionary* xobjects = storage->getDictionaryFromObject(resourcesDictionary->get("XObject")))
            {
                for (size_t i = 0; i < xobjects->getCount(); ++i)
                {
                    const PDFStream* stream = getStream(xobjects->getValue(i));
                    if (stream)
                    {
                        const PDFObject& subtype = storage->getObject(stream->getDictionary()->get("Subtype"));
                        if (subtype.isName() && subtype.getString() == "Form")
                        {
                            addStream(stream);
                        }
                    }
                }
            }
        }
    }

    return hash.result();
}

PDFTextLayoutStorage PDFPlanSetIndex::createTextLayouts(const PDFDocument* document, const PDFOperationControl* operationControl)
{
    PDFDocument* modifiableDocument = const_cast<PDFDocument*>(document);
    PDFOptionalContentActivity optionalContentActivity(document, OCUsage::View, nullptr);
    PDFCMSManager cmsManager(nullptr);
    cmsManager.setDocument(document);
    PDFCMSPointer cms = cmsManager.getCurrentCMS();
    PDFMeshQualitySettings meshQualitySettings;
    PDFFontCache fontCache(DEFAULT_FONT_CACHE_LIMIT, DEFAULT_REALIZED_FONT_CACHE_LIMIT);
    PDFICCProfileCache iccProfileCache;
    PDFModifiedDocument modifiedDocument(modifiableDocument, &optionalContentActivity);
    fontCache.setDocument(modifiedDocument);
    iccProfileCache.setDocument(modifiedDocument);
    fontCache.setCacheShrinkEnabled(nullptr, false);

    const PDFCatalog* catalog = document->getCatalog();
    PDFTextLayoutStorage storage(catalog->getPageCount());

    auto generateTextLayout = [&](PDFInteger pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        if (!page || PDFOperationControl::isOperationCancelled(operationControl))
        {
            storage.setTextLayout(pageIndex, PDFTextLayout());
            return;
        }

        PDFTextLayoutGenerator generator(PDFRenderer::None, page, document, &fontCache, &iccProfileCache, cms.get(), &optionalContentActivity, QTransform(), meshQualitySettings);
        generator.setOperationControl(operationControl);
        generator.processContents();
        storage.setTextLayout(pageIndex, generator.createTextLayout());
    };

    auto pageRange = PDFIntegerRange<PDFInteger>(0, catalog->getPageCount());
    PDFExecutionPolicy::execute(PDFExecutionPolicy::Scope::Page, pageRange.begin(), pageRange.end(), generateTextLayout);

    fontCache.setCacheShrinkEnabled(nullptr, true);
    return storage;
}

PDFPlanSetFileContent PDFPlanSetIndex::readFile(const QString& fileName)
{
    PDFPlanSetFileContent content;
    const QFileInfo fileInfo(fileName);
    if (!fileInfo.exists())
    {
        content.errorMessage = tr("The file does not exist.");
        return content;
    }

    // The time is taken before the reading, a file saved meanwhile is read once more
    const QDateTime lastModified = fileInfo.lastModified();

    QString errorMessage;
    PDFDocumentPointer document = readDocument(fileName, &errorMessage);
    if (!document)
    {
        content.errorMessage = errorMessage;
        content.lastModified = lastModified;
        return content;
    }

    content = readContent(document.data(), true);
    content.lastModified = lastModified;
    return content;
}

PDFPlanSetFileContent PDFPlanSetIndex::readFileQuickly(const QString& fileName, const PDFPlanSetSheetNameCache* cache, PDFDocumentPointer* document)
{
    PDFPlanSetFileContent content;
    const QFileInfo fileInfo(fileName);
    if (!fileInfo.exists())
    {
        content.errorMessage = tr("The file does not exist.");
        return content;
    }

    // The time is taken before the reading, a file saved meanwhile is read once more
    const QDateTime lastModified = fileInfo.lastModified();

    QString errorMessage;
    PDFDocumentPointer readDocument = PDFPlanSetIndex::readDocument(fileName, &errorMessage);
    if (!readDocument)
    {
        content.errorMessage = errorMessage;
        content.lastModified = lastModified;
        return content;
    }

    content = readContent(readDocument.data(), false);
    content.lastModified = lastModified;

    if (hasUnnamedSheet(content))
    {
        content.drawingKey = getDrawingKey(readDocument.data(), content.sheetNames);
        std::optional<QStringList> titleBlockNames = cache ? cache->find(content.drawingKey) : std::nullopt;
        if (titleBlockNames)
        {
            applyTitleBlockNames(content, *titleBlockNames);
        }
        else
        {
            content.titleBlockNamesPending = true;
            if (document)
            {
                *document = std::move(readDocument);
            }
        }
    }

    return content;
}

void PDFPlanSetSheetNameCache::load(const QString& fileName)
{
    m_entries.clear();

    QFile file(fileName);
    if (!file.open(QFile::ReadOnly))
    {
        return;
    }

    const QJsonArray entries = QJsonDocument::fromJson(file.readAll()).object().value("entries").toArray();
    for (const QJsonValue& value : entries)
    {
        const QJsonObject object = value.toObject();
        Entry entry;
        entry.key = QByteArray::fromHex(object.value("key").toString().toLatin1());
        for (const QJsonValue& name : object.value("names").toArray())
        {
            entry.names << name.toString();
        }

        if (!entry.key.isEmpty())
        {
            insert(entry.key, entry.names);
        }
    }
}

bool PDFPlanSetSheetNameCache::save(const QString& fileName) const
{
    QJsonArray entries;
    for (const Entry& entry : m_entries)
    {
        QJsonObject object;
        object.insert("key", QString::fromLatin1(entry.key.toHex()));
        object.insert("names", QJsonArray::fromStringList(entry.names));
        entries.append(object);
    }

    QJsonObject root;
    root.insert("format", 1);
    root.insert("entries", entries);

    QDir().mkpath(QFileInfo(fileName).absolutePath());
    QSaveFile file(fileName);
    if (!file.open(QFile::WriteOnly | QFile::Truncate))
    {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

std::optional<QStringList> PDFPlanSetSheetNameCache::find(const QByteArray& key) const
{
    auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [&key](const Entry& entry) { return entry.key == key; });
    if (it != m_entries.cend())
    {
        return it->names;
    }
    return std::nullopt;
}

void PDFPlanSetSheetNameCache::insert(const QByteArray& key, const QStringList& titleBlockNames)
{
    m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(), [&key](const Entry& entry) { return entry.key == key; }), m_entries.end());
    m_entries.push_back(Entry{ key, titleBlockNames });

    if (m_entries.size() > size_t(MAXIMUM_ENTRIES))
    {
        m_entries.erase(m_entries.begin(), std::next(m_entries.begin(), m_entries.size() - MAXIMUM_ENTRIES));
    }
}

QString PDFPlanSetSheetNameCache::getDefaultFileName()
{
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("plan-set-sheet-names.json"));
}

QString PDFPlanSetIndex::getSheetKey(const QString& sheetName)
{
    QString number;
    QString title;
    PDFSheetNames::parsePageLabel(sheetName, number, title);

    if (number.isEmpty())
    {
        // A name, which starts by a sheet number not recognized by the label parser ("E1 PLAN")
        const QString firstWord = sheetName.simplified().section(QChar(' '), 0, 0);
        const bool hasDigit = std::any_of(firstWord.cbegin(), firstWord.cend(), [](QChar character) { return character.isDigit(); });
        const bool hasLetter = std::any_of(firstWord.cbegin(), firstWord.cend(), [](QChar character) { return character.isLetter(); });
        static const QRegularExpression genericExpression(QStringLiteral("^(?:PAGE|SHEET|LAYOUT)\\d*$"), QRegularExpression::CaseInsensitiveOption);
        if (hasDigit && hasLetter && firstWord.size() <= 12 && !genericExpression.match(firstWord).hasMatch())
        {
            number = firstWord;
        }
    }

    QString key;
    key.reserve(number.size());
    for (QChar character : number)
    {
        if (character.isLetterOrNumber())
        {
            key += character.toUpper();
        }
    }

    // Leading zeros of the number part are not significant (E-01 = E-1)
    static const QRegularExpression leadingZerosExpression(QStringLiteral("(?<=^|[A-Z])0+(?=\\d)"));
    key.remove(leadingZerosExpression);
    return key;
}

PDFPlanSetSheets PDFPlanSetIndex::createSheets(const PDFPlanSet& set, const PDFPlanSetFileContents& contents)
{
    PDFPlanSetSheets sheets;

    const size_t fileCount = std::min(set.getFileCount(), contents.size());
    for (size_t fileIndex = 0; fileIndex < fileCount; ++fileIndex)
    {
        const PDFPlanSetFileContent& content = contents[fileIndex];
        if (!content.isValid())
        {
            continue;
        }

        const PDFPlanSetFile& file = set.getFiles()[fileIndex];
        for (PDFInteger pageIndex = 0; pageIndex < content.pageCount; ++pageIndex)
        {
            PDFPlanSetSheet sheet;
            sheet.fileIndex = int(fileIndex);
            sheet.pageIndex = pageIndex;
            sheet.sheetName = pageIndex < content.sheetNames.size() ? content.sheetNames[pageIndex] : tr("Page %1").arg(pageIndex + 1);
            sheet.key = getSheetKey(sheet.sheetName);
            sheet.name = sheet.sheetName;

            // One PDF for each sheet: the file name is the name of the sheet
            if (sheet.key.isEmpty() && content.pageCount == 1)
            {
                const QString baseName = file.label.isEmpty() ? QFileInfo(file.fileName).completeBaseName() : file.label;
                sheet.key = getSheetKey(baseName);
                sheet.name = baseName;
            }

            sheets.push_back(std::move(sheet));
        }
    }

    // Names used in more files get the name of the file
    std::map<QString, std::set<int>> filesOfName;
    std::map<QString, int> sheetsOfKey;
    for (const PDFPlanSetSheet& sheet : sheets)
    {
        filesOfName[sheet.name.toCaseFolded()].insert(sheet.fileIndex);
        if (!sheet.key.isEmpty())
        {
            ++sheetsOfKey[sheet.key];
        }
    }

    for (PDFPlanSetSheet& sheet : sheets)
    {
        if (filesOfName[sheet.name.toCaseFolded()].size() > 1)
        {
            const PDFPlanSetFile& file = set.getFiles()[sheet.fileIndex];
            const QString fileName = file.label.isEmpty() ? QFileInfo(file.fileName).completeBaseName() : file.label;
            sheet.name = QStringLiteral("%1 / %2").arg(fileName, sheet.name);
        }

        sheet.duplicateKey = !sheet.key.isEmpty() && sheetsOfKey[sheet.key] > 1;
    }

    return sheets;
}

PDFMarkupsListItems PDFPlanSetIndex::collectMarkups(const PDFPlanSetSheets& sheets,
                                                    const PDFPlanSetFileContents& contents,
                                                    std::vector<int>* fileIndices)
{
    PDFMarkupsListItems items;
    if (fileIndices)
    {
        fileIndices->clear();
    }

    // Index of the first sheet of each file (sheets are ordered by the files and the pages)
    std::map<int, size_t> firstSheet;
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        firstSheet.emplace(sheets[i].fileIndex, i);
    }

    for (size_t fileIndex = 0; fileIndex < contents.size(); ++fileIndex)
    {
        const PDFPlanSetFileContent& content = contents[fileIndex];
        auto it = firstSheet.find(int(fileIndex));
        if (!content.isValid() || it == firstSheet.cend())
        {
            continue;
        }

        for (PDFMarkupsListItem item : content.markups)
        {
            const size_t sheetIndex = it->second + size_t(std::max<PDFInteger>(item.pageIndex, 0));
            if (sheetIndex < sheets.size() && sheets[sheetIndex].fileIndex == int(fileIndex) && sheets[sheetIndex].pageIndex == item.pageIndex)
            {
                item.sheet = sheets[sheetIndex].name;
            }

            items.push_back(std::move(item));
            if (fileIndices)
            {
                fileIndices->push_back(int(fileIndex));
            }
        }
    }

    return items;
}

int PDFPlanSetIndex::findSheet(const PDFPlanSetSheets& sheets, int fileIndex, PDFInteger pageIndex)
{
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        if (sheets[i].fileIndex == fileIndex && sheets[i].pageIndex == pageIndex)
        {
            return int(i);
        }
    }

    return -1;
}

PDFPlanSetFindResults PDFPlanSetIndex::find(const PDFDocument* document, int fileIndex, const QRegularExpression& expression)
{
    PDFPlanSetFindResults results;
    if (!document || !PDFRedactSearch::isValidExpression(expression))
    {
        return results;
    }

    const PDFTextLayoutStorage storage = createTextLayouts(document);
    const PDFRedactSearch::Matches matches = PDFRedactSearch::find(storage, expression);

    results.reserve(matches.size());
    for (const PDFRedactSearch::Match& match : matches)
    {
        PDFPlanSetFindResult result;
        result.fileIndex = fileIndex;
        result.pageIndex = match.pageIndex;
        result.matched = match.matched;
        result.context = match.context;
        result.rectangle = match.getBoundingRect();
        results.push_back(std::move(result));
    }

    // AutoCAD writes the text of SHX fonts as invisible annotations, the text is in their contents
    const PDFObjectStorage* objectStorage = &document->getStorage();
    PDFDocumentDataLoaderDecorator loader(document);
    const PDFCatalog* catalog = document->getCatalog();
    for (PDFInteger pageIndex = 0; pageIndex < PDFInteger(catalog->getPageCount()); ++pageIndex)
    {
        const PDFPage* page = catalog->getPage(pageIndex);
        if (!page)
        {
            continue;
        }

        for (const PDFObjectReference& annotation : page->getAnnotations())
        {
            const PDFDictionary* dictionary = objectStorage->getDictionaryFromObject(objectStorage->getObjectByReference(annotation));
            if (!PDFSheetReplace::isDrawingAnnotation(objectStorage, dictionary))
            {
                continue;
            }

            const QString contents = loader.readTextStringFromDictionary(dictionary, "Contents", QString());
            QRegularExpressionMatchIterator iterator = expression.globalMatch(contents);
            while (iterator.hasNext())
            {
                const QRegularExpressionMatch match = iterator.next();
                if (match.capturedLength() == 0)
                {
                    continue;
                }

                PDFPlanSetFindResult result;
                result.fileIndex = fileIndex;
                result.pageIndex = pageIndex;
                result.matched = match.captured();
                result.context = contents.simplified();
                result.rectangle = loader.readRectangle(dictionary->get("Rect"), QRectF()).normalized();
                results.push_back(std::move(result));
            }
        }
    }

    std::stable_sort(results.begin(), results.end(), [](const PDFPlanSetFindResult& l, const PDFPlanSetFindResult& r) { return l.pageIndex < r.pageIndex; });
    return results;
}

PDFPlanSetReplacePlan PDFPlanSetIndex::createReplacePlan(const PDFPlanSet& set,
                                                         const PDFPlanSetFileContents& contents,
                                                         const QString& revisionFileName,
                                                         const QStringList& revisionSheetNames)
{
    PDFPlanSetReplacePlan plan;

    const PDFPlanSetSheets sheets = createSheets(set, contents);
    const PDFInteger revisionPageCount = revisionSheetNames.size();

    std::vector<bool> revisionPaired(revisionPageCount, false);
    std::set<std::pair<int, PDFInteger>> sheetPaired;
    std::map<int, PDFSheetReplacePairs> pairsOfFile;

    auto addPair = [&](int fileIndex, PDFInteger pageIndex, PDFInteger revisionPageIndex)
    {
        PDFSheetReplacePair pair;
        pair.pageIndex = pageIndex;
        pair.revisionPageIndex = revisionPageIndex;
        pairsOfFile[fileIndex].push_back(pair);
        revisionPaired[revisionPageIndex] = true;
        sheetPaired.insert(std::make_pair(fileIndex, pageIndex));
    };

    // 1) File of the set with the same name as the revision
    const QString revisionName = QFileInfo(revisionFileName).fileName();
    for (size_t fileIndex = 0; fileIndex < std::min(set.getFileCount(), contents.size()); ++fileIndex)
    {
        const PDFPlanSetFileContent& content = contents[fileIndex];
        const QString fileName = set.getFiles()[fileIndex].fileName;
        if (!content.isValid() || PDFPlanSet::isSameFile(fileName, revisionFileName) || QFileInfo(fileName).fileName().compare(revisionName, Qt::CaseInsensitive) != 0)
        {
            continue;
        }

        // Same sheet names first
        for (PDFInteger revisionPageIndex = 0; revisionPageIndex < revisionPageCount; ++revisionPageIndex)
        {
            if (revisionPaired[revisionPageIndex])
            {
                continue;
            }

            for (PDFInteger pageIndex = 0; pageIndex < content.pageCount && pageIndex < content.sheetNames.size(); ++pageIndex)
            {
                if (!sheetPaired.count(std::make_pair(int(fileIndex), pageIndex)) &&
                    content.sheetNames[pageIndex].compare(revisionSheetNames[revisionPageIndex], Qt::CaseInsensitive) == 0)
                {
                    addPair(int(fileIndex), pageIndex, revisionPageIndex);
                    break;
                }
            }
        }

        // Then the other pages in their order
        PDFInteger pageIndex = 0;
        for (PDFInteger revisionPageIndex = 0; revisionPageIndex < revisionPageCount; ++revisionPageIndex)
        {
            if (revisionPaired[revisionPageIndex])
            {
                continue;
            }

            while (pageIndex < content.pageCount && sheetPaired.count(std::make_pair(int(fileIndex), pageIndex)))
            {
                ++pageIndex;
            }

            if (pageIndex < content.pageCount)
            {
                addPair(int(fileIndex), pageIndex, revisionPageIndex);
            }
        }
        break;
    }

    // 2) Sheets of the set with the same sheet number
    std::map<QString, std::vector<size_t>> sheetsOfKey;
    for (size_t i = 0; i < sheets.size(); ++i)
    {
        if (!sheets[i].key.isEmpty())
        {
            sheetsOfKey[sheets[i].key].push_back(i);
        }
    }

    for (PDFInteger revisionPageIndex = 0; revisionPageIndex < revisionPageCount; ++revisionPageIndex)
    {
        if (revisionPaired[revisionPageIndex])
        {
            continue;
        }

        QString key = getSheetKey(revisionSheetNames[revisionPageIndex]);
        if (key.isEmpty() && revisionPageCount == 1)
        {
            key = getSheetKey(QFileInfo(revisionFileName).completeBaseName());
        }

        auto it = sheetsOfKey.find(key);
        if (key.isEmpty() || it == sheetsOfKey.cend() || it->second.size() != 1)
        {
            continue;
        }

        const PDFPlanSetSheet& sheet = sheets[it->second.front()];
        if (!sheetPaired.count(std::make_pair(sheet.fileIndex, sheet.pageIndex)) && !PDFPlanSet::isSameFile(set.getFiles()[sheet.fileIndex].fileName, revisionFileName))
        {
            addPair(sheet.fileIndex, sheet.pageIndex, revisionPageIndex);
        }
    }

    for (auto& [fileIndex, pairs] : pairsOfFile)
    {
        std::sort(pairs.begin(), pairs.end(), [](const PDFSheetReplacePair& l, const PDFSheetReplacePair& r) { return l.pageIndex < r.pageIndex; });

        PDFPlanSetReplaceFile file;
        file.fileIndex = fileIndex;
        file.pairs = std::move(pairs);
        plan.files.push_back(std::move(file));
    }

    for (PDFInteger revisionPageIndex = 0; revisionPageIndex < revisionPageCount; ++revisionPageIndex)
    {
        if (!revisionPaired[revisionPageIndex])
        {
            plan.unmatchedPages.push_back(revisionPageIndex);
            plan.unmatchedNames << revisionSheetNames[revisionPageIndex];
        }
    }

    return plan;
}

}   // namespace pdf
