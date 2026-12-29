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

#include "pdfbidlog.h"
#include "pdfestimate.h"
#include "pdfjsonhelper.h"
#include "pdfpricelist.h"
#include "pdfutils.h"

#include <QDir>
#include <QFile>
#include <QUuid>
#include <QLocale>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <set>

namespace pdf
{

/// Helper functions of the bid log
class PDFBidLogHelper
{
public:
    PDFBidLogHelper() = delete;

    /// Key of a job file: the same file gives the same key however its path is written
    static QString getFileKey(const QString& fileName)
    {
        if (fileName.trimmed().isEmpty())
        {
            return QString();
        }
        return QDir::cleanPath(QFileInfo(fileName.trimmed()).absoluteFilePath()).toCaseFolded();
    }

    static void writeDate(QJsonObject& object, const char* key, const QDate& date)
    {
        if (date.isValid())
        {
            object[QLatin1String(key)] = date.toString(Qt::ISODate);
        }
    }

    static QDate readDate(const QJsonObject& object, const char* key)
    {
        return QDate::fromString(object[QLatin1String(key)].toString(), Qt::ISODate);
    }

    /// Date, by which the decided bids are ordered
    static QDate getDecisionDate(const PDFBidLogEntry& entry)
    {
        for (const QDate& date : { entry.decidedDate, entry.sentDate, entry.dueDate, entry.updatedDate })
        {
            if (date.isValid())
            {
                return date;
            }
        }
        return QDate();
    }
};

bool PDFBidLogEntry::getDaysToDue(const QDate& today, int& days) const
{
    if (!dueDate.isValid() || !today.isValid())
    {
        return false;
    }

    days = int(today.daysTo(dueDate));
    return true;
}

QJsonObject PDFBidLogEntry::toJson() const
{
    QJsonObject object;
    object["id"] = id;
    if (!jobFile.isEmpty())
    {
        object["jobFile"] = jobFile;
    }
    object["project"] = project;
    object["client"] = client;
    PDFBidLogHelper::writeDate(object, "dueDate", dueDate);
    object["amount"] = amount;
    object["status"] = PDFBidLog::getStatusKey(status);
    PDFBidLogHelper::writeDate(object, "sentDate", sentDate);
    PDFBidLogHelper::writeDate(object, "decidedDate", decidedDate);
    PDFBidLogHelper::writeDate(object, "updatedDate", updatedDate);
    if (!notes.isEmpty())
    {
        object["notes"] = notes;
    }
    return object;
}

PDFBidLogEntry PDFBidLogEntry::fromJson(const QJsonObject& object)
{
    PDFBidLogEntry entry;
    entry.id = object["id"].toString();
    entry.jobFile = object["jobFile"].toString();
    entry.project = object["project"].toString();
    entry.client = object["client"].toString();
    entry.dueDate = PDFBidLogHelper::readDate(object, "dueDate");
    entry.amount = object["amount"].toDouble();
    if (!std::isfinite(entry.amount) || entry.amount < 0.0)
    {
        entry.amount = 0.0;
    }
    entry.status = PDFBidLog::getStatusFromKey(object["status"].toString());
    entry.sentDate = PDFBidLogHelper::readDate(object, "sentDate");
    entry.decidedDate = PDFBidLogHelper::readDate(object, "decidedDate");
    entry.updatedDate = PDFBidLogHelper::readDate(object, "updatedDate");
    entry.notes = object["notes"].toString();
    return entry;
}

PDFBidLogEntry* PDFBidLog::findEntry(const QString& id)
{
    auto it = std::find_if(entries.begin(), entries.end(), [&id](const PDFBidLogEntry& entry) { return entry.id == id; });
    return it != entries.end() ? &*it : nullptr;
}

const PDFBidLogEntry* PDFBidLog::findEntry(const QString& id) const
{
    return const_cast<PDFBidLog*>(this)->findEntry(id);
}

PDFBidLogEntry* PDFBidLog::findJob(const QString& jobFile)
{
    const QString key = PDFBidLogHelper::getFileKey(jobFile);
    if (key.isEmpty())
    {
        return nullptr;
    }

    auto it = std::find_if(entries.begin(), entries.end(), [&key](const PDFBidLogEntry& entry) { return PDFBidLogHelper::getFileKey(entry.jobFile) == key; });
    return it != entries.end() ? &*it : nullptr;
}

const PDFBidLogEntry* PDFBidLog::findJob(const QString& jobFile) const
{
    return const_cast<PDFBidLog*>(this)->findJob(jobFile);
}

bool PDFBidLog::recordJob(const QString& jobFile, const QString& project, const QString& client, const QDate& dueDate, PDFReal amount, const QDate& today)
{
    if (PDFBidLogHelper::getFileKey(jobFile).isEmpty())
    {
        return false;
    }

    // An amount, which is not known (NaN), does not erase the amount of the log
    const PDFReal validAmount = (std::isfinite(amount) && amount > 0.0) ? amount : 0.0;
    PDFBidLogEntry* entry = findJob(jobFile);
    if (!entry)
    {
        PDFBidLogEntry newEntry;
        newEntry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        newEntry.jobFile = QDir::cleanPath(QFileInfo(jobFile.trimmed()).absoluteFilePath());
        newEntry.project = project.simplified().isEmpty() ? QFileInfo(jobFile).completeBaseName() : project.simplified();
        newEntry.client = client.simplified();
        newEntry.dueDate = dueDate;
        newEntry.amount = validAmount;
        newEntry.updatedDate = today;
        entries.push_back(std::move(newEntry));
        return true;
    }

    const PDFBidLogEntry oldEntry = *entry;
    if (!project.simplified().isEmpty())
    {
        entry->project = project.simplified();
    }
    if (!client.simplified().isEmpty())
    {
        entry->client = client.simplified();
    }
    entry->updatedDate = today;

    // The amount and the due date of a decided bid are history
    if (entry->isOpen())
    {
        if (dueDate.isValid())
        {
            entry->dueDate = dueDate;
        }
        if (!std::isnan(amount))
        {
            entry->amount = validAmount;
        }
    }

    return !(*entry == oldEntry);
}

bool PDFBidLog::setStatus(const QString& id, PDFBidStatus status, const QDate& today)
{
    PDFBidLogEntry* entry = findEntry(id);
    if (!entry || entry->status == status)
    {
        return false;
    }

    entry->status = status;
    switch (status)
    {
        case PDFBidStatus::Estimating:
            entry->sentDate = QDate();
            entry->decidedDate = QDate();
            break;

        case PDFBidStatus::Sent:
            if (!entry->sentDate.isValid())
            {
                entry->sentDate = today;
            }
            entry->decidedDate = QDate();
            break;

        default:
            entry->decidedDate = today;
            break;
    }

    return true;
}

QString PDFBidLog::addEntry(PDFBidLogEntry entry)
{
    if (entry.id.isEmpty() || findEntry(entry.id))
    {
        entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    const QString id = entry.id;
    entries.push_back(std::move(entry));
    return id;
}

bool PDFBidLog::removeEntry(const QString& id)
{
    auto it = std::remove_if(entries.begin(), entries.end(), [&id](const PDFBidLogEntry& entry) { return entry.id == id; });
    if (it == entries.end())
    {
        return false;
    }

    entries.erase(it, entries.end());
    return true;
}

std::vector<const PDFBidLogEntry*> PDFBidLog::getSortedEntries() const
{
    std::vector<const PDFBidLogEntry*> result;
    result.reserve(entries.size());
    for (const PDFBidLogEntry& entry : entries)
    {
        result.push_back(&entry);
    }

    std::stable_sort(result.begin(), result.end(), [](const PDFBidLogEntry* left, const PDFBidLogEntry* right)
    {
        if (left->isOpen() != right->isOpen())
        {
            return left->isOpen();
        }

        if (left->isOpen())
        {
            // The earliest due date first, bids without a date last
            if (left->dueDate.isValid() != right->dueDate.isValid())
            {
                return left->dueDate.isValid();
            }
            if (left->dueDate != right->dueDate)
            {
                return left->dueDate < right->dueDate;
            }
            return QString::localeAwareCompare(left->project, right->project) < 0;
        }

        // The newest decision first
        const QDate leftDate = PDFBidLogHelper::getDecisionDate(*left);
        const QDate rightDate = PDFBidLogHelper::getDecisionDate(*right);
        if (leftDate != rightDate)
        {
            if (leftDate.isValid() != rightDate.isValid())
            {
                return leftDate.isValid();
            }
            return leftDate > rightDate;
        }
        return QString::localeAwareCompare(left->project, right->project) < 0;
    });

    return result;
}

std::vector<const PDFBidLogEntry*> PDFBidLog::getDueSoon(const QDate& today, int days) const
{
    std::vector<const PDFBidLogEntry*> result;
    for (const PDFBidLogEntry* entry : getSortedEntries())
    {
        int daysToDue = 0;
        if (entry->status == PDFBidStatus::Estimating && entry->getDaysToDue(today, daysToDue) && daysToDue <= days)
        {
            result.push_back(entry);
        }
    }
    return result;
}

int PDFBidLog::getYear(const PDFBidLogEntry& entry)
{
    for (const QDate& date : { entry.dueDate, entry.decidedDate, entry.sentDate, entry.updatedDate })
    {
        if (date.isValid())
        {
            return date.year();
        }
    }
    return 0;
}

PDFBidLogSummary PDFBidLog::getSummary(int year) const
{
    PDFBidLogSummary summary;
    for (const PDFBidLogEntry& entry : entries)
    {
        if (year != 0 && getYear(entry) != year)
        {
            continue;
        }

        switch (entry.status)
        {
            case PDFBidStatus::Estimating:
                ++summary.estimatingCount;
                summary.estimatingAmount += entry.amount;
                break;

            case PDFBidStatus::Sent:
                ++summary.sentCount;
                summary.sentAmount += entry.amount;
                break;

            case PDFBidStatus::Won:
                ++summary.wonCount;
                summary.wonAmount += entry.amount;
                break;

            case PDFBidStatus::Lost:
                ++summary.lostCount;
                summary.lostAmount += entry.amount;
                break;

            default:
                ++summary.noBidCount;
                break;
        }
    }
    return summary;
}

std::vector<int> PDFBidLog::getYears() const
{
    std::set<int, std::greater<int>> years;
    for (const PDFBidLogEntry& entry : entries)
    {
        if (const int year = getYear(entry))
        {
            years.insert(year);
        }
    }
    return std::vector<int>(years.cbegin(), years.cend());
}

QString PDFBidLog::getDueText(const PDFBidLogEntry& entry, const QDate& today)
{
    int days = 0;
    if (!entry.isOpen() || !entry.getDaysToDue(today, days))
    {
        return QString();
    }

    // A quote with the customer is not late, its date only tells when it was due
    if (entry.status == PDFBidStatus::Sent)
    {
        return QString();
    }

    if (days == 0)
    {
        return PDFTranslationContext::tr("due today");
    }
    if (days == 1)
    {
        return PDFTranslationContext::tr("due tomorrow");
    }
    if (days > 1)
    {
        return PDFTranslationContext::tr("due in %1 days").arg(days);
    }
    if (days == -1)
    {
        return PDFTranslationContext::tr("1 day overdue");
    }
    return PDFTranslationContext::tr("%1 days overdue").arg(-days);
}

QString PDFBidLog::getSummaryText(const PDFBidLogSummary& summary)
{
    QStringList parts;
    const int openCount = summary.estimatingCount + summary.sentCount;
    if (openCount > 0)
    {
        parts << PDFTranslationContext::tr("Open: %1 (%2), of that sent: %3 (%4).")
                 .arg(openCount)
                 .arg(PDFEstimator::formatCurrency(summary.estimatingAmount + summary.sentAmount))
                 .arg(summary.sentCount)
                 .arg(PDFEstimator::formatCurrency(summary.sentAmount));
    }
    else
    {
        parts << PDFTranslationContext::tr("No open bids.");
    }

    const int decidedCount = summary.wonCount + summary.lostCount;
    if (decidedCount > 0)
    {
        parts << PDFTranslationContext::tr("Won %1 of %2 decided bids (%3 %), %4 of %5 (%6 % of the amount).")
                 .arg(summary.wonCount)
                 .arg(decidedCount)
                 .arg(QString::number(summary.getWinRate(), 'f', 0))
                 .arg(PDFEstimator::formatCurrency(summary.wonAmount))
                 .arg(PDFEstimator::formatCurrency(summary.wonAmount + summary.lostAmount))
                 .arg(QString::number(summary.getWinRateByAmount(), 'f', 0));
    }
    if (summary.noBidCount > 0)
    {
        parts << PDFTranslationContext::tr("Not bid: %1.").arg(summary.noBidCount);
    }

    return parts.join(QLatin1Char(' '));
}

std::vector<QStringList> PDFBidLog::createTable() const
{
    std::vector<QStringList> table;
    table.push_back({ PDFTranslationContext::tr("Project"),
                      PDFTranslationContext::tr("Client"),
                      PDFTranslationContext::tr("Due"),
                      PDFTranslationContext::tr("Amount"),
                      PDFTranslationContext::tr("Status"),
                      PDFTranslationContext::tr("Sent"),
                      PDFTranslationContext::tr("Decided"),
                      PDFTranslationContext::tr("Notes"),
                      PDFTranslationContext::tr("Job File") });

    auto formatDate = [](const QDate& date) { return date.isValid() ? date.toString(Qt::ISODate) : QString(); };
    for (const PDFBidLogEntry* entry : getSortedEntries())
    {
        table.push_back({ entry->project,
                          entry->client,
                          formatDate(entry->dueDate),
                          QString::number(entry->amount, 'f', 2),
                          getStatusName(entry->status),
                          formatDate(entry->sentDate),
                          formatDate(entry->decidedDate),
                          QString(entry->notes).replace(QLatin1Char('\n'), QLatin1Char(' ')),
                          QDir::toNativeSeparators(entry->jobFile) });
    }

    return table;
}

QString PDFBidLog::getStatusName(PDFBidStatus status)
{
    switch (status)
    {
        case PDFBidStatus::Estimating:
            return PDFTranslationContext::tr("Estimating");
        case PDFBidStatus::Sent:
            return PDFTranslationContext::tr("Sent");
        case PDFBidStatus::Won:
            return PDFTranslationContext::tr("Won");
        case PDFBidStatus::Lost:
            return PDFTranslationContext::tr("Lost");
        case PDFBidStatus::NoBid:
            return PDFTranslationContext::tr("No Bid");
        default:
            break;
    }
    return QString();
}

QString PDFBidLog::getStatusKey(PDFBidStatus status)
{
    switch (status)
    {
        case PDFBidStatus::Sent:
            return QStringLiteral("sent");
        case PDFBidStatus::Won:
            return QStringLiteral("won");
        case PDFBidStatus::Lost:
            return QStringLiteral("lost");
        case PDFBidStatus::NoBid:
            return QStringLiteral("noBid");
        default:
            break;
    }
    return QStringLiteral("estimating");
}

PDFBidStatus PDFBidLog::getStatusFromKey(const QString& key)
{
    for (PDFBidStatus status : { PDFBidStatus::Sent, PDFBidStatus::Won, PDFBidStatus::Lost, PDFBidStatus::NoBid })
    {
        if (key.compare(getStatusKey(status), Qt::CaseInsensitive) == 0)
        {
            return status;
        }
    }
    return PDFBidStatus::Estimating;
}

QByteArray PDFBidLog::toJson() const
{
    QJsonArray array;
    for (const PDFBidLogEntry& entry : entries)
    {
        array.append(entry.toJson());
    }

    QJsonObject object;
    object["version"] = 1;
    object["bids"] = array;
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

PDFBidLog PDFBidLog::fromJson(const QByteArray& data, bool* ok)
{
    PDFBidLog log;
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (ok)
    {
        *ok = document.isObject();
    }

    std::set<QString> ids;
    for (const QJsonValue& value : document.object()["bids"].toArray())
    {
        PDFBidLogEntry entry = PDFBidLogEntry::fromJson(value.toObject());

        // Entries without an id (or with an id used twice) get a new one, entries without any text are dropped
        if (entry.project.trimmed().isEmpty() && entry.client.trimmed().isEmpty() && entry.jobFile.trimmed().isEmpty())
        {
            continue;
        }
        if (entry.id.isEmpty() || ids.count(entry.id))
        {
            entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        ids.insert(entry.id);
        log.entries.push_back(std::move(entry));
    }

    return log;
}

QDate PDFBidLog::parseDate(const QString& text, const QDate& today, bool isPast)
{
    QString value = text.simplified();
    if (value.isEmpty())
    {
        return QDate();
    }

    const QLocale locale;
    auto parseFullDate = [&locale](const QString& dateText)
    {
        QDate date = PDFPriceListImport::parseDate(dateText);
        if (date.isValid())
        {
            return date;
        }

        for (QLocale::FormatType format : { QLocale::ShortFormat, QLocale::LongFormat })
        {
            date = locale.toDate(dateText, format);
            if (date.isValid())
            {
                if (date.year() < 100)
                {
                    date = date.addYears(2000);
                }
                else if (date.year() < 1970)
                {
                    date = date.addYears(100);
                }
                return date;
            }
        }
        return QDate();
    };

    QDate date = parseFullDate(value);
    if (date.isValid())
    {
        return date;
    }

    // The bid date is typed as it is in the invitation: "Friday, Jan. 15th, 2027 at 2:00 PM EST".
    // The time, the day of the week and the words around are left out.
    static const QRegularExpression timeExpression(QStringLiteral("\\b\\d{1,2}(:\\d{2}){0,2}\\s*[ap]\\.?m\\b\\.?|\\b\\d{1,2}:\\d{2}(:\\d{2})?\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression wordExpression(QStringLiteral("\\b(mon|tues?|wed(nes)?|thu(rs)?|fri|sat(ur)?|sun)(day)?\\b\\.?|\\b(at|by|due|on|before|noon|midnight|local|time|[ecmp][sd]?t)\\b|@"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ordinalExpression(QStringLiteral("(\\d)(st|nd|rd|th)\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression monthPointExpression(QStringLiteral("([a-z])\\."), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression edgeExpression(QStringLiteral("^[\\s,;()-]+|[\\s,;()-]+$"));
    static const QRegularExpression septemberExpression(QStringLiteral("\\bsept\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression missingCommaExpression(QStringLiteral("^([a-z]+ \\d{1,2}) (\\d{4})$"), QRegularExpression::CaseInsensitiveOption);
    value.replace(timeExpression, QStringLiteral(" "));
    value.replace(wordExpression, QStringLiteral(" "));
    value.replace(ordinalExpression, QStringLiteral("\\1"));
    value.replace(monthPointExpression, QStringLiteral("\\1"));
    value.replace(septemberExpression, QStringLiteral("Sep"));
    value = value.simplified();
    value.remove(edgeExpression);
    value.replace(QStringLiteral(" ,"), QStringLiteral(","));
    value.replace(missingCommaExpression, QStringLiteral("\\1, \\2"));

    date = parseFullDate(value);
    if (date.isValid() || !today.isValid())
    {
        return date;
    }

    // Month and day only. The year 2024 is a leap year, so February 29 is read too.
    const QLocale englishLocale(QLocale::English, QLocale::UnitedStates);
    for (const char* format : { "M/d", "M-d", "MMM d", "MMMM d", "d MMM", "d MMMM" })
    {
        date = englishLocale.toDate(value + QStringLiteral(" 2024"), QLatin1String(format) + QStringLiteral(" yyyy"));
        if (!date.isValid())
        {
            continue;
        }

        // A bid is due soon or was due a short time ago, a sent or decided bid is in the past
        const QDate firstDate = isPast ? today.addDays(31).addYears(-1) : today.addDays(-90);
        for (int year = firstDate.year(); year <= firstDate.year() + 1; ++year)
        {
            const QDate result(year, date.month(), date.day());
            if (result.isValid() && result >= firstDate)
            {
                return result;
            }
        }
    }

    return QDate();
}

PDFBidLog PDFBidLog::merge(const PDFBidLog& base, const PDFBidLog& own, const PDFBidLog& other)
{
    PDFBidLog result;
    for (const PDFBidLogEntry& otherEntry : other.entries)
    {
        const PDFBidLogEntry* baseEntry = base.findEntry(otherEntry.id);
        const PDFBidLogEntry* ownEntry = own.findEntry(otherEntry.id);
        if (baseEntry && !ownEntry)
        {
            // Removed here
            continue;
        }
        if (!baseEntry || !ownEntry || *ownEntry == *baseEntry)
        {
            result.entries.push_back(ownEntry && !baseEntry ? *ownEntry : otherEntry);
            continue;
        }

        // Values changed here win, the others are taken as they are in the file now
        PDFBidLogEntry entry = otherEntry;
        auto mergeValue = [&](auto member)
        {
            if (!(ownEntry->*member == baseEntry->*member))
            {
                entry.*member = ownEntry->*member;
            }
        };
        mergeValue(&PDFBidLogEntry::jobFile);
        mergeValue(&PDFBidLogEntry::project);
        mergeValue(&PDFBidLogEntry::client);
        mergeValue(&PDFBidLogEntry::dueDate);
        mergeValue(&PDFBidLogEntry::amount);
        mergeValue(&PDFBidLogEntry::status);
        mergeValue(&PDFBidLogEntry::sentDate);
        mergeValue(&PDFBidLogEntry::decidedDate);
        mergeValue(&PDFBidLogEntry::updatedDate);
        mergeValue(&PDFBidLogEntry::notes);
        result.entries.push_back(std::move(entry));
    }

    for (const PDFBidLogEntry& ownEntry : own.entries)
    {
        // Added here, or changed here and removed by the other program
        const PDFBidLogEntry* baseEntry = base.findEntry(ownEntry.id);
        if (!other.findEntry(ownEntry.id) && (!baseEntry || !(*baseEntry == ownEntry)))
        {
            result.entries.push_back(ownEntry);
        }
    }

    return result;
}

QString PDFBidLog::getDefaultFileName()
{
    const QString fileName = qEnvironmentVariable("PDF4QT_BID_LOG");
    if (!fileName.isEmpty())
    {
        return fileName;
    }
    return QDir(PDFSysUtils::getSharedApplicationDataDirectory()).filePath(QStringLiteral("bid-log.json"));
}

PDFBidLog PDFBidLog::load(const QString& fileName, bool* ok)
{
    if (ok)
    {
        *ok = true;
    }

    QFile file(fileName.isEmpty() ? getDefaultFileName() : fileName);
    if (!file.exists())
    {
        return PDFBidLog();
    }

    if (!file.open(QFile::ReadOnly))
    {
        if (ok)
        {
            *ok = false;
        }
        return PDFBidLog();
    }

    const QByteArray data = file.readAll();
    if (data.trimmed().isEmpty())
    {
        return PDFBidLog();
    }
    return fromJson(data, ok);
}

bool PDFBidLog::save(const PDFBidLog& log, const QString& fileName)
{
    const QString effectiveFileName = fileName.isEmpty() ? getDefaultFileName() : fileName;
    QDir().mkpath(QFileInfo(effectiveFileName).absolutePath());

    // A damaged log is kept under another name, the bids could be recovered from it
    if (!PDFJsonHelper::keepDamagedFile(effectiveFileName))
    {
        return false;
    }

    QSaveFile file(effectiveFileName);
    return file.open(QFile::WriteOnly) && file.write(log.toJson()) >= 0 && file.commit();
}

}   // namespace pdf
