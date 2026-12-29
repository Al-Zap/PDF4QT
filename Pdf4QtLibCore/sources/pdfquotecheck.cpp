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

#include "pdfquotecheck.h"
#include "pdfjsonhelper.h"
#include "pdfplanreview.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>

#include <algorithm>

namespace pdf
{

void PDFQuoteHistory::add(PDFQuoteHistoryEntry entry)
{
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&entry](const PDFQuoteHistoryEntry& existing)
    {
        return existing.project == entry.project && existing.date == entry.date;
    }), entries.end());
    entries.push_back(std::move(entry));

    if (entries.size() > MAX_ENTRIES)
    {
        entries.erase(entries.begin(), entries.begin() + (entries.size() - MAX_ENTRIES));
    }
}

std::optional<PDFReal> PDFQuoteHistory::getMedianPricePerBase(const QString& exceptProject, int minimumCount, int* count) const
{
    std::vector<PDFReal> prices;
    for (const PDFQuoteHistoryEntry& entry : entries)
    {
        if (entry.bases > 0.0 && entry.total > 0.0 && (exceptProject.isEmpty() || entry.project != exceptProject))
        {
            prices.push_back(entry.getPricePerBase());
        }
    }

    if (count)
    {
        *count = int(prices.size());
    }
    if (prices.empty() || int(prices.size()) < minimumCount)
    {
        return std::nullopt;
    }

    std::sort(prices.begin(), prices.end());
    const size_t middle = prices.size() / 2;
    return (prices.size() % 2 == 1) ? prices[middle] : (prices[middle - 1] + prices[middle]) / 2.0;
}

QByteArray PDFQuoteHistory::toJson() const
{
    QJsonArray array;
    for (const PDFQuoteHistoryEntry& entry : entries)
    {
        QJsonObject object;
        object["project"] = entry.project;
        object["date"] = entry.date.toString(Qt::ISODate);
        object["total"] = entry.total;
        object["bases"] = entry.bases;
        array.append(object);
    }

    QJsonObject object;
    object["version"] = 1;
    object["quotes"] = array;
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFQuoteHistory PDFQuoteHistory::fromJson(const QByteArray& data)
{
    PDFQuoteHistory history;
    for (const QJsonValue& value : QJsonDocument::fromJson(data).object()["quotes"].toArray())
    {
        const QJsonObject object = value.toObject();
        PDFQuoteHistoryEntry entry;
        entry.project = object["project"].toString();
        entry.date = QDate::fromString(object["date"].toString(), Qt::ISODate);
        entry.total = object["total"].toDouble();
        entry.bases = object["bases"].toDouble();
        if (entry.date.isValid() && std::isfinite(entry.total) && std::isfinite(entry.bases) && entry.total >= 0.0 && entry.bases >= 0.0)
        {
            history.entries.push_back(std::move(entry));
        }
    }
    return history;
}

QString PDFQuoteHistory::getDefaultFileName()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_QUOTE_HISTORY");
    if (!fileName.isEmpty())
    {
        return fileName;
    }
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("quote-history.json"));
}

PDFQuoteHistory PDFQuoteHistory::load(const QString& fileName)
{
    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (!file.open(QFile::ReadOnly))
    {
        return PDFQuoteHistory();
    }
    return fromJson(file.readAll());
}

bool PDFQuoteHistory::save(const PDFQuoteHistory& history, const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    QDir().mkpath(QFileInfo(effectiveFileName).absolutePath());

    // A damaged history is kept under another name, the past quotes could be recovered from it
    if (!PDFJsonHelper::keepDamagedFile(effectiveFileName))
    {
        return false;
    }

    QSaveFile file(effectiveFileName);
    return file.open(QFile::WriteOnly) && file.write(history.toJson()) >= 0 && file.commit();
}

