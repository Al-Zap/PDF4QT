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

#ifndef PDFESTIMATE_H
#define PDFESTIMATE_H

#include "pdfglobal.h"
#include "pdfmarkupslist.h"
#include "pdfvoltagedrop.h"

#include <QDate>
#include <QJsonObject>
#include <QStringList>

#include <array>
#include <cmath>
#include <vector>

namespace pdf
{
struct PDFTakeoffItemLibrary;

/// Category of a cost item. The estimate shows a subtotal of each category,
/// the sales tax is added to the material only.
enum class PDFCostCategory
{
    Material,
    Labor,
    Equipment,
    Subcontract,
    Other,
    LastCategory
};

/// What quantity of the takeoff drives an assembly: the number of the markups
/// (fixtures of a type, pole bases), their total length (trench, conduit, wire)
/// or their total area (concrete, restoration), or the total of a custom column
/// of the markups list (trench volume in cu yd, labor hours)
/// Prices of the estimate
enum class PDFEstimatePricing
{
    Cost,       ///< Cost prices, the sales tax and the overhead and profit are added to them
    Sell        ///< Sell prices of the items (all-in unit prices), no tax and no markup are added
};

enum class PDFAssemblyBasis
{
    Count,
    Length,
    Area,
    Column,
    LastBasis
};

/// Earlier price of a cost item (the price, which a newer price replaced)
struct PDF4QTLIBCORESHARED_EXPORT PDFCostItemPrice
{
    QDate date;                 ///< Date of the price (invalid, if not known)
    PDFReal unitCost = 0.0;
    QString supplier;           ///< Supplier of the price (empty, if not known)

    bool operator==(const PDFCostItemPrice&) const = default;
};

/// Priced item of the library - a material (pole, fixture, conduit per foot),
/// labor (electrician hour), equipment rental or a subcontract
struct PDF4QTLIBCORESHARED_EXPORT PDFCostItem
{
    QString id;
    QString name;
    PDFCostCategory category = PDFCostCategory::Material;
    QString unit;               ///< Unit of the item (ea, ft, hr, ...), shown only
    PDFReal unitCost = 0.0;
    PDFReal laborHours = 0.0;   ///< Labor unit - hours to install one unit of the item (0 = no labor)
    QString crewId;             ///< Crew, which installs the item (empty = default crew of the library)

    QString catalogNumber;      ///< Catalog (part) number of the supplier, matched by the price list import
    QString supplier;           ///< Supplier of the current price
    QDate priceDate;            ///< Date of the current price (invalid, if not known)
    std::vector<PDFCostItemPrice> priceHistory; ///< Earlier prices, the oldest first
    PDFReal sellPrice = qQNaN();///< Sell price of one unit (NaN = no sell price), used by PDFEstimatePricing::Sell
    bool placeholder = false;   ///< Price is a placeholder (made-up value), a final quote is refused while it is used

    bool hasSellPrice() const { return !std::isnan(sellPrice); }

    /// Returns the price of one unit for the pricing. Sell prices without a sell
    /// price of the item are the cost increased by the markup.
    /// \param pricing Pricing of the estimate
    /// \param markupPercent Markup of the cost (used only for the sell prices of items without a sell price)
    PDFReal getPrice(PDFEstimatePricing pricing, PDFReal markupPercent) const;

    /// Maximal number of the earlier prices kept in the history
    static constexpr size_t MAX_PRICE_HISTORY = 50;

    bool operator==(const PDFCostItem& other) const;

    /// Sets a new price, its date and supplier. The current price goes to the history,
    /// if it is different from the new price.
    void setPrice(PDFReal newUnitCost, const QDate& newDate, const QString& newSupplier);

    /// Returns true, if the price is older than the number of days before today,
    /// or if the date of the price is not known
    bool isPriceOlderThan(int days, const QDate& today) const;

