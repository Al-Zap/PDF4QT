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

#ifndef PDFPRICELIST_H
#define PDFPRICELIST_H

#include "pdfglobal.h"
#include "pdfestimate.h"

#include <QDate>
#include <QStringList>

#include <array>
#include <set>
#include <vector>

namespace pdf
{

/// Sheet of a price list (a CSV file has one sheet without a name)
struct PDF4QTLIBCORESHARED_EXPORT PDFPriceListSheet
{
    QString name;
    std::vector<QStringList> rows;      ///< Cells of the rows as texts (numbers in the invariant format)

    /// Number cells of a workbook shown as a percent (the cell holds 0.08 for 8%) and
    /// as a date or a time (the cell holds the serial number), by row and column
    std::set<std::pair<int, int>> percentCells;
    std::set<std::pair<int, int>> dateCells;
};

/// Column of a price list, which the import reads
enum class PDFPriceListColumn
{
    CatalogNumber,
    Description,
    Unit,
    Price,
    Date,
    LastColumn
};

/// Settings of the import of a price list
struct PDF4QTLIBCORESHARED_EXPORT PDFPriceListImportSettings
{
    int headerRow = -1;                 ///< Index of the header row (-1 = no header, all rows are data)
    std::array<int, size_t(PDFPriceListColumn::LastColumn)> columns = { -1, -1, -1, -1, -1 };  ///< Index of each column (-1 = not in the list)
    QString supplier;                   ///< Supplier of the prices
    QDate priceDate;                    ///< Date of the prices of rows without a date (quote date)
    bool addNewItems = false;           ///< Catalog numbers not in the library are added as new cost items
    PDFCostCategory newItemCategory = PDFCostCategory::Material;
    bool sellPrices = false;            ///< Prices of the list are sell prices (all-in unit prices), not costs

    int getColumn(PDFPriceListColumn column) const { return columns[size_t(column)]; }
    void setColumn(PDFPriceListColumn column, int index) { columns[size_t(column)] = index; }
};

/// What the import does with one row of the price list
struct PDF4QTLIBCORESHARED_EXPORT PDFPriceListChange
{
    enum class Status
    {
        Updated,        ///< Price of the cost items is changed
        Unchanged,      ///< The price is already in the library
        New,            ///< New cost item is added (PDFPriceListImportSettings::addNewItems)
        NotInLibrary,   ///< No cost item has the catalog number (or the name)
        UnitMismatch,   ///< Unit of the list can't be converted to the unit of any of the items
        Duplicate,      ///< The catalog number is on an earlier row of the list
        Invalid         ///< Row has no catalog number or no valid price
    };

    int row = -1;                       ///< Index of the row of the sheet
    Status status = Status::Invalid;
    QString catalogNumber;
    QString description;
    QString unit;                       ///< Unit of the list (C and M are converted to the unit)
    PDFReal listPrice = 0.0;            ///< Price of the list as written (per C, per M, ...)
    PDFReal unitCost = 0.0;             ///< Price per unit of the item
    QDate date;
    QStringList itemIds;                ///< Cost items, whose price is changed (items with a unit not fitting the list are left out)
    std::vector<PDFReal> itemUnitCosts; ///< New price of each cost item in its unit (parallel to itemIds)
    QString itemName;                   ///< Name of the (first) cost item
    PDFReal oldUnitCost = 0.0;          ///< Price of the (first) cost item before the import
    QString note;                       ///< Why the row is not imported, or a conversion of the unit
    bool isLargeChange = false;         ///< The new price is very different from the old one (mostly a price per C or M taken as a price of one unit)

    /// Ratio of the new and the old price (or the other way round), above which the change is large
    static constexpr PDFReal LARGE_CHANGE_RATIO = 10.0;

    /// Returns true, if the change modifies the library
    bool isApplied() const { return status == Status::Updated || status == Status::New; }
};

/// Result of the import - changes of the rows of the list
struct PDF4QTLIBCORESHARED_EXPORT PDFPriceListImportResult
{
    std::vector<PDFPriceListChange> changes;

    /// Returns the number of rows with the status
    int getCount(PDFPriceListChange::Status status) const;
};

/// Import of supplier quotes and price lists (CSV, XLSX) into the cost items
/// of the price library. Rows are matched to the cost items by the catalog
/// number (letter case, spaces, dashes, dots and slashes are ignored), the price
/// of a matched item is replaced and the old price goes to the history of the
/// item (PDFCostItem::priceHistory) with its date and supplier.
class PDF4QTLIBCORESHARED_EXPORT PDFPriceListImport
{
public:
    PDFPriceListImport() = delete;

    /// Reads the CSV data (separator comma, semicolon or tab, detected from the
    /// first lines, quotes as in Excel, UTF-8 with or without BOM, UTF-16 with BOM, or Latin-1). A quote
    /// inside of a cell is an inch mark (3/4" EMT), not a quote of the cell.
    static PDFPriceListSheet readCsv(const QByteArray& data);

