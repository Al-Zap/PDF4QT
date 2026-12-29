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

#ifndef PDFBIDLOG_H
#define PDFBIDLOG_H

#include "pdfglobal.h"

#include <QDate>
#include <QJsonObject>
#include <QStringList>

#include <vector>

namespace pdf
{

/// Where a bid stands
enum class PDFBidStatus
{
    Estimating,     ///< The bid is being prepared
    Sent,           ///< The quote is with the customer
    Won,
    Lost,
    NoBid,          ///< The job was not bid
    LastStatus
};

/// Bid of the bid log - a job of the estimator, or a bid typed by the user
struct PDF4QTLIBCORESHARED_EXPORT PDFBidLogEntry
{
    QString id;
    QString jobFile;            ///< Job (set file or PDF file) of the estimator (empty for a bid typed by the user)
    QString project;
    QString client;
    QDate dueDate;              ///< Date the bid is due (invalid, if not known)
    PDFReal amount = 0.0;       ///< Amount of the bid
    PDFBidStatus status = PDFBidStatus::Estimating;
    QDate sentDate;             ///< Date the quote was sent (invalid, if not sent)
    QDate decidedDate;          ///< Date the bid was won, lost or dropped
    QDate updatedDate;          ///< Date the job was saved the last time
    QString notes;

    /// Returns true, if the bid is still open (being prepared or with the customer)
    bool isOpen() const { return status == PDFBidStatus::Estimating || status == PDFBidStatus::Sent; }

    /// Returns the number of days to the due date (negative, when the date has passed).
    /// \param today Today
    /// \param[out] days Days to the due date
    /// \returns False, if the bid has no due date
    bool getDaysToDue(const QDate& today, int& days) const;

    bool operator==(const PDFBidLogEntry&) const = default;

    QJsonObject toJson() const;
    static PDFBidLogEntry fromJson(const QJsonObject& object);
};

/// Numbers of the bid log: what is open and how the decided bids ended
struct PDF4QTLIBCORESHARED_EXPORT PDFBidLogSummary
{
    int estimatingCount = 0;
    int sentCount = 0;
    int wonCount = 0;
    int lostCount = 0;
    int noBidCount = 0;
    PDFReal estimatingAmount = 0.0;
    PDFReal sentAmount = 0.0;
    PDFReal wonAmount = 0.0;
    PDFReal lostAmount = 0.0;

    /// Returns the won part of the bids, which were won or lost, in percent (0 without such bids)
    PDFReal getWinRate() const { return (wonCount + lostCount) > 0 ? 100.0 * wonCount / (wonCount + lostCount) : 0.0; }

    /// Returns the won part of the amounts of the bids, which were won or lost, in percent
    PDFReal getWinRateByAmount() const { return (wonAmount + lostAmount) > 0.0 ? 100.0 * wonAmount / (wonAmount + lostAmount) : 0.0; }

    bool operator==(const PDFBidLogSummary&) const = default;
};

/// Bid log of the user: the jobs of the estimator with their due dates, amounts and
/// outcomes (file bid-log.json in the data directory of the programs, never in the
/// plans). A job is recorded, when it is saved in the estimator; its status is set by
/// the user in the bid log.
struct PDF4QTLIBCORESHARED_EXPORT PDFBidLog
{
    std::vector<PDFBidLogEntry> entries;

    /// Days before the due date, from which an open bid is due soon
    static constexpr int DUE_SOON_DAYS = 7;

    bool operator==(const PDFBidLog&) const = default;

    /// Returns the entry with the id, or nullptr
    PDFBidLogEntry* findEntry(const QString& id);
    const PDFBidLogEntry* findEntry(const QString& id) const;

    /// Returns the entry of the job file (the same file by its cleaned absolute path,
    /// letter case ignored), or nullptr
    PDFBidLogEntry* findJob(const QString& jobFile);
    const PDFBidLogEntry* findJob(const QString& jobFile) const;

    /// Records the job of the estimator: the entry of the job file gets the project, the
    /// client, the due date and the amount of the bid, a job not in the log is added as
    /// a bid being prepared. A bid, which is won, lost or dropped, keeps its amount and
    /// its dates (the estimate is often changed after the bid). An empty project or
    /// client and an invalid due date do not erase the values of the log.
    /// \param jobFile Job file
    /// \param project Project name
    /// \param client Client
    /// \param dueDate Date the bid is due (invalid, if not known)
    /// \param amount Amount of the bid (NaN, if it is not known - the amount of the log is kept)
    /// \param today Today
    /// \returns True, if the log has been changed
    bool recordJob(const QString& jobFile, const QString& project, const QString& client, const QDate& dueDate, PDFReal amount, const QDate& today);