    QJsonObject toJson() const;
    static PDFCostItem fromJson(const QJsonObject& object);
};

/// Item of an assembly with its quantity per unit of the assembly (2 hours of labor
/// per fixture, 1.1 ft of wire per foot of the trench, ...), or with a formula,
/// which gives the quantity of the item for each markup ("Ceil([Length] / 10)"
/// couplings, "[Length] * [Width] * [Depth] / 27" cubic yards of spoil), see
/// PDFTakeoffFormulaContext for the names, which the formula can use.
struct PDF4QTLIBCORESHARED_EXPORT PDFAssemblyComponent
{
    QString itemId;
    PDFReal quantity = 1.0;
    QString formula;            ///< Quantity of the item for each markup (empty = quantity per unit of the assembly)
    PDFReal wastePercent = 0.0; ///< Waste added to the quantity (10 % = 1.1 times the quantity)
    PDFReal laborHours = qQNaN(); ///< Labor unit of the item in this assembly (NaN = labor unit of the cost item)

    bool hasLaborHours() const { return !std::isnan(laborHours); }

    bool hasFormula() const { return !formula.trimmed().isEmpty(); }

    /// Returns the factor of the waste (1.1 for 10 %)
    PDFReal getWasteFactor() const { return 1.0 + wastePercent / 100.0; }

    bool operator==(const PDFAssemblyComponent& other) const
    {
        return itemId == other.itemId && quantity == other.quantity && formula == other.formula && wastePercent == other.wastePercent &&
               (laborHours == other.laborHours || (std::isnan(laborHours) && std::isnan(other.laborHours)));
    }
};

/// Assembly - what a takeoff item costs. The name of the assembly is matched with
/// the label of the takeoff (fixture type of the count markers, subject of the
/// measurements), letter case and spaces around are ignored.
struct PDF4QTLIBCORESHARED_EXPORT PDFAssembly
{
    QString id;
    QString name;
    PDFAssemblyBasis basis = PDFAssemblyBasis::Count;
    QString unit;               ///< Unit of the length (ft, m, ...) or of the area (sq ft, sq m); empty for counts
    std::vector<PDFAssemblyComponent> components;
    QString column;             ///< Name of the custom column of PDFAssemblyBasis::Column (its total is the quantity)
    QStringList aliases;        ///< Other takeoff labels priced by the assembly (a subject or fixture type of a plan, e.g. "Length Measurement" or "A")

    /// Returns true, if the assembly prices the takeoff label (its name or one of its aliases, case ignored)
    bool matchesLabel(const QString& label) const;

    /// Returns true, if the takeoff label is one of the aliases of the assembly (not its name, case ignored)
    bool hasAlias(const QString& label) const;

    /// Returns true, if the quantity of some component is given by a formula, so the price of one unit
    /// depends on the markups
    bool hasFormula() const;

    bool operator==(const PDFAssembly&) const = default;

    QJsonObject toJson() const;
    static PDFAssembly fromJson(const QJsonObject& object);
};

/// Crew of the labor - its rate is the cost of one hour of the work (a composite
/// rate of a journeyman and an apprentice, a laborer, ...)
struct PDF4QTLIBCORESHARED_EXPORT PDFLaborCrew
{
    QString id;
    QString name;
    PDFReal rate = 0.0;         ///< Cost of one hour
    bool placeholder = false;   ///< The rate is only an example (starter library), a final quote is refused while it uses it

    bool operator==(const PDFLaborCrew&) const = default;

    QJsonObject toJson() const;
    static PDFLaborCrew fromJson(const QJsonObject& object);
};

/// Difficulty factor of the labor (height, night work, hand dig, ...). A factor
/// of the whole job multiplies all labor; other factors are used by the takeoff
/// items and markups, whose property "Labor Factor" names them ("Night, Hand Dig")
/// or which give the multiplier directly (1.25).
struct PDF4QTLIBCORESHARED_EXPORT PDFLaborFactor
{
    QString id;
    QString name;
    PDFReal percent = 0.0;      ///< Labor added by the factor (25 % = 1.25 times the hours)
    bool wholeJob = false;      ///< Factor of the whole job (all labor of the estimate)