PDFQuoteCheckIssues PDFQuoteCheck::check(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFQuoteCheckInputs& inputs)
{
    PDFQuoteCheckIssues issues;
    auto add = [&issues](PDFQuoteCheckIssue::Severity severity, const QString& message) { issues.push_back(PDFQuoteCheckIssue{ severity, message }); };
    auto getLines = [](const QString& text)
    {
        QStringList lines;
        for (const QString& line : text.split(QLatin1Char('\n')))
        {
            if (!line.trimmed().isEmpty())
            {
                lines << line.trimmed();
            }
        }
        return lines;
    };

    auto getList = [](const QStringList& items)
    {
        constexpr int MAX_LISTED = 8;
        QStringList listed = items.mid(0, MAX_LISTED);
        if (items.size() > MAX_LISTED)
        {
            listed << PDFTranslationContext::tr("and %1 more").arg(items.size() - MAX_LISTED);
        }
        return listed.join(QStringLiteral(", "));
    };

    // Plans, whose takeoff is not in the bid
    if (!result.unreadFiles.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Error, PDFEstimator::getUnreadFilesError(result.unreadFiles));
    }

    // Prices
    if (result.hasPlaceholders())
    {
        add(PDFQuoteCheckIssue::Severity::Error, result.getPlaceholderError());
    }
    if (result.unpricedCount > 0)
    {
        add(PDFQuoteCheckIssue::Severity::Error, PDFTranslationContext::tr("%n takeoff row(s) have no price - every row needs an assembly, or it has to be excluded.", nullptr, result.unpricedCount));
    }
    if (!inputs.unconfirmedPrices.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("Priced as on an earlier job and not confirmed for this one: %1. The same name can be another fixture here - confirm the prices.").arg(getList(inputs.unconfirmedPrices)));
    }
    if (!result.formulaErrorItems.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Error, PDFTranslationContext::tr("The formula of the quantity fails for some markups, so the quantity is too small: %1.").arg(getList(result.formulaErrorItems)));
    }
    if (result.laborHoursWithoutRate > 0.0)
    {
        add(PDFQuoteCheckIssue::Severity::Error, PDFTranslationContext::tr("%1 hr of labor are priced at $0 - the price library has no crew for them, or their crew has no rate.").arg(PDFMarkupsList::formatValue(result.laborHoursWithoutRate)));
    }
    if (!result.multiplePricedRows.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("Priced by two assemblies of the same name, probably twice: %1. Remove or rename one of them in the price library.").arg(getList(result.multiplePricedRows)));
    }
    if (!result.unknownLaborFactors.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("Labor factors, which are not in the price library, so the labor is priced without them: %1.").arg(getList(result.unknownLaborFactors)));
    }

    if (!result.zeroPriceItems.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The price is $0: %1.").arg(getList(result.zeroPriceItems)));
    }
    if (!result.staleOverrides.isEmpty() && result.unreadFiles.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The job details have %n change(s) of lines, which are no longer in the takeoff - look there.", nullptr, int(result.staleOverrides.size())));
    }

    if (!result.changedTakeoffItems.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The plan has changed since the quantity was typed in the job details, the bid still has the typed quantity: %1.").arg(getList(result.changedTakeoffItems)));
    }

    if (!(result.base.total > 0.0))
    {
        add(PDFQuoteCheckIssue::Severity::Error, PDFTranslationContext::tr("The base bid is zero."));
    }

    // Drawings
    if (inputs.unscaledMeasurements > 0)
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("%n measurement(s) were drawn on sheets without a scale, so the quantities are sizes on the paper - set the scale in the editor (Measure > Auto Scale) and choose Measure Again.", nullptr, inputs.unscaledMeasurements));
    }
    if (inputs.missingSheets > 0)
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The drawings refer to %n sheet(s) not in the set - ask for what is missing.", nullptr, inputs.missingSheets));
    }
    if (inputs.reviewProblems > 0)
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The plan review marked %n problem(s) on the sheets.", nullptr, inputs.reviewProblems));
    }
    const QStringList addenda = getLines(job.addenda);
    if (!addenda.isEmpty() && !job.addendaReviewed)
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("Addenda not reviewed: %1.").arg(addenda.join(QStringLiteral(", "))));
    }
    const QStringList questions = getLines(job.openQuestions);
    if (!questions.isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("%n open question(s): %1", nullptr, int(questions.size())).arg(questions.join(QStringLiteral("; "))));
    }
    if (job.lumpSumQuote && job.drawings.trimmed().isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The quote doesn't name the drawings it is based on."));
    }
    if (job.lumpSumQuote && job.revision.trimmed().isEmpty())
    {
        add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("The quote doesn't name the revision of the drawings."));
    }

    // Quantities
    for (const PDFWorksheetScopeLine& line : result.scopeLines)
    {
        if (line.partlyChanged && job.lumpSumQuote)
        {
            add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("%1: the quantity of some of its cost lines was changed in the job details, the scope of the quote still says %2 %3.")
                .arg(line.label, PDFMarkupsList::formatValue(line.quantity), line.unit));
        }
        if (line.isOverNotToExceed())
        {
            add(PDFQuoteCheckIssue::Severity::Warning, PDFTranslationContext::tr("%1: %2 %3 on the plan, more than the not-to-exceed %4 %3.")
                .arg(line.label, PDFMarkupsList::formatValue(line.quantity), line.unit, PDFMarkupsList::formatValue(line.notToExceed)));
        }
    }
    for (const QString& warning : inputs.circuitWarnings)
    {
        add(PDFQuoteCheckIssue::Severity::Warning, warning);
    }
    if (inputs.poleCounts)
    {
        for (const PDFPoleCountIssue& issue : inputs.poleCounts->issues)
        {
            add(PDFQuoteCheckIssue::Severity::Warning, issue.sheet.isEmpty() ? issue.message : PDFTranslationContext::tr("%1: %2").arg(issue.sheet, issue.message));
        }

        // Price per base compared with the past quotes
        const PDFReal bases = inputs.poleCounts->bases;
        int count = 0;
        const std::optional<PDFReal> median = inputs.history.getMedianPricePerBase(job.projectName, inputs.minimumHistoryCount, &count);
        if (bases > 0.0 && result.base.total > 0.0 && median && *median > 0.0)
        {
            const PDFReal pricePerBase = result.base.total / bases;
            const PDFReal difference = (pricePerBase - *median) / *median * 100.0;
            if (qAbs(difference) > inputs.pricePerBaseTolerance)
            {
                const QString text = difference > 0.0 ? PDFTranslationContext::tr("The price per base %1 is %2 % above the median %3 of %4 past quotes.")
                                                      : PDFTranslationContext::tr("The price per base %1 is %2 % below the median %3 of %4 past quotes.");
                add(PDFQuoteCheckIssue::Severity::Warning, text.arg(PDFEstimator::formatCurrency(pricePerBase)).arg(qRound(qAbs(difference))).arg(PDFEstimator::formatCurrency(*median)).arg(count));
            }
        }
    }

    return issues;
}

