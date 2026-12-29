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

#ifndef PDFESTIMATEWORKSHEET_H
#define PDFESTIMATEWORKSHEET_H

#include "pdfestimate.h"

#include <QJsonObject>

#include <array>
#include <map>
#include <cmath>
#include <optional>
#include <vector>

namespace pdf
{

class PDFDocument;
class PDFDocumentBuilder;

/// Line of the worksheet, which is not on the plan (permit, lift rental, mobilization, testing...)
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetExtraLine
{
    QString id;
    QString description;
    PDFCostCategory category = PDFCostCategory::Other;
    PDFReal quantity = 1.0;
    QString unit;
    PDFReal unitCost = 0.0;
    QString phase;              ///< Phase of the job (empty = no phase)
    QString space;              ///< Space (empty = no space)
    QString alternateId;        ///< Alternate, which contains the line (empty = base bid)
    QString note;
    bool placeholder = false;   ///< Unit cost is a placeholder of the price library (cleared, when the cost is typed)
    QString laborOfLineId;      ///< Line of the labor of another extra line (id of the line of the cost item, empty = own line)
    PDFReal laborPerUnit = 0.0; ///< Labor hours per unit of the line of the cost item (0 = the hours were typed, they don't follow it)

    bool operator==(const PDFWorksheetExtraLine&) const = default;

    QJsonObject toJson() const;
    static PDFWorksheetExtraLine fromJson(const QJsonObject& object);
};

/// Change of a line of the estimate of the takeoff made in this job. The line is
/// identified by its key (\ref PDFEstimateWorksheet::getLineKey), so the change
/// stays with the line when the takeoff changes.
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetOverride
{
    QString key;
    PDFReal quantity = qQNaN(); ///< Quantity of the job (NaN = quantity of the takeoff)
    PDFReal takeoffQuantity = qQNaN(); ///< Quantity of the takeoff, when the quantity of the job was typed (NaN = not known)
    PDFReal unitCost = qQNaN(); ///< Unit cost of the job (NaN = unit cost of the price library)
    bool excluded = false;      ///< Line is not in the bid
    QString phase;
    QString alternateId;
    QString note;
    bool separateLabor = false; ///< Labor line of a crew, which doesn't follow its item: excluded, phase and alternate are its own

    bool hasQuantity() const { return !std::isnan(quantity); }
    bool hasUnitCost() const { return !std::isnan(unitCost); }

    /// Returns true, if the takeoff has another quantity than at the time, when the
    /// quantity of the job was typed (the plan has been changed since then)
    bool isTakeoffChanged(PDFReal currentTakeoffQuantity) const;

    /// Returns true, if the override doesn't change anything
    bool isEmpty() const { return !hasQuantity() && !hasUnitCost() && !excluded && phase.isEmpty() && alternateId.isEmpty() && note.isEmpty() && !separateLabor; }

    bool operator==(const PDFWorksheetOverride& other) const;

    QJsonObject toJson() const;
    static PDFWorksheetOverride fromJson(const QJsonObject& object);
};

/// Alternate of the bid (LED upgrade, add-alt poles, deduct of the restoration...)
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetAlternate
{
    QString id;
    QString name;
    bool deduct = false;        ///< Deduct alternate - its lines are subtracted from the bid
    bool accepted = false;      ///< Alternate is accepted - it is in the total of the bid
    bool option = false;        ///< Option of the quote - priced separately, never in the total of the bid (accepted is ignored)

    bool operator==(const PDFWorksheetAlternate&) const = default;

    /// Returns true, if the amount of the alternate is in the total of the bid
    bool isInTotal() const { return accepted && !option; }

    QJsonObject toJson() const;
    static PDFWorksheetAlternate fromJson(const QJsonObject& object);
};

/// Header of the job, used by the bid summary and the proposal letter
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetJob
{
    QString projectName;
    QString projectAddress;
    QString client;
    QString clientAddress;
    QString attention;
    QString company;
    QString companyAddress;
    QString estimator;
    QString bidDate;
    QString scope;              ///< Scope of the work (paragraphs)
    QString inclusions;         ///< One inclusion per line
    QString exclusions;         ///< One exclusion per line
    int validityDays = 30;
    bool itemizedProposal = false; ///< Proposal shows the prices by category (tax, overhead and profit and contingency spread into them)
    bool lumpSumQuote = false;  ///< Quote of one lump sum: scope lines with quantities, no prices, exclusions at $0.00
    QString intro;              ///< First paragraph of the quote (empty = standard text)
    QString assumptions;        ///< One assumption per line
    QString terms;              ///< Terms and conditions (paragraphs)
    QString drawings;           ///< Drawings the quote is based on (sheet numbers, file names)
    QString revision;           ///< Revision or date of the drawings
    QString addenda;            ///< Addenda of the bid, one per line
    bool addendaReviewed = false; ///< The addenda are reviewed and in the quote
    QString openQuestions;      ///< Open questions of the bid, one per line (the check before sending warns of them)

    /// Returns the job with the empty texts filled by the standard wording
    PDFWorksheetJob withWording(const PDFQuoteWording& wording) const;

    bool operator==(const PDFWorksheetJob&) const = default;

    QJsonObject toJson() const;
    static PDFWorksheetJob fromJson(const QJsonObject& object);
};

/// Grouping of the rows of the worksheet
enum class PDFWorksheetGrouping
{
    Item,
    Space,
    Phase,
    Category,
    Alternate,
    LastGrouping
};

/// Row of the computed worksheet
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetRow
{
    QString key;                ///< Key of the line of the takeoff (empty for an extra line)
    QString extraLineId;        ///< Id of the extra line (empty for a line of the takeoff)
    int estimateLineIndex = -1; ///< Index of the line of the estimate (-1 for an extra line)
    int laborItemRowIndex = -1; ///< Row of the item, which the labor line of a crew belongs to (-1 for other lines)
    QString takeoffLabel;
    QString space;
    QString description;
    PDFCostCategory category = PDFCostCategory::Other;
    PDFReal quantity = 0.0;
    PDFReal takeoffQuantity = 0.0; ///< Quantity of the takeoff (before the override)
    PDFReal defaultQuantity = 0.0; ///< Quantity without the override of the line (labor of a crew follows the changed quantity of its item)
    QString unit;
    PDFReal unitCost = 0.0;
    PDFReal libraryUnitCost = 0.0; ///< Unit cost of the price library (before the override)
    PDFReal total = 0.0;
    PDFReal laborHours = 0.0;
    QString phase;
    QString alternateId;
    QString note;
    bool priced = true;         ///< False for a takeoff row without a price
    bool excluded = false;
    bool quantityOverridden = false;
    bool takeoffChanged = false; ///< The takeoff has changed since the quantity of the job was typed
    bool unitCostOverridden = false;
    bool placeholder = false;   ///< Unit cost is a placeholder price (not overridden for the job)

    bool rule = false;          ///< Line of a small job rule of the price library (key starts with \ref PDFEstimateWorksheet::RULE_KEY_PREFIX)

    bool isExtraLine() const { return !extraLineId.isEmpty(); }
    bool isInBid() const { return priced && !excluded; }
};

/// Totals of a part of the bid (base bid, an alternate)
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetTotals
{
    std::array<PDFReal, size_t(PDFCostCategory::LastCategory)> categoryCosts = { };
    std::array<PDFReal, size_t(PDFCostCategory::LastCategory)> categoryMarkups = { };
    PDFReal cost = 0.0;         ///< Sum of the costs of the categories
    PDFReal categoryMarkup = 0.0; ///< Sum of the markups of the categories
    PDFReal tax = 0.0;          ///< Sales tax on the material
    PDFReal overheadProfit = 0.0;
    PDFReal contingency = 0.0;
    PDFReal bond = 0.0;
    PDFReal total = 0.0;
    PDFReal laborHours = 0.0;
    int lineCount = 0;
};

/// Line of the scope of a lump sum quote - a takeoff label with its quantity
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetScopeLine
{
    QString label;
    PDFReal quantity = 0.0;
    QString unit;
    PDFReal notToExceed = qQNaN(); ///< Not-to-exceed quantity of the quote (NaN = none)
    PDFReal unitPrice = 0.0;    ///< Price of one unit in the base bid with its markups (price of additional footage)
    bool partlyChanged = false; ///< The quantity of some cost lines was changed for the job, so the quantity of the scope is not certain

    bool hasNotToExceed() const { return std::isfinite(notToExceed); }

    /// Returns true, if the quantity of the takeoff is larger than the not-to-exceed quantity
    bool isOverNotToExceed() const { return hasNotToExceed() && quantity > notToExceed + 1e-6; }

    /// Returns the text of the line ("(12) Pole Light", "Trench - 450 ft", "Trench - 450 ft, not to exceed 500 ft")
    QString getText() const;

    /// Returns the note of the not-to-exceed quantity with the price of the additional units (empty, if there is none)
    QString getNotToExceedNote() const;
};

/// Computed worksheet - rows and the bid summary
struct PDF4QTLIBCORESHARED_EXPORT PDFWorksheetResult
{
    struct AlternateTotal
    {
        PDFWorksheetAlternate alternate;
        PDFWorksheetTotals totals;  ///< Totals of the lines (positive also for a deduct alternate)
        PDFReal amount = 0.0;       ///< Amount of the alternate (negative for a deduct alternate)
    };

