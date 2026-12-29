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


#include "fixtureschedulecheck.h"
#include "pdfpolecounts.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <set>

namespace pdfplugin
{

class FixtureScheduleCheckHelper
{
public:
    FixtureScheduleCheckHelper() = delete;

    static QString tr(const char* text) { return QCoreApplication::translate("pdfplugin::FixtureScheduleCheck", text); }
    static QString tr(const char* text, int n) { return QCoreApplication::translate("pdfplugin::FixtureScheduleCheck", text, nullptr, n); }

    /// Returns true, if the header cell names the quantity column
    static bool isQuantityHeader(const QString& text);

    /// Returns the pattern of the text: letters become A, digits become 9,
    /// separators are kept (SA-12 is AA-99)
    static QString getPattern(const QString& text);

    /// Returns the leading letters of the text (capitals)
    static QString getLeadingLetters(const QString& text);

    /// Returns the total of the values
    static int getTotal(const std::map<pdf::PDFInteger, int>& perPage);
};

bool FixtureScheduleCheckHelper::isQuantityHeader(const QString& text)
{
    QString key = text.simplified().toUpper();
    key.remove(QChar('.'));
    key.remove(QChar(':'));
    static const QStringList headers = { "QTY", "QTYS", "QUANTITY", "QUANTITIES", "QUAN", "COUNT", "NO", "NUMBER", "#", "TOTAL", "TOTAL QTY", "QTY TOTAL", "EA", "NO OF FIXTURES", "FIXTURE QTY" };
    return headers.contains(key) || key.startsWith(QLatin1String("QTY ")) || key.startsWith(QLatin1String("QUANTITY "));
}

QString FixtureScheduleCheckHelper::getPattern(const QString& text)
{
    QString pattern;
    pattern.reserve(text.size());
    for (const QChar character : text)
    {
        if (character.isLetter())
        {
            pattern += QChar('A');
        }
        else if (character.isDigit())
        {
            pattern += QChar('9');
        }
        else
        {
            pattern += character;
        }
    }
    return pattern;
}

QString FixtureScheduleCheckHelper::getLeadingLetters(const QString& text)
{
    QString letters;
    for (const QChar character : text)
    {
        if (!character.isLetter())
        {
            break;
        }
        letters += character.toUpper();
    }
    return letters;
}

int FixtureScheduleCheckHelper::getTotal(const std::map<pdf::PDFInteger, int>& perPage)
{
    int total = 0;
    for (const auto& item : perPage)
    {
        total += item.second;
    }
    return total;
}

pdf::PDFInteger FixtureScheduleCheckRow::getFirstPage() const
{
    pdf::PDFInteger page = -1;
    if (!countedPerPage.empty())
    {
        page = countedPerPage.begin()->first;
    }
    if (!tagsPerPage.empty() && (page == -1 || tagsPerPage.begin()->first < page))
    {
        page = tagsPerPage.begin()->first;
    }
    return page;
}

int FixtureScheduleCheckResult::getCount(FixtureScheduleCheckStatus status) const
{
    return int(std::count_if(rows.cbegin(), rows.cend(), [status](const FixtureScheduleCheckRow& row) { return row.status == status; }));
}

int FixtureScheduleCheckResult::getIssueCount() const
{
    return int(std::count_if(rows.cbegin(), rows.cend(), [](const FixtureScheduleCheckRow& row) { return row.isIssue(); }));
}

int FixtureScheduleCheck::findQuantityColumn(const FixtureScheduleTable& table, int headerRow, int typeColumn)
{
    if (headerRow < 0 || headerRow >= int(table.size()))
    {
        return -1;
    }

    const QStringList& header = table[headerRow];
    for (int i = 0; i < header.size(); ++i)
    {
        if (i != typeColumn && FixtureScheduleCheckHelper::isQuantityHeader(header[i]))
        {
            return i;
        }
    }

    return -1;
}

FixtureScheduleEntries FixtureScheduleCheck::readEntries(const FixtureScheduleTable& table,
                                                         int headerRow,
                                                         int typeColumn,
                                                         int descriptionColumn,
                                                         int quantityColumn)
{
    FixtureScheduleEntries entries;
    std::set<QString> keys;

    // Types are read in the same way as the types of the count are created
    // from the schedule, so the check sees the same types as the count
    const FixtureTypes types = FixtureSchedule::createTypes(table, headerRow, typeColumn, descriptionColumn, FixtureTypes());
    std::map<QString, const FixtureType*> typesByName;
    for (const FixtureType& type : types)
    {
        typesByName[type.name] = &type;
    }

    for (int row = headerRow + 1; row < int(table.size()); ++row)
    {
        const QStringList& cells = table[row];
        if (typeColumn < 0 || typeColumn >= cells.size())
        {
            continue;
        }

        const QString name = cells[typeColumn].simplified();
        auto it = typesByName.find(name);
        if (it == typesByName.end())
        {
            continue;
        }

        const QString key = getTypeKey(name);
        if (key.isEmpty() || !keys.insert(key).second)
        {
            continue;
        }

        FixtureScheduleEntry entry;
        entry.type = name;
        entry.description = it->second->description;
        if (quantityColumn >= 0 && quantityColumn < cells.size())
        {
            entry.quantity = parseQuantity(cells[quantityColumn]);
        }
        entries.push_back(entry);
    }

    return entries;
}

int FixtureScheduleCheck::parseQuantity(const QString& text)
{
    // The thousands separator is a part of the number (1,250 is not 1)
    static const QRegularExpression numberExpression(QStringLiteral("\\d{1,3}(?:,\\d{3})+(?!\\d)|\\d+"));
    const QRegularExpressionMatch match = numberExpression.match(text);
    if (!match.hasMatch())
    {
        return -1;
    }

    bool ok = false;
    const int value = match.captured().remove(QChar(',')).toInt(&ok);
    return ok ? value : -1;
}

QString FixtureScheduleCheck::getTypeKey(const QString& type)
{
    QString key;
    key.reserve(type.size());
    for (const QChar character : type)
    {
        if (!character.isSpace() && character != QChar('-') && character != QChar('.'))
        {
            key += character.toUpper();
        }
    }
    return key;
}

bool FixtureScheduleCheck::isLikeScheduledType(const QString& tag, const FixtureScheduleEntries& entries)
{
    using Helper = FixtureScheduleCheckHelper;

    const QString pattern = Helper::getPattern(tag);
    if (!pattern.contains(QChar('9')))
    {
        return false;
    }

    const QString letters = Helper::getLeadingLetters(tag);
    if (letters.isEmpty())
    {
        return false;
    }

    return std::any_of(entries.cbegin(), entries.cend(), [&](const FixtureScheduleEntry& entry)
    {
        return Helper::getPattern(entry.type) == pattern && Helper::getLeadingLetters(entry.type) == letters;
    });
}

FixtureTag::Tags FixtureScheduleCheck::removeTagsInArea(const FixtureTag::Tags& tags, const QPolygonF& area)
{
    if (area.size() < 3)
    {
        return tags;
    }

    FixtureTag::Tags result;
    std::copy_if(tags.cbegin(), tags.cend(), std::back_inserter(result), [&area](const FixtureTag::Tag& tag) { return !area.containsPoint(tag.center, Qt::OddEvenFill); });
    return result;
}

FixtureScheduleCheckResult FixtureScheduleCheck::check(const FixtureScheduleEntries& entries,
                                                       const FixtureCountData& data,
                                                       const std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags)
{
    using Helper = FixtureScheduleCheckHelper;

    FixtureScheduleCheckResult result;
    result.hasCount = !data.getMarkers().empty();

    // Index of the row of each type key
    std::map<QString, size_t> rowIndices;

    for (const FixtureScheduleEntry& entry : entries)
    {
        FixtureScheduleCheckRow row;
        row.type = entry.type;
        row.description = entry.description;
        row.headsPerPole = pdf::PDFPoleCounts::getHeadsFromDescription(entry.description);
        row.inSchedule = true;
        row.scheduleQuantity = entry.quantity;
        rowIndices[getTypeKey(entry.type)] = result.rows.size();
        result.rows.push_back(std::move(row));
    }

    // Counted types, the types not in the schedule follow the scheduled ones
    for (const FixtureMarker& marker : data.getMarkers())
    {
        const QString key = getTypeKey(marker.typeName);
        auto it = rowIndices.find(key);
        if (it == rowIndices.end())
        {
            FixtureScheduleCheckRow row;
            row.type = marker.typeName;
            for (const FixtureType& type : data.getTypes())
            {
                if (type.name == marker.typeName)
                {
                    row.description = type.description;
                    break;
                }
            }
            it = rowIndices.emplace(key, result.rows.size()).first;
            result.rows.push_back(std::move(row));
        }

        result.rows[it->second].countedPerPage[marker.pageIndex] += 1;
    }

    // Tags of the sheets. Tags of known types are counted, unknown tags only
    // when they have the form of a scheduled type (B4 next to B1, B2, B3).
    // The candidate rows are sorted by the type afterwards.
    const size_t firstTagRow = result.rows.size();
    for (const auto& [pageIndex, tags] : pageTags)
    {
        for (const FixtureTag::Tag& tag : tags)
        {
            // Abbreviations (B. of F.B.E., N.T.S.) are not tags of the fixtures
            if (tag.text.endsWith(QChar('.')) || tag.text.endsWith(QChar('-')) || tag.text.endsWith(QChar('/')))
            {
                continue;
            }

            const QString key = getTypeKey(tag.text);
            auto it = rowIndices.find(key);
            if (it == rowIndices.end())
            {
                if (!isLikeScheduledType(tag.text, entries))
                {
                    continue;
                }

                FixtureScheduleCheckRow row;
                row.type = tag.text;
                it = rowIndices.emplace(key, result.rows.size()).first;
                result.rows.push_back(std::move(row));
            }

            result.rows[it->second].tagsPerPage[pageIndex] += 1;
        }
    }

    std::stable_sort(result.rows.begin() + firstTagRow, result.rows.end(), [](const FixtureScheduleCheckRow& left, const FixtureScheduleCheckRow& right)
    {
        return QString::compare(left.type, right.type, Qt::CaseInsensitive) < 0;
    });

    for (FixtureScheduleCheckRow& row : result.rows)
    {
        row.countedTotal = Helper::getTotal(row.countedPerPage);
        row.tagTotal = Helper::getTotal(row.tagsPerPage);

        if (!row.inSchedule)
        {
            row.status = row.countedTotal > 0 ? FixtureScheduleCheckStatus::NotInSchedule : FixtureScheduleCheckStatus::TagNotInSchedule;
        }
        else if (row.countedTotal == 0 && row.tagTotal == 0)
        {
            row.status = FixtureScheduleCheckStatus::NotPlaced;
        }
        else if (row.countedTotal == 0 && result.hasCount)
        {
            row.status = FixtureScheduleCheckStatus::NotCounted;
        }
        else if (row.countedTotal == 0)
        {
            // Without any count, the tags are the only information about the plan
            // (usually one tag next to each fixture)
            row.status = (row.scheduleQuantity >= 0 && row.scheduleQuantity != row.tagTotal) ? FixtureScheduleCheckStatus::TagQuantityMismatch : FixtureScheduleCheckStatus::Ok;
        }
        else if (row.scheduleQuantity >= 0 && row.scheduleQuantity != row.countedTotal)
        {
            row.status = FixtureScheduleCheckStatus::QuantityMismatch;

            // Twin-arm poles are the usual cause: one marker per pole, the schedule counts the heads
            if (row.headsPerPole > 1 && row.countedTotal * row.headsPerPole == row.scheduleQuantity)
            {
                row.note = FixtureScheduleCheckHelper::tr("The schedule describes %1 with %2 heads per pole: %3 poles are %4 heads. Count the heads, or set Heads of the pole to %2.")
                           .arg(row.type).arg(row.headsPerPole).arg(row.countedTotal).arg(row.scheduleQuantity);
            }
        }
        else if (row.headsPerPole > 1 && row.scheduleQuantity < 0)
        {
            row.status = FixtureScheduleCheckStatus::Ok;
            row.note = FixtureScheduleCheckHelper::tr("The schedule describes %1 with %2 heads per pole - %3 markers are %4 heads, if each marker is a pole.")
                       .arg(row.type).arg(row.headsPerPole).arg(row.countedTotal).arg(row.countedTotal * row.headsPerPole);
        }
        else
        {
            row.status = FixtureScheduleCheckStatus::Ok;
        }
    }

    return result;
}

QString FixtureScheduleCheck::getStatusText(FixtureScheduleCheckStatus status)
{
    using Helper = FixtureScheduleCheckHelper;

    switch (status)
    {
        case FixtureScheduleCheckStatus::Ok:
            return Helper::tr("OK");
        case FixtureScheduleCheckStatus::QuantityMismatch:
            return Helper::tr("Quantity differs");
        case FixtureScheduleCheckStatus::NotPlaced:
            return Helper::tr("Not on the plan");
        case FixtureScheduleCheckStatus::NotCounted:
            return Helper::tr("Tagged, not counted");
        case FixtureScheduleCheckStatus::TagQuantityMismatch:
            return Helper::tr("Tags differ from Qty");
        case FixtureScheduleCheckStatus::NotInSchedule:
            return Helper::tr("Not in schedule");
        case FixtureScheduleCheckStatus::TagNotInSchedule:
            return Helper::tr("Tag not in schedule");
    }

    return QString();
}

QColor FixtureScheduleCheck::getStatusColor(FixtureScheduleCheckStatus status)
{
    switch (status)
    {
        case FixtureScheduleCheckStatus::Ok:
            return QColor(0, 128, 0);
        case FixtureScheduleCheckStatus::QuantityMismatch:
        case FixtureScheduleCheckStatus::NotPlaced:
        case FixtureScheduleCheckStatus::NotInSchedule:
            return QColor(200, 0, 0);
        case FixtureScheduleCheckStatus::NotCounted:
        case FixtureScheduleCheckStatus::TagQuantityMismatch:
        case FixtureScheduleCheckStatus::TagNotInSchedule:
            return QColor(170, 110, 0);
    }

    return QColor();
}

QString FixtureScheduleCheck::getSummary(const FixtureScheduleCheckResult& result)
{
    using Helper = FixtureScheduleCheckHelper;

    const int scheduled = int(std::count_if(result.rows.cbegin(), result.rows.cend(), [](const FixtureScheduleCheckRow& row) { return row.inSchedule; }));
    if (result.getIssueCount() == 0)
    {
        return Helper::tr("All %n scheduled type(s) are on the plan, no other types were found.", scheduled);
    }

    QStringList parts;
    auto add = [&](FixtureScheduleCheckStatus status, const char* text)
    {
        const int count = result.getCount(status);
        if (count > 0)
        {
            parts << Helper::tr(text, count);
        }
    };
    add(FixtureScheduleCheckStatus::NotInSchedule, "%n counted type(s) not in the schedule");
    add(FixtureScheduleCheckStatus::TagNotInSchedule, "%n tag(s) on the sheets not in the schedule");
    add(FixtureScheduleCheckStatus::NotPlaced, "%n scheduled type(s) not on the plan");
    add(FixtureScheduleCheckStatus::NotCounted, "%n type(s) tagged but not counted");
    add(FixtureScheduleCheckStatus::QuantityMismatch, "%n quantity difference(s)");
    add(FixtureScheduleCheckStatus::TagQuantityMismatch, "%n type(s) with tags different from the quantity");
    return Helper::tr("%n issue(s): ", result.getIssueCount()) + parts.join(QStringLiteral(", ")) + QStringLiteral(".");
}

QString FixtureScheduleCheck::getSheetsText(const std::map<pdf::PDFInteger, int>& perPage, const QStringList& sheetNames)
{
    QStringList parts;
    for (const auto& [pageIndex, count] : perPage)
    {
        const QString sheetName = (pageIndex >= 0 && pageIndex < sheetNames.size()) ? sheetNames[pageIndex] : FixtureScheduleCheckHelper::tr("Page %1").arg(pageIndex + 1);
        parts << QString("%1: %2").arg(sheetName).arg(count);
    }
    return parts.join(QStringLiteral(", "));
}

std::vector<QStringList> FixtureScheduleCheck::createTable(const FixtureScheduleCheckResult& result, const QStringList& sheetNames)
{
    using Helper = FixtureScheduleCheckHelper;

    std::vector<QStringList> table;
    table.push_back({ Helper::tr("Type"), Helper::tr("Description"), Helper::tr("Schedule Qty"), Helper::tr("Counted"),
                      Helper::tr("Tags on Sheets"), Helper::tr("Status"), Helper::tr("Counted per Sheet"), Helper::tr("Tags per Sheet") });

    for (const FixtureScheduleCheckRow& row : result.rows)
    {
        QString scheduleQuantity;
        if (!row.inSchedule)
        {
            scheduleQuantity = Helper::tr("not in schedule");
        }
        else if (row.scheduleQuantity >= 0)
        {
            scheduleQuantity = QString::number(row.scheduleQuantity);
        }

        table.push_back({ row.type,
                          row.description,
                          scheduleQuantity,
                          result.hasCount ? QString::number(row.countedTotal) : QString(),
                          QString::number(row.tagTotal),
                          row.note.isEmpty() ? getStatusText(row.status) : QString("%1 - %2").arg(getStatusText(row.status), row.note),
                          getSheetsText(row.countedPerPage, sheetNames),
                          getSheetsText(row.tagsPerPage, sheetNames) });
    }

    return table;
}

}   // namespace pdfplugin