    bool operator==(const PDFLaborFactor&) const = default;

    PDFReal getMultiplier() const { return 1.0 + percent / 100.0; }

    QJsonObject toJson() const;
    static PDFLaborFactor fromJson(const QJsonObject& object);
};

/// Standard wording of the quotes of the company, kept in the price library (the
/// private rate file). Empty texts of a job are filled from it.
struct PDF4QTLIBCORESHARED_EXPORT PDFQuoteWording
{
    QString intro;              ///< First paragraph of the quote
    QString scope;              ///< Scope of the work (paragraphs)
    QString inclusions;         ///< One inclusion per line
    QString exclusions;         ///< One exclusion per line (listed at $0.00 in a lump sum quote)
    QString assumptions;        ///< One assumption per line
    QString terms;              ///< Terms and conditions (paragraphs)

    bool operator==(const PDFQuoteWording&) const = default;

    bool isEmpty() const { return *this == PDFQuoteWording(); }

    QJsonObject toJson() const;
    static PDFQuoteWording fromJson(const QJsonObject& object);
};

/// Rules of small jobs, kept in the price library (the private rate file). The
/// estimate worksheet adds their lines to the base bid.
struct PDF4QTLIBCORESHARED_EXPORT PDFSmallJobRules
{
    PDFReal minimumCharge = 0.0;        ///< Base bid is at least this amount (0 = no minimum)
    PDFReal travelPerCrewDay = 0.0;     ///< Travel charged for each crew-day (0 = no travel)
    PDFReal mobilizationCharge = 0.0;   ///< Charge of each extra mobilization (0 = none)
    PDFReal crewDayHours = 8.0;         ///< Hours of a crew-day
    bool roundUpToCrewDays = false;     ///< Labor is rounded up to whole crew-days

    bool operator==(const PDFSmallJobRules&) const = default;

    bool isEmpty() const { return *this == PDFSmallJobRules(); }

    /// Returns the number of crew-days of the labor hours (0 for no labor)
    int getCrewDays(PDFReal laborHours) const;

    QJsonObject toJson() const;
    static PDFSmallJobRules fromJson(const QJsonObject& object);
};

/// Price library of the user: cost items, assemblies and the rates of the estimate.
/// It is kept with the tool chest of the user (a file next to the tool chest).
struct PDF4QTLIBCORESHARED_EXPORT PDFEstimateLibrary
{
    std::vector<PDFCostItem> items;
    std::vector<PDFAssembly> assemblies;
    PDFReal materialTaxPercent = 0.0;   ///< Sales tax added to the material
    PDFReal markupPercent = 0.0;        ///< Overhead and profit added to the subtotal with the tax
    std::vector<PDFLaborCrew> crews;
    QString defaultCrewId;              ///< Crew of the cost items without a crew (empty = the first crew)
    std::vector<PDFLaborFactor> laborFactors;
    PDFEstimatePricing pricing = PDFEstimatePricing::Cost;  ///< Prices used by the estimate
    PDFQuoteWording quoteWording;       ///< Standard wording of the quotes
    PDFSmallJobRules smallJobRules;     ///< Minimum charge, travel, mobilizations, crew-days
    PDFWireSizingSettings wireSizing;   ///< Voltage, allowed voltage drop and the largest wire of the circuits

    bool operator==(const PDFEstimateLibrary&) const = default;

    /// Returns the cost items, whose price is a placeholder
    std::vector<const PDFCostItem*> getPlaceholderItems() const;

    /// Returns the crew with the id, or nullptr
    const PDFLaborCrew* findCrew(const QString& id) const;

    /// Returns the crew of the cost item (its own crew, the default crew, or the
    /// first crew), or nullptr, if the library has no crews
    const PDFLaborCrew* getItemCrew(const PDFCostItem& item) const;