    /// Reads the sheets of an XLSX workbook (shared strings, inline strings, numbers,
    /// booleans and cached values of formulas; empty cells keep the column positions)
    /// \param data Data of the workbook
    /// \param sheets Sheets of the workbook in their order
    /// \param errorMessage Error message, if the data are not a workbook
    static bool readXlsx(const QByteArray& data, std::vector<PDFPriceListSheet>& sheets, QString* errorMessage);

    /// Reads the file (.xlsx is a workbook, anything else is read as CSV)
    static bool readFile(const QString& fileName, std::vector<PDFPriceListSheet>& sheets, QString* errorMessage);

    /// Finds the header row (one of the first 20 rows with a price column and a catalog
    /// number column) and the columns by their captions (Catalog #, Part No., Item #,
    /// SKU, Model; Description; Unit, UOM; Price, Net Price, Unit Cost; Date). A caption
    /// with both a price and a unit (Price UOM) is decided by the cells. A header with the
    /// description only is used, when no row has a catalog number column. Without a
    /// header, the catalog number is the first column of texts and the price the first
    /// column of prices.
    static PDFPriceListImportSettings detectSettings(const PDFPriceListSheet& sheet);

    /// Returns what the import of the sheet does with the library (the library is not changed).
    /// Rows are matched by the catalog number, otherwise by the description to the items
    /// without a catalog number (to all items, when the list has no catalog number column).
    static PDFPriceListImportResult createChanges(const PDFEstimateLibrary& library, const PDFPriceListSheet& sheet, const PDFPriceListImportSettings& settings);

    /// Applies the changes to the library: prices of the matched items are set
    /// (the old price goes to the history), new items are added. Returns the number
    /// of the changed or added cost items.
    static int apply(PDFEstimateLibrary& library, const PDFPriceListImportResult& result, const PDFPriceListImportSettings& settings);

    /// Returns the cost items, whose price is older than the number of days, or whose
    /// date of the price is not known, the oldest first (unknown dates first)
    static std::vector<const PDFCostItem*> getOldPrices(const PDFEstimateLibrary& library, int days, const QDate& today);

    /// Normalizes the catalog number for the matching (upper case, without spaces,
    /// dashes, dots, slashes and underscores)
    static QString normalizeCatalogNumber(const QString& catalogNumber);

    /// Parses a price ($1,234.50, 1234.5, USD 12.00, 12.50/ea, (12.00) is refused).
    /// A suffix /C, /M or /100 ft (also 45.00 C) gives the quantity of the price, the
    /// price returned is still the price of the list.
    /// \param text Text of the cell
    /// \param price Price
    /// \param perQuantity Quantity of the price (1, 100 for /C, 1000 for /M)
    /// \param perUnit Unit written next to the price (ea, C, 100 ft), empty without a unit (optional)
    static bool parsePrice(const QString& text, PDFReal& price, PDFReal& perQuantity, QString* perUnit = nullptr);

    /// Parses a date (ISO, US month/day/year, day.month.year, Excel serial number)
    static QDate parseDate(const QString& text);

    /// Returns the quantity of a unit of the list: 100 for C (hundred), 1000 for M
    /// (thousand, MFT), the number of 100 ft or 250', 1 otherwise
    static PDFReal getUnitQuantity(const QString& unit);

    /// Returns the unit without its quantity in the common form (CFT and 100 ft -> ft, EACH -> ea,
    /// C -> empty)
    static QString getBaseUnit(const QString& unit);

    /// Returns the unit of a value given per a quantity of the unit (C and ft -> 100 ft).
    /// A quantity with its own unit (100 ft) is the unit of the value.
    static QString getUnitWithQuantity(const QString& per, const QString& unit);

    /// Converts a value per one unit (price, labor hours) to a value per another unit, the
    /// units can have a quantity (per C to per ft, per m to per ft, per 100 ft to per C).
    /// An unknown unit (empty, or a quantity only as C) fits any unit.
    /// \param value Value per fromUnit
    /// \param fromUnit Unit of the value
    /// \param toUnit Unit of the result
    /// \param result Value per toUnit
    /// \returns false, if the units can't be converted
    static bool convertUnit(PDFReal value, const QString& fromUnit, const QString& toUnit, PDFReal& result);

    /// Returns the number of the decimals of a unit cost: 2, or up to 4 for the
    /// prices of fractions of a cent (wire of $0.152 per foot)
    static int getUnitCostDecimals(PDFReal unitCost);

    /// Formats a unit cost in the currency with the decimals of getUnitCostDecimals
    static QString formatUnitCost(PDFReal unitCost);

    /// Returns the translated name of the column
    static QString getColumnName(PDFPriceListColumn column);

    /// Returns the translated text of the status
    static QString getStatusName(PDFPriceListChange::Status status);
};

}   // namespace pdf

#endif // PDFPRICELIST_H
