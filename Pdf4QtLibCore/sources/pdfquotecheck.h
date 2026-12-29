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

#ifndef PDFQUOTECHECK_H
#define PDFQUOTECHECK_H

#include "pdfglobal.h"
#include "pdfestimateworksheet.h"
#include "pdfpolecounts.h"

#include <QDate>
#include <QStringList>

#include <optional>
#include <vector>

namespace pdf
{

/// Quote sent to a customer, kept on the computer of the user (never in the
/// plans), so the price of a new quote can be compared with the past ones
struct PDF4QTLIBCORESHARED_EXPORT PDFQuoteHistoryEntry
{
    QString project;
    QDate date;
    PDFReal total = 0.0;        ///< Base bid
    PDFReal bases = 0.0;        ///< Pole bases of the takeoff

    bool operator==(const PDFQuoteHistoryEntry&) const = default;

    /// Returns the price per base (0, if the quote has no bases)
    PDFReal getPricePerBase() const { return bases > 0.0 ? total / bases : 0.0; }
};

/// Quotes sent by the user (file quote-history.json in the data directory of the programs)
struct PDF4QTLIBCORESHARED_EXPORT PDFQuoteHistory
{
    std::vector<PDFQuoteHistoryEntry> entries;

    /// Maximal number of the entries kept (the oldest ones are removed)
    static constexpr size_t MAX_ENTRIES = 500;

    /// Adds the quote; a quote of the same project and date replaces the earlier one
    void add(PDFQuoteHistoryEntry entry);

    /// Returns the median price per base of the quotes with bases (other than the
    /// project), or nothing, if there are less than \p minimumCount of them
    std::optional<PDFReal> getMedianPricePerBase(const QString& exceptProject, int minimumCount, int* count = nullptr) const;

    QByteArray toJson() const;
    static PDFQuoteHistory fromJson(const QByteArray& data);

    /// File of the history (the environment variable PDF4QT_QUOTE_HISTORY overrides it)
    static QString getDefaultFileName();

    static PDFQuoteHistory load(const QString& fileName = QString());
    static bool save(const PDFQuoteHistory& history, const QString& fileName = QString());
};

/// Problem found by the check of a quote before it is sent
struct PDF4QTLIBCORESHARED_EXPORT PDFQuoteCheckIssue
{
    enum class Severity
    {
        Error,      ///< The quote is wrong (placeholder prices, unpriced work)
        Warning     ///< The quote may be wrong - look at it
    };

    Severity severity = Severity::Warning;
    QString message;
};

using PDFQuoteCheckIssues = std::vector<PDFQuoteCheckIssue>;

/// What the check of a quote knows besides the worksheet
struct PDF4QTLIBCORESHARED_EXPORT PDFQuoteCheckInputs
{
    std::optional<PDFPoleCounts> poleCounts;    ///< Poles, bases and heads of the takeoff
    int missingSheets = 0;      ///< Sheets referenced on the drawings, which are not in the set (plan review clouds)
    int reviewProblems = 0;     ///< Other problems of the plan review marked on the sheets
    int unscaledMeasurements = 0; ///< Lengths and areas measured on the paper, because the sheet has no scale
    QStringList circuitWarnings; ///< Warnings of the wire sizes of the circuits (see PDFVoltageDrop)
    QStringList unconfirmedPrices; ///< Takeoff labels priced as on an earlier job, not confirmed for this one (see PDFPlanSetJob::getUnconfirmedPrices)
    PDFQuoteHistory history;    ///< Past quotes
    PDFReal pricePerBaseTolerance = 30.0; ///< Allowed difference of the price per base from the median of the past quotes (percent)
    int minimumHistoryCount = 3; ///< Past quotes with bases needed for the comparison
};

/// Check of a quote before it is sent: plan files, which can't be read, placeholder,
/// missing and $0 prices, prices remembered from an earlier job and not confirmed, labor without a rate, formulas failing for some markups,
/// changes of the job, whose lines are no longer in the takeoff, missing
/// sheets and other problems of the plan review, addenda not reviewed, open
/// questions, measurements of sheets without a scale, drawings and revision of a
/// lump sum quote, quantities over their
/// not-to-exceed quantities, warnings of the pole counts and the price per base
/// compared with the past quotes.
class PDF4QTLIBCORESHARED_EXPORT PDFQuoteCheck
{
public:
    PDFQuoteCheck() = delete;

    static PDFQuoteCheckIssues check(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFQuoteCheckInputs& inputs);

    /// Counts the clouds of the plan review in the markups: sheets not in the set and other problems
    static void countPlanReviewClouds(const PDFMarkupsListItems& markups, int* missingSheets, int* otherProblems);

    /// Counts the lengths and areas measured before the scale of their sheet was set
    /// (the scale is 1 mm = 1 mm or missing), so their quantities are sizes on the paper
    static int countUnscaledMeasurements(const PDFMarkupsListItems& markups);

    /// Returns true, if an issue is an error
    static bool hasErrors(const PDFQuoteCheckIssues& issues);

    /// Text of the issues, one per line ("Error: ..." / "Warning: ...")
    static QString getText(const PDFQuoteCheckIssues& issues);

    /// Entry of the history of the quote (project, date, base bid, bases)
    static PDFQuoteHistoryEntry createHistoryEntry(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const std::optional<PDFPoleCounts>& poleCounts, const QDate& date);
};

}   // namespace pdf

#endif // PDFQUOTECHECK_H