    std::vector<PDFWorksheetRow> rows;
    PDFWorksheetTotals base;    ///< Base bid
    std::vector<AlternateTotal> alternates;
    PDFReal acceptedAlternates = 0.0; ///< Sum of the amounts of the accepted alternates
    PDFReal total = 0.0;        ///< Base bid with the accepted alternates
    PDFReal materialTaxPercent = 0.0;
    PDFReal overheadProfitPercent = 0.0;
    std::array<PDFReal, size_t(PDFCostCategory::LastCategory)> categoryMarkupPercents = { };
    PDFReal contingencyPercent = 0.0;
    PDFReal bondPercent = 0.0;
    int unpricedCount = 0;      ///< Takeoff rows without a price
    QStringList placeholderItems; ///< Descriptions of the rows in the bid priced by a placeholder price (each once)

    /// Returns true, if a row of the bid (base bid or an alternate) has a placeholder price,
    /// a final quote is refused then
    bool hasPlaceholders() const { return !placeholderItems.isEmpty(); }

    /// Returns the error message of a final quote with placeholder prices (empty, if there are none)
    QString getPlaceholderError() const;

    QStringList multiplePricedRows; ///< Takeoff rows probably priced twice (see PDFEstimate::multiplePricedRows)
    QStringList unknownLaborFactors; ///< Labor factors of the takeoff, which are not in the price library (PDFEstimate::unknownLaborFactors)
    QStringList unreadFiles;    ///< Plan files of the job, whose takeoff is not in the bid (PDFEstimate::unreadFiles)

