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


#ifndef FIXTURESCHEDULECHECK_H
#define FIXTURESCHEDULECHECK_H

#include "fixtureschedule.h"
#include "fixturetag.h"

#include <QColor>

#include <map>

namespace pdfplugin
{

/// Row of the fixture schedule, which is compared with the plan
struct FixtureScheduleEntry
{
    QString type;
    QString description;

    /// Quantity given by the schedule, or -1, if the schedule gives none
    int quantity = -1;
};

using FixtureScheduleEntries = std::vector<FixtureScheduleEntry>;

/// Result of the check of a single fixture type
enum class FixtureScheduleCheckStatus
{
    Ok,                 ///< Scheduled and placed (and the quantities agree, if the schedule has them)
    QuantityMismatch,   ///< Counted quantity differs from the quantity of the schedule
    NotPlaced,          ///< Scheduled, but neither counted nor tagged on any sheet
    NotCounted,         ///< Scheduled and tagged on the sheets, but not counted (other types are counted)
    TagQuantityMismatch,///< Nothing is counted and the tags on the sheets differ from the quantity of the schedule
    NotInSchedule,      ///< Counted, but the schedule has no such type
    TagNotInSchedule    ///< Tag on the sheets looking like a fixture type, which the schedule does not have
};

/// Single fixture type of the check (a row of the result)
struct FixtureScheduleCheckRow
{
    QString type;
    QString description;
    FixtureScheduleCheckStatus status = FixtureScheduleCheckStatus::Ok;
    bool inSchedule = false;
    int scheduleQuantity = -1;

    /// Heads of a pole of the type by the description of the schedule (twin-arm = 2), 0 if not given
    int headsPerPole = 0;

    /// Explanation of a difference of the quantity (twin-arm poles counted as one head)
    QString note;

    /// Fixtures counted by the markers of the count
    int countedTotal = 0;
    std::map<pdf::PDFInteger, int> countedPerPage;

    /// Tags of the type found in the text of the sheets
    int tagTotal = 0;
    std::map<pdf::PDFInteger, int> tagsPerPage;

    /// Returns true, if the row is a problem to be reviewed
    bool isIssue() const { return status != FixtureScheduleCheckStatus::Ok; }

    /// Returns the first page, where the type is counted or tagged, or -1
    pdf::PDFInteger getFirstPage() const;
};

using FixtureScheduleCheckRows = std::vector<FixtureScheduleCheckRow>;

/// Result of the check of the plan against the fixture schedule
struct FixtureScheduleCheckResult
{
    FixtureScheduleCheckRows rows;

    /// True, if the document has any count markers
    bool hasCount = false;

    /// Returns the count of the rows with the given status
    int getCount(FixtureScheduleCheckStatus status) const;

    /// Returns the count of the rows, which are problems
    int getIssueCount() const;
};

/// Checks the plan against its fixture schedule (luminaire schedule): fixture
/// types counted or tagged on the sheets, which are not in the schedule,
/// scheduled types, which were never placed, and counted quantities, which
/// differ from the quantity column of the schedule. Fixture types are compared
/// ignoring the letter case, spaces, dashes and dots (SA-1 is SA1).
class FixtureScheduleCheck
{
public:
    FixtureScheduleCheck() = delete;

    /// Returns the column of the quantities (header QTY, QUANTITY, COUNT, NO...),
    /// or -1, if the schedule has no such column
    /// \param table Table of the schedule
    /// \param headerRow Header row, or -1
    /// \param typeColumn Column of the types
    static int findQuantityColumn(const FixtureScheduleTable& table, int headerRow, int typeColumn);

    /// Reads the entries of the schedule (rows below the header row). Rows
    /// without a type and repeated types are skipped.
    /// \param table Table of the schedule (wrapped rows already joined)
    /// \param headerRow Header row, or -1
    /// \param typeColumn Column of the types
    /// \param descriptionColumn Column of the descriptions, or -1
    /// \param quantityColumn Column of the quantities, or -1
    static FixtureScheduleEntries readEntries(const FixtureScheduleTable& table,
                                              int headerRow,
                                              int typeColumn,
                                              int descriptionColumn,
                                              int quantityColumn);

    /// Returns the quantity written in the cell (the first number, "12 EA" is 12),
    /// or -1, if the cell has no number
    static int parseQuantity(const QString& text);

    /// Returns the key, under which the fixture types are compared: capitals
    /// without spaces, dashes and dots
    static QString getTypeKey(const QString& type);

    /// Returns true, if the tag has the form of a scheduled type: the same
    /// leading letters and the same pattern of letters, digits and separators
    /// (B4 is like B1, SA-3 is like SA-1, E-101 is not like E1). Types without
    /// digits have no similar tags.
    /// \param tag Tag found in the text of a sheet
    /// \param entries Entries of the schedule
    static bool isLikeScheduledType(const QString& tag, const FixtureScheduleEntries& entries);

    /// Returns the tags outside of the area (the schedule itself is not the plan)
    static FixtureTag::Tags removeTagsInArea(const FixtureTag::Tags& tags, const QPolygonF& area);

    /// Compares the schedule with the count and with the tags of the sheets.
    /// Rows are the scheduled types in the order of the schedule, then the
    /// counted types not in the schedule, then the tags not in the schedule.
    /// \param entries Entries of the schedule
    /// \param data Count of the document
    /// \param pageTags Tags of the sheets (the schedule area already removed)
    static FixtureScheduleCheckResult check(const FixtureScheduleEntries& entries,
                                            const FixtureCountData& data,
                                            const std::map<pdf::PDFInteger, FixtureTag::Tags>& pageTags);

    /// Returns the localized text of the status
    static QString getStatusText(FixtureScheduleCheckStatus status);

    /// Returns the color of the status (green ok, red problems, orange warnings)
    static QColor getStatusColor(FixtureScheduleCheckStatus status);

    /// Returns the summary of the result in one sentence
    static QString getSummary(const FixtureScheduleCheckResult& result);

    /// Returns the text of the counts per sheet, for example "E-101: 12, E-102: 3"
    static QString getSheetsText(const std::map<pdf::PDFInteger, int>& perPage, const QStringList& sheetNames);

    /// Creates the table of the result (the first row is the header): type,
    /// description, schedule quantity, counted, tags on the sheets, status,
    /// counted per sheet, tagged per sheet
    static std::vector<QStringList> createTable(const FixtureScheduleCheckResult& result, const QStringList& sheetNames);
};

}   // namespace pdfplugin

#endif // FIXTURESCHEDULECHECK_H