    /// Returns the labor factor of the name (case and spaces ignored), or nullptr
    const PDFLaborFactor* findLaborFactorByName(const QString& name) const;

    /// Returns the multiplier of the factors of the whole job
    PDFReal getWholeJobLaborMultiplier() const;

    /// Returns the labor hours of one unit of the assembly (labor units of the
    /// components without a formula, with their waste)
    PDFReal getLaborHours(const PDFAssembly& assembly) const;

    /// Imports labor units from a CSV file (comma, semicolon or tab separated):
    /// columns Item (or Name / Description), Unit, Hours (or Labor / Hours per Unit /
    /// Labor Units), optional Per (hours are given per 100 ft, per C, per 1000 ft, ...; the
    /// unit can have the quantity too: C, CFT) and Crew (name of the crew). Without a header
    /// the columns are Item, Unit, Hours, Per. The hours are converted to the unit of the
    /// cost item. A cost item of the same name (case and spaces ignored) gets the labor
    /// unit, other names are added as new material items without a price.
    /// \param data Data of the CSV file
    /// \param updatedCount Number of updated items
    /// \param addedCount Number of added items
    /// \param errorMessage Error, if the file has no labor units
    /// \param skippedItems Items left out, because the unit of the file can't be converted to their unit (optional)
    /// \returns True, if at least one labor unit has been imported
    bool importLaborUnits(const QByteArray& data, int& updatedCount, int& addedCount, QString* errorMessage, QStringList* skippedItems = nullptr);

    /// Removes the crew (cost items of the crew get the default crew)
    void removeCrew(const QString& crewId);

    bool isEmpty() const { return items.empty() && assemblies.empty(); }

    /// Returns the item with the id, or nullptr
    const PDFCostItem* findItem(const QString& id) const;

    /// Returns the assembly with the id, or nullptr
    const PDFAssembly* findAssembly(const QString& id) const;

    /// Returns the assemblies, whose name or alias is the label of the takeoff
    std::vector<const PDFAssembly*> findAssembliesByName(const QString& label) const;

    /// Returns the assemblies, which can price a takeoff row of the kind (count assemblies
    /// for counts, length assemblies for lengths, area assemblies for areas). Assemblies
    /// sharing more words with the label come first (Conduit -> Conduit 1 in PVC), then
    /// the others in the natural order of the names. The scores (number of the shared
    /// words) are written into scores, if given.
    /// \param label Takeoff label (fixture type or subject of the markups)
    /// \param kind Kind of the takeoff row
    /// \param scores Scores of the returned assemblies (parallel to the result)
    std::vector<const PDFAssembly*> suggestAssemblies(const QString& label, PDFMarkupKind kind, std::vector<int>* scores = nullptr) const;

    /// Adds the takeoff label as an alias of the assembly, so the assembly prices the
    /// takeoff rows of the label. Returns false, if the assembly is missing or the label
    /// is empty; the label is not added twice.
    bool addAlias(const QString& assemblyId, const QString& label);

    /// Makes the assembly the only one of the basis, which has the takeoff label as an
    /// alias. The label is only taken from the assemblies, if the id is empty. An
    /// assembly of the basis named by the label prices the label itself, so no alias is
    /// added then (the row would be priced twice).
    /// \param label Takeoff label
    /// \param basis Basis of the assemblies
    /// \param assemblyId Assembly of the basis, or an empty id
    void setAliasAssembly(const QString& label, PDFAssemblyBasis basis, const QString& assemblyId);

    /// Returns the price of one unit of the assembly (sum of the components with
    /// their waste; components with a formula are not included, their quantity
    /// depends on the markups)
    PDFReal getUnitPrice(const PDFAssembly& assembly) const;

    /// Returns the rate of the crew for the pricing (sell prices: the rate increased by the markup)
    PDFReal getCrewRate(const PDFLaborCrew& crew) const;