    /// Returns true, if a final quote can be written (placeholder prices and plan files,
    /// which can't be read, stop it)
    bool isFinalQuoteAllowed() const { return !hasPlaceholders() && unreadFiles.isEmpty(); }

    /// Returns why a final quote is refused (empty, if it is allowed)
    QString getFinalQuoteError() const;

    QStringList zeroPriceItems; ///< Descriptions of the rows in the bid with a quantity and the price $0 of the price library or of an extra line (each once)
    QStringList formulaErrorItems; ///< Descriptions of the rows in the bid, whose formula failed for some markups, so their quantity is too small (each once)
    PDFReal laborHoursWithoutRate = 0.0; ///< Labor hours in the bid without a crew or with a crew without a rate
    QStringList staleOverrides; ///< Keys of the overrides, whose lines are no longer in the takeoff
    QStringList changedTakeoffItems; ///< Rows in the bid with a typed quantity, whose takeoff has changed since then (with the quantities)
    std::vector<PDFWorksheetScopeLine> scopeLines; ///< Takeoff of the base bid with quantities, in the order of the takeoff
    int crewDays = 0;           ///< Crew-days of the labor of the base bid and the accepted alternates (crew-day hours of the small job rules)
    PDFReal minimumCharge = 0.0; ///< Minimum charge of the small job rules
};

/// Estimate worksheet of a job: the estimate of the takeoff changed by the user -
/// extra lines, quantities and unit costs of the job, excluded lines, phases,
/// alternates, markups by category, tax, overhead and profit, contingency, bond,
/// the bid summary and the proposal letter. It is stored in the document (catalog
/// entry \ref WORKSHEET_KEY, a stream with JSON data), so it travels with the plan.
///
/// Bid order: cost of the categories + markups of the categories + sales tax on
/// the material cost = subtotal; overhead and profit on the subtotal; contingency
/// on the subtotal with the overhead and profit; bond on all of it. Alternates
/// get the same markups as the base bid. The totals of the base bid and of each
/// alternate are rounded to cents, so the printed amounts sum to the printed total.
struct PDF4QTLIBCORESHARED_EXPORT PDFEstimateWorksheet
{
    static constexpr const char* WORKSHEET_KEY = "PDF4QT_EstimateWorksheet";
    static constexpr const char* RULE_KEY_PREFIX = "rule:";

    std::vector<PDFWorksheetExtraLine> extraLines;
    std::vector<PDFWorksheetOverride> overrides;
    std::vector<PDFWorksheetAlternate> alternates;
    PDFWorksheetJob job;
    PDFReal materialTaxPercent = qQNaN();       ///< Sales tax (NaN = tax of the price library)
    PDFReal overheadProfitPercent = qQNaN();    ///< Overhead and profit (NaN = markup of the price library)
    std::array<PDFReal, size_t(PDFCostCategory::LastCategory)> categoryMarkupPercents = { };
    PDFReal contingencyPercent = 0.0;
    PDFReal bondPercent = 0.0;
    int extraMobilizations = 0;                 ///< Mobilizations beyond the first one (charged by the small job rules)
    std::map<QString, PDFReal> notToExceed;     ///< Not-to-exceed quantities of the quote by the takeoff label

    bool operator==(const PDFEstimateWorksheet& other) const;

    /// Returns true, if the worksheet has no data (nothing is stored in the document)
    bool isEmpty() const;

    const PDFWorksheetOverride* findOverride(const QString& key) const;
    PDFWorksheetOverride& getOverride(const QString& key);