    /// Sets the status of the bid. Sent sets the date the quote was sent (if it has none),
    /// won, lost and no bid set the date of the decision; a bid opened again loses the
    /// date of the decision.
    /// \returns True, if the log has been changed
    bool setStatus(const QString& id, PDFBidStatus status, const QDate& today);

    /// Adds a bid typed by the user and returns its id
    QString addEntry(PDFBidLogEntry entry);

    /// Removes the bid. Returns true, if it was in the log.
    bool removeEntry(const QString& id);

    /// Returns the bids in the order of the log: open bids first by their due date (bids
    /// without a date last), then the decided bids, the newest decision first
    std::vector<const PDFBidLogEntry*> getSortedEntries() const;

    /// Returns the bids being prepared, which are due within the number of days or whose
    /// due date has passed, the earliest first
    std::vector<const PDFBidLogEntry*> getDueSoon(const QDate& today, int days = DUE_SOON_DAYS) const;

    /// Returns the numbers of the log
    /// \param year Only the bids of the year (by the due date, otherwise by the date of the
    ///        decision, the sent date or the date of the last save); 0 = all bids
    PDFBidLogSummary getSummary(int year = 0) const;

    /// Returns the years of the bids, the newest first (see \ref getSummary)
    std::vector<int> getYears() const;

    /// Returns the year of the bid (0, if the bid has no date)
    static int getYear(const PDFBidLogEntry& entry);

    /// Returns the text about the due date of an open bid ("due today", "due in 3 days",
    /// "3 days overdue"); empty for a decided bid and for a bid without a due date
    static QString getDueText(const PDFBidLogEntry& entry, const QDate& today);

    /// Returns the text of the summary ("Open: 3 bids, $120,000.00. Won 4 of 10 decided bids (40 %), $310,000.00.")
    static QString getSummaryText(const PDFBidLogSummary& summary);

    /// Creates the table of the log with a header (bids in the order of \ref getSortedEntries)
    std::vector<QStringList> createTable() const;

    /// Returns the translated name of the status
    static QString getStatusName(PDFBidStatus status);

    /// Returns the key of the status stored in the file, and the status of a key
    static QString getStatusKey(PDFBidStatus status);
    static PDFBidStatus getStatusFromKey(const QString& key);

    /// Reads a date typed by the user: 1/5/2027, 2027-01-05, Jan 5, 2027, also with the day of the
    /// week and the time as in an invitation to bid ("Friday, January 15th, 2027 at 2:00 PM").
    /// A date without the year is the next one, or a date at most 90 days ago (\p isPast: the
    /// last one, or a date at most a month ahead).
    /// \param text Text
    /// \param today Today
    /// \param isPast The date is of something, what has happened (the quote was sent, the bid was decided)
    /// \returns Invalid date, if the text is not a date
    static QDate parseDate(const QString& text, const QDate& today, bool isPast = false);

    /// Merges the changes of two programs: the entries and the values changed in \p own are
    /// written into \p other, so the jobs recorded meanwhile by another window are not lost.
    /// \param base Log, which \p own was made from
    /// \param own Changed log
    /// \param other Log as it is in the file now
    static PDFBidLog merge(const PDFBidLog& base, const PDFBidLog& own, const PDFBidLog& other);

    QByteArray toJson() const;
    static PDFBidLog fromJson(const QByteArray& data, bool* ok = nullptr);

    /// File of the bid log (the environment variable PDF4QT_BID_LOG overrides it)
    static QString getDefaultFileName();

    /// Loads the log (empty file name = the default file). A missing file is an empty log.
    /// \param fileName File name
    /// \param ok False, if the file exists, but it can't be read (the log must not be saved over it)
    static PDFBidLog load(const QString& fileName = QString(), bool* ok = nullptr);

    /// Saves the log (empty file name = the default file). A file, which exists and
    /// can't be read, is kept under another name (.damaged).
    static bool save(const PDFBidLog& log, const QString& fileName = QString());
};

}   // namespace pdf

#endif // PDFBIDLOG_H