    /// Removes the item and its use in the assemblies
    void removeItem(const QString& itemId);

    /// Creates a new unique id
    static QString createId();

    QByteArray toJson() const;
    static PDFEstimateLibrary fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Returns the path of the file of the price library of the user. It is the file
    /// chosen by setLibraryFile (a private rate file outside of the program, for example
    /// in a shared folder), or the environment variable PDF4QT_PRICE_LIBRARY, otherwise
    /// estimate-library.json next to the tool chest.
    static QString getDefaultFileName();

    /// Returns the file of the price library next to the tool chest (the file used,
    /// when no other file is chosen)
    static QString getBuiltInFileName();

    /// Returns the file chosen by setLibraryFile (empty, if none)
    static QString getChosenLibraryFile();

    /// Chooses the file of the price library for all programs (stored in
    /// price-library-location.json of the shared data directory). An empty
    /// file name returns to the file next to the tool chest.
    static bool setLibraryFile(const QString& fileName);

    /// Loads the library (empty file name means the default file). A missing file is an
    /// empty library, so is a file, which can't be read - see \ref getFileError.
    static PDFEstimateLibrary load(const QString& fileName = QString());

    /// Returns true, if the file name (empty means the default file) is the file chosen by
    /// setLibraryFile and the file does not exist (drive not available, file moved)
    static bool isChosenLibraryMissing(const QString& fileName = QString());

    /// Returns the error, when the file of the library exists, but it can't be read
    /// (damaged, cut short, not available offline), or the file chosen by the user is
    /// missing. Empty, if the file is all right or if there is no file yet.
    static QString getFileError(const QString& fileName = QString());

    /// Saves the library (empty file name means the default file). The library before
    /// the change is kept in the backup file. A file, which exists and can't be read, is
    /// not overwritten (the prices in it could be lost), false is returned.
    static bool save(const PDFEstimateLibrary& library, const QString& fileName = QString());

    /// Merges the changes of the library made at the same time by two programs (the editor and
    /// the estimator, or two users of a shared rate file). Items, assemblies, crews and labor
    /// factors are compared by their id, the own change of the same entry wins.
    /// \param base Library, from which both changes started
    /// \param own Library changed by this program
    /// \param other Library changed by the other program
    static PDFEstimateLibrary merge(const PDFEstimateLibrary& base, const PDFEstimateLibrary& own, const PDFEstimateLibrary& other);

    /// Merges the own changes with the changes saved into the file since the base was read
    /// (a file, which does not exist or can't be read, changes nothing)
    static PDFEstimateLibrary mergeWithFile(const PDFEstimateLibrary& base, const PDFEstimateLibrary& own, const QString& fileName);

    /// Returns the file of the backup (the library before the last change)
    static QString getBackupFileName(const QString& fileName = QString());

    /// Returns true, if the library can be read from the backup
    static bool hasBackup(const QString& fileName = QString());

    /// Puts the backup in the place of the library. The file, which can't be read, is
    /// kept under another name (.damaged).
    static bool restoreBackup(const QString& fileName = QString());