    /// Removes the overrides, which don't change anything
    void removeEmptyOverrides();

    /// Removes the overrides of the lines, which are no longer in the takeoff
    void removeOverrides(const QStringList& keys);

    PDFWorksheetExtraLine* findExtraLine(const QString& id);

    /// Changes the quantity of the extra line. The labor added with a cost item of the
    /// price library follows the quantity of the item, until its hours are typed.
    void setExtraLineQuantity(const QString& id, PDFReal quantity);

    /// Removes the extra line with its labor
    void removeExtraLine(const QString& id);
    const PDFWorksheetAlternate* findAlternate(const QString& id) const;

    /// Removes the alternate, its lines go to the base bid
    void removeAlternate(const QString& id);

    /// Returns the name, or the name with a number, if an alternate of this name exists
    /// already (the parts of the bid are identified by their names in the workbook)
    /// \param name Name of an alternate
    /// \param ignoredId Id of the alternate, which gets the name
    QString getUniqueAlternateName(const QString& name, const QString& ignoredId = QString()) const;

    /// Renames the alternates of the same name (worksheets merged from more files)
    void makeAlternateNamesUnique();

    /// Changes the lines of the result of \ref calculate: excluded from the bid, phase,
    /// alternate (values, which are not set, stay). Labor lines follow their items, a labor
    /// line changed differently from its item is kept separate (fixtures supplied by
    /// others and installed by us).
    void setLineState(const PDFEstimate& estimate,
                      const std::vector<int>& rowIndices,
                      const std::optional<bool>& excluded,
                      const std::optional<QString>& phase,
                      const std::optional<QString>& alternateId);

    /// Computes the worksheet from the estimate of the takeoff
    PDFWorksheetResult calculate(const PDFEstimate& estimate) const;

    /// Merges the changes of a worksheet made in two places (two programs with the same
    /// job, or the job details open while the job file is changed): the lines, the
    /// changes of the takeoff lines, the alternates, the rates and the fields of the job
    /// are merged one by one. A part changed in both places is taken from \p own.
    /// \param base Worksheet before the changes
    /// \param own Worksheet with the own changes
    /// \param other Worksheet with the changes of the other place
    static PDFEstimateWorksheet merge(const PDFEstimateWorksheet& base, const PDFEstimateWorksheet& own, const PDFEstimateWorksheet& other);

    QByteArray toJson() const;
    static PDFEstimateWorksheet fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Reads the worksheet of the document (empty worksheet, if there is none)
    static PDFEstimateWorksheet load(const PDFDocument* document);

    /// Writes the worksheet into the document (an empty worksheet removes the entry)
    static void store(PDFDocumentBuilder* builder, const PDFEstimateWorksheet& worksheet);

    /// Returns the key of a line of the estimate. \p previousItemKey is the key
    /// of the line of the cost item, which precedes a labor line of a crew.
    static QString getLineKey(const PDFEstimateLine& line, const QString& previousItemKey);

    /// Returns the name of the group of the row
    static QString getGroupName(const PDFWorksheetResult& result, const PDFWorksheetRow& row, PDFWorksheetGrouping grouping);

    static QString getGroupingName(PDFWorksheetGrouping grouping);

    /// Table of the rows (header first)
    static std::vector<QStringList> createTable(const PDFWorksheetResult& result);

    /// Table of the bid summary (label, amount, "total" for the rows of the bid totals)
    static std::vector<QStringList> createSummaryTable(const PDFWorksheetResult& result);

    /// Workbook with the sheets Worksheet (lines and formulas of the bid) and Bid Summary
    static QByteArray createXlsx(const PDFWorksheetResult& result, const PDFWorksheetJob& job, bool compress = true);

    /// Text of the proposal letter as HTML
    /// \param draft Draft of the proposal (marked as a draft, placeholder prices allowed)
    static QString createProposalHtml(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const QDate& date, bool draft = false);

    /// Text of the quote to paste into QuickBooks: one line per row, the description
    /// and the amount separated by a tab - the lump sum (or the base bid), the scope
    /// text and the scope lines of a lump sum quote, the options and alternates (amounts in
    /// the text, so they are not added into the total) and the inclusions without an amount,
    /// the exclusions at $0.00
    static QString createQuoteText(const PDFWorksheetResult& result, const PDFWorksheetJob& job);

    /// Writes the proposal letter as a PDF file
    /// A final proposal (not a draft) is refused, while the bid has placeholder prices
    /// or while a plan file of the job can't be read.
    static bool writeProposal(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job, const QDate& date, QString* errorMessage, bool draft = false);

    /// Writes the workbook of the worksheet (refused, while a plan file of the job can't be read)
    static bool writeXlsx(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job, QString* errorMessage);
};

}   // namespace pdf

#endif // PDFESTIMATEWORKSHEET_H