int PDFQuoteCheck::countUnscaledMeasurements(const PDFMarkupsListItems& markups)
{
    return int(std::count_if(markups.cbegin(), markups.cend(), [](const PDFMarkupsListItem& item)
    {
        // Hidden markups are priced too
        if (!PDFEstimator::isPriced(item) || (item.kind != PDFMarkupKind::Length && item.kind != PDFMarkupKind::Area))
        {
            return false;
        }

        // No measure at all, the values are in points
        if (item.scale.isEmpty())
        {
            return item.lengthUnit == PDFTranslationContext::tr("pt") || item.areaUnit == PDFTranslationContext::tr("sq pt");
        }

        // Real size of the paper, for example 1 mm = 1 mm
        const QStringList sides = item.scale.split(QLatin1Char('='));
        return sides.size() == 2 && sides.front().simplified() == sides.back().simplified();
    }));
}

void PDFQuoteCheck::countPlanReviewClouds(const PDFMarkupsListItems& markups, int* missingSheets, int* otherProblems)
{
    int missing = 0;
    int other = 0;
    const QString subject = PDFPlanReview::getCloudSubject();
    const QString missingSheetText = PDFPlanReview::getKindName(PDFPlanReviewIssue::Kind::MissingSheet);
    for (const PDFMarkupsListItem& item : markups)
    {
        if (item.subject != subject || item.hidden)
        {
            continue;
        }
        // Clouds of the sheets not in the set have the text of the problem as the comment
        if (item.contents.contains(missingSheetText, Qt::CaseInsensitive) || item.contents.contains(PDFTranslationContext::tr("but it is not in the set"), Qt::CaseInsensitive))
        {
            ++missing;
        }
        else
        {
            ++other;
        }
    }

    if (missingSheets)
    {
        *missingSheets = missing;
    }
    if (otherProblems)
    {
        *otherProblems = other;
    }
}

bool PDFQuoteCheck::hasErrors(const PDFQuoteCheckIssues& issues)
{
    return std::any_of(issues.cbegin(), issues.cend(), [](const PDFQuoteCheckIssue& issue) { return issue.severity == PDFQuoteCheckIssue::Severity::Error; });
}

QString PDFQuoteCheck::getText(const PDFQuoteCheckIssues& issues)
{
    QStringList lines;
    for (const PDFQuoteCheckIssue& issue : issues)
    {
        lines << (issue.severity == PDFQuoteCheckIssue::Severity::Error ? PDFTranslationContext::tr("Error: %1") : PDFTranslationContext::tr("Warning: %1")).arg(issue.message);
    }
    return lines.join(QLatin1Char('\n'));
}

PDFQuoteHistoryEntry PDFQuoteCheck::createHistoryEntry(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const std::optional<PDFPoleCounts>& poleCounts, const QDate& date)
{
    PDFQuoteHistoryEntry entry;
    entry.project = job.projectName;
    entry.date = date;
    entry.total = result.base.total;
    entry.bases = poleCounts ? poleCounts->bases : 0.0;
    return entry;
}

}   // namespace pdf