    /// Creates an example library of a site lighting contractor (pole light,
    /// wall pack, trench with conduit and wire). The prices are placeholders,
    /// which the user replaces by their own prices.
    static PDFEstimateLibrary createExample();
};

/// Line of the estimate - one item of an assembly of a takeoff row, or a takeoff
/// row without a price (no assembly, or its quantity can't be converted)
struct PDF4QTLIBCORESHARED_EXPORT PDFEstimateLine
{
    QString space;                  ///< Space of the takeoff row (empty, if the takeoff is not grouped by the spaces)
    QString takeoffLabel;           ///< Label of the takeoff (fixture type, subject)
    PDFMarkupKind kind = PDFMarkupKind::Other;
    PDFReal takeoffQuantity = 0.0;  ///< Quantity of the takeoff in the unit of the assembly
    QString takeoffUnit;            ///< "ea", or the unit of the assembly
    QString assemblyId;
    QString assemblyName;
    QString itemId;
    QString itemName;
    PDFCostCategory category = PDFCostCategory::Other;
    PDFReal quantity = 0.0;         ///< Quantity of the item
    QString unit;                   ///< Unit of the item
    PDFReal unitCost = 0.0;         ///< Price of one unit (sell price for PDFEstimatePricing::Sell)
    PDFReal total = 0.0;
    PDFReal cost = 0.0;             ///< Cost of the line (equal to the total for PDFEstimatePricing::Cost)
    bool priced = false;            ///< False for a takeoff row without a price
    bool placeholder = false;       ///< Price of the item is a placeholder
    QString note;                   ///< Why the row is not priced, or the error of the formula of a priced row
    QString formula;                ///< Formula of the component, which gave the quantity (empty, if none)
    int formulaErrorCount = 0;      ///< Number of markups, for which the formula gave an error (they are not in the quantity)
    PDFReal laborHours = 0.0;       ///< Labor hours of the line (lines of the labor of a crew and labor items in hours)
    QString crewId;                 ///< Crew of a labor line
    PDFReal laborRate = 0.0;        ///< Rate of the crew of a labor line (also when the labor is in the sell price of the item)
    bool laborInSellPrice = false;  ///< Labor line with the hours only, the all-in sell price of its item includes the labor
    PDFReal laborPerItemUnit = 0.0; ///< Labor line of a crew: hours per unit of the quantity of its item (with the labor factors)
    int takeoffRowIndex = -1;       ///< Index of the row of the takeoff summary, which the line prices
};

/// Total of one cost item over the whole estimate (material list)
struct PDF4QTLIBCORESHARED_EXPORT PDFEstimateItemTotal
{
    QString itemId;
    QString itemName;
    PDFCostCategory category = PDFCostCategory::Other;
    PDFReal quantity = 0.0;
    QString unit;
    PDFReal unitCost = 0.0;
    PDFReal total = 0.0;
};

/// Priced estimate of a takeoff
struct PDF4QTLIBCORESHARED_EXPORT PDFEstimate
{
    /// Takeoff rows priced by two or more assemblies of the same basis (two assemblies of
    /// one name in the price library), so they are probably priced twice: "label: assemblies"
    QStringList multiplePricedRows;

    /// Values of the labor factor property of the markups, which are neither a number
    /// nor a labor factor of the price library, so the labor of the markups is priced
    /// without them: "label: value"
    QStringList unknownLaborFactors;

    std::vector<PDFEstimateLine> lines;
    std::array<PDFReal, size_t(PDFCostCategory::LastCategory)> categoryTotals = { };
    PDFReal subtotal = 0.0;
    PDFReal materialTaxPercent = 0.0;
    PDFReal tax = 0.0;
    PDFReal markupPercent = 0.0;
    PDFReal markup = 0.0;
    PDFReal total = 0.0;
    int unpricedCount = 0;          ///< Number of takeoff rows without a price
    int rejectedCount = 0;          ///< Number of takeoff markups left out, because their review status is Rejected
    int placeholderCount = 0;       ///< Number of lines priced by a placeholder price
    PDFEstimatePricing pricing = PDFEstimatePricing::Cost;
    PDFSmallJobRules smallJobRules; ///< Rules of small jobs of the price library (used by the worksheet)
    PDFReal cost = 0.0;             ///< Cost of all lines (without the tax and the markup)
    int formulaErrorCount = 0;      ///< Number of lines, whose formula gave an error
    PDFReal laborHours = 0.0;       ///< Labor hours of all lines
    PDFReal laborMultiplier = 1.0;  ///< Multiplier of the labor factors of the whole job
    QStringList unreadFiles;        ///< Plan files of the job, whose takeoff is not in the estimate (missing, damaged or still being read)

    /// Labor of a crew over the whole estimate
    struct CrewTotal
    {
        QString crewId;
        QString name;
        PDFReal hours = 0.0;
        PDFReal rate = 0.0;
        PDFReal total = 0.0;
    };

    /// Returns the labor hours and costs of the crews (lines of the cost items in
    /// hours of the labor category are listed under their item name)
    std::vector<CrewTotal> getCrewTotals() const;

    /// Subtotals of the spaces (before the tax and the markup), in the order of the
    /// lines. Empty, if the takeoff is not grouped by the spaces. The markups
    /// outside of all spaces have an empty name.
    std::vector<std::pair<QString, PDFReal>> spaceSubtotals;

    /// Returns true, if the lines are grouped by the spaces
    bool hasSpaces() const { return !spaceSubtotals.empty(); }

    /// Totals of the cost items, ordered by the category and by the name
    std::vector<PDFEstimateItemTotal> getItemTotals() const;
};

/// Calculation and export of estimates: takeoff rows (counts, lengths, areas)
/// are priced by the assemblies of the price library.
class PDF4QTLIBCORESHARED_EXPORT PDFEstimator
{
public:
    PDFEstimator() = delete;

    /// Property of a takeoff item (or own value of a markup), which multiplies its
    /// labor: a number (1.25) or names of the labor factors ("Night, Hand Dig")
    static constexpr const char* LABOR_FACTOR_PROPERTY = "Labor Factor";

    /// Prefix of the item id of the labor lines of a crew (followed by the id of the crew)
    static constexpr const char* LABOR_LINE_PREFIX = "crew:";

    /// Prices the takeoff summary. A row of a takeoff item linked to an assembly
    /// (PDFMarkupsSummaryItem::assemblyId) is priced by that assembly, other rows
    /// are priced by each assembly with the same name, whose basis the row has (a count is always there,
    /// a length and an area only for the measurements, a column total only when
    /// the markups have values of the column, see PDFMarkupColumn). Lengths and
    /// areas are converted to the unit of the assembly.
    /// Components with a formula are evaluated for each markup of the row (when
    /// the markups are given; PDFMarkupsSummaryItem::markupIndices are the indices
    /// into them) and summed, otherwise once with the totals of the row.
    /// \param library Price library
    /// \param takeoff Takeoff summary
    /// \param markups Markups, which have been summarized (can be nullptr)
    static PDFEstimate calculate(const PDFEstimateLibrary& library, const PDFMarkupsSummaryItems& takeoff, const PDFMarkupsListItems* markups = nullptr);

    /// Returns true, if the markup is priced by the estimate. Markups with the review status
    /// Rejected are not, hidden markups are (they are hidden to see the drawing better).
    /// \param markup Markup
    static bool isPriced(const PDFMarkupsListItem& markup) { return markup.status != PDFMarkupStatus::Rejected; }

    /// Returns the markups, which are priced by the estimate, see isPriced
    /// \param markups Markups
    static PDFMarkupsListItems getPricedMarkups(const PDFMarkupsListItems& markups);

    /// Returns the number of the takeoff markups (counts, lengths, areas), which are not priced, see isPriced
    /// \param markups Markups
    static int getRejectedCount(const PDFMarkupsListItems& markups);

    /// Prices the markups (takeoff summary of the markups), rejected markups are left out
    /// \param library Price library
    /// \param markups Markups
    /// \param bySpace Takeoff is priced for each space separately (see PDFMarkupsList::summarize),
    ///        the estimate has the subtotals of the spaces
    static PDFEstimate calculate(const PDFEstimateLibrary& library, const PDFMarkupsListItems& markups, bool bySpace = false);

    /// Gives the markups without a takeoff item (plain markups of a plan, which are priced
    /// by the name or an alias of an assembly) the properties of the takeoff item of the
    /// library linked to that assembly, so the formulas of the assembly get their values
    /// (Heads, Concrete of a pole base) instead of an error. Markups with a takeoff item
    /// or with own properties are not changed.
    /// \param library Price library
    /// \param takeoffItems Library of the takeoff items
    /// \param markups Markups to be priced
    static void applyAssemblyItemProperties(const PDFEstimateLibrary& library, const PDFTakeoffItemLibrary& takeoffItems, PDFMarkupsListItems& markups);

    /// Returns the message about the plan files, whose takeoff is not in the bid (see
    /// PDFEstimate::unreadFiles). Empty, if there are none.
    static QString getUnreadFilesError(const QStringList& unreadFiles);

    /// Converts a length between the units (ft, in, yd, mi, mm, cm, m, km).
    /// Returns false, if a unit is not known. Equal units need no conversion.
    static bool convertLength(PDFReal value, const QString& fromUnit, const QString& toUnit, PDFReal& result);

    /// Converts an area between the units (sq ft, ft², sf, sq m, m², ...).
    /// Returns false, if a unit is not known. Equal units need no conversion.
    static bool convertArea(PDFReal value, const QString& fromUnit, const QString& toUnit, PDFReal& result);

    /// Returns the translated name of the category
    static QString getCategoryName(PDFCostCategory category);

    /// Returns the category of the (untranslated) key, which is stored in the files
    static PDFCostCategory getCategoryFromKey(const QString& key);
    static QString getCategoryKey(PDFCostCategory category);

    /// Returns the translated name of the basis
    static QString getBasisName(PDFAssemblyBasis basis);

    /// Returns the default unit of the assembly of the basis (ea, ft, sq ft)
    static QString getDefaultUnit(PDFAssemblyBasis basis);

    /// Returns the unit shown for the assembly ("ea" for counts)
    static QString getAssemblyUnit(const PDFAssembly& assembly);

    /// Formats an amount of money in the currency of the locale (in the C locale
    /// the dollar is used)
    static QString formatCurrency(PDFReal value);

    /// Formats the labor hours per one unit (4 decimals at most, 0.035 hr per foot is not 0.04)
    static QString formatLaborUnit(PDFReal hours);

    /// Formats the rate in percent (4 decimals at most, a sales tax of 8.875 % is not 8.88 %)
    static QString formatPercent(PDFReal percent);

    /// Returns the price of one unit of the assembly for the lists of the assemblies ($6.27 / ft), a price
    /// without the components given by formulas is the lowest one (from $6.27 / ft)
    static QString formatUnitPrice(const PDFEstimateLibrary& library, const PDFAssembly& assembly);

    /// Creates the table of the estimate: header, lines, empty row and the totals.
    /// If the estimate is grouped by the spaces, the last column is the space
    /// and the subtotals of the spaces precede the totals.
    static std::vector<QStringList> createTable(const PDFEstimate& estimate);

    /// Creates the labor summary (hours and costs of the crews, labor of the
    /// takeoff items) with a header
    static std::vector<QStringList> createLaborTable(const PDFEstimate& estimate);

    /// Creates the material list (totals of the cost items) with a header
    static std::vector<QStringList> createItemTotalsTable(const PDFEstimate& estimate);

    /// Creates an Excel workbook (XLSX) of the estimate. The first sheet has the lines
    /// and the totals (as formulas, so a change of a price in the sheet updates the
    /// total), the second sheet has the material list.
    /// \param estimate Estimate
    /// \param title Title of the estimate (name of the document)
    /// \param compress Compress the parts of the package (turned off only by the tests)
    static QByteArray createXlsx(const PDFEstimate& estimate, const QString& title, bool compress = true);

    /// Writes the estimate to a file: XLSX, if the file name ends with .xlsx, CSV otherwise
    /// \param fileName File name
    /// \param estimate Estimate
    /// \param title Title of the estimate
    /// \param errorMessage Error message, if the file can't be written
    static bool writeFile(const QString& fileName, const PDFEstimate& estimate, const QString& title, QString* errorMessage);
};

}   // namespace pdf

#endif // PDFESTIMATE_H
