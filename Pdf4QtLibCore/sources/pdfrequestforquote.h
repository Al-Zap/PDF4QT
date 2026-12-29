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

#ifndef PDFREQUESTFORQUOTE_H
#define PDFREQUESTFORQUOTE_H

#include "pdfglobal.h"
#include "pdfestimate.h"
#include "pdfestimateworksheet.h"

#include <QDate>
#include <QJsonObject>
#include <QStringList>

#include <vector>

namespace pdf
{

/// Material of a job, which a supplier is asked to quote: a cost item of the price
/// library with its quantity in the bid (base bid, alternates and options together)
struct PDF4QTLIBCORESHARED_EXPORT PDFRequestForQuoteLine
{
    QString itemId;             ///< Cost item of the price library (empty for a line typed in the job details)
    QString description;
    QString catalogNumber;
    QString supplier;           ///< Supplier of the current price of the cost item (empty, if not known)
    PDFReal quantity = 0.0;     ///< Quantity in the bid, in the unit
    QString unit;
    PDFReal lastPrice = 0.0;    ///< Current price of the price library (0 = none)
    QDate lastPriceDate;        ///< Date of the current price (invalid, if not known)
    bool placeholder = false;   ///< The current price is a placeholder (example or starter price)
    bool included = true;       ///< The line is in the request

    /// Returns true, if the item has no price to bid with: no price, a placeholder price,
    /// or a price older than the number of days (a price without a date is old)
    /// \param days Age of a price in days, after which it is asked again (0 or less = the age does not matter)
    /// \param today Today
    bool needsPrice(int days, const QDate& today) const;

    bool operator==(const PDFRequestForQuoteLine&) const = default;
};

using PDFRequestForQuoteLines = std::vector<PDFRequestForQuoteLine>;

/// Header of a request for quote and how its quantities are written
struct PDF4QTLIBCORESHARED_EXPORT PDFRequestForQuoteSettings
{
    QString supplier;           ///< Supplier the request goes to (empty = not written)
    QString projectName;
    QString projectAddress;
    QString company;            ///< Company asking for the quote
    QString companyAddress;
    QString contact;            ///< Who the quote goes to: name, phone, e-mail (lines)
    QDate requestDate;          ///< Date of the request (invalid = not written)
    QDate dueDate;              ///< The quote is needed by this date (invalid = not written)
    QString delivery;           ///< Where and when the material is needed ("Jobsite, March 2027")
    QString notes;              ///< Notes for the supplier (paragraphs)
    bool roundUpQuantities = true; ///< Quantities are rounded up to whole units (1,234.4 ft of wire = 1,235 ft)

    bool operator==(const PDFRequestForQuoteSettings&) const = default;

    QJsonObject toJson() const;
    static PDFRequestForQuoteSettings fromJson(const QJsonObject& object);
};

/// Request for quote to the suppliers: the material list of the bid with the catalog
/// numbers and quantities, written as a PDF letter, an Excel workbook or a CSV file with
/// an empty Unit Price column, or as the text of an e-mail. A workbook or a CSV file,
/// which the supplier returns with the prices filled in, is read by the import of the
/// price lists (PDFPriceListImport), so the prices go into the price library without
/// typing: rows are matched by the catalog number, rows without one by the description.
class PDF4QTLIBCORESHARED_EXPORT PDFRequestForQuote
{
public:
    PDFRequestForQuote() = delete;

    /// Age of a price in days, after which the dialog asks for it again by default
    static constexpr int DEFAULT_PRICE_AGE_DAYS = 30;

    /// Returns the material of the bid: rows of the worksheet in the bid (base bid,
    /// add alternates and options; excluded rows, rows without a price, rows of the deduct
    /// alternates and the lines of the small job rules are left out) of the material category,
    /// summed by the cost item, with the catalog number, supplier and current price of the
    /// price library. Lines typed in the job details are the cost item of the same name and
    /// unit, otherwise they are summed by their description and unit. The lines are in the
    /// natural order of their descriptions.
    /// \param bid Computed worksheet of the job
    /// \param estimate Estimate, which the worksheet was computed from
    /// \param library Price library
    static PDFRequestForQuoteLines createLines(const PDFWorksheetResult& bid, const PDFEstimate& estimate, const PDFEstimateLibrary& library);

    /// Returns the material list of the estimate (without a worksheet of the job)
    /// \param estimate Estimate
    /// \param library Price library
    static PDFRequestForQuoteLines createLines(const PDFEstimate& estimate, const PDFEstimateLibrary& library);

    /// Returns the suppliers of the lines in the natural order (without the empty one)
    static QStringList getSuppliers(const PDFRequestForQuoteLines& lines);

    /// Sets, which lines are in the request
    /// \param lines Lines
    /// \param filterSupplier Only the lines of the supplier are included (see \p supplier)
    /// \param supplier Supplier of the included lines (case and spaces ignored; empty = lines without a supplier)
    /// \param needsPriceOnly Only the lines, which need a price, are included (see PDFRequestForQuoteLine::needsPrice)
    /// \param days Age of a price in days, after which it is asked again
    /// \param today Today
    static void selectLines(PDFRequestForQuoteLines& lines, bool filterSupplier, const QString& supplier, bool needsPriceOnly, int days, const QDate& today);

    /// Returns the number of the lines in the request
    static int getIncludedCount(const PDFRequestForQuoteLines& lines);

    /// Returns the quantity of the line written into the request (rounded up, when the settings say so)
    static PDFReal getQuantity(const PDFRequestForQuoteLine& line, const PDFRequestForQuoteSettings& settings);

    /// Formats the quantity (thousands separators, no decimals for whole numbers, two decimals at most)
    static QString formatQuantity(PDFReal quantity);

    /// Returns the subject of the request ("Request for Quote - Project")
    static QString getSubject(const PDFRequestForQuoteSettings& settings);

    /// Returns the lines of the header ("Project", "Millersville Site Lighting"), only the filled ones
    static std::vector<std::pair<QString, QString>> getHeaderLines(const PDFRequestForQuoteSettings& settings);

    /// Creates the table of the included lines with the header: Line, Catalog Number,
    /// Description, Quantity, Unit, Unit Price and Lead Time (the last two are empty,
    /// the supplier fills them in)
    static std::vector<QStringList> createTable(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings);

    /// Creates the plain text of the request for an e-mail
    static QString createText(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings);

    /// Creates the request as HTML (the PDF file is printed from it)
    static QString createHtml(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings);

    /// Creates the CSV file: the lines of the header, an empty row and the table
    static QString createCsv(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings);

    /// Creates the Excel workbook: the header, the table with the quantities as numbers
    /// and an Extended Price column computed from the prices typed by the supplier
    /// \param compress Compress the parts of the package (turned off only by the tests)
    static QByteArray createXlsx(const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings, bool compress = true);

    /// Writes the request to a file: PDF (.pdf), Excel (.xlsx), text (.txt), HTML (.html, .htm),
    /// CSV otherwise. A request without lines is refused.
    /// \param fileName File name
    /// \param lines Lines
    /// \param settings Settings
    /// \param errorMessage Error message, if the file can't be written
    static bool writeFile(const QString& fileName, const PDFRequestForQuoteLines& lines, const PDFRequestForQuoteSettings& settings, QString* errorMessage);
};

}   // namespace pdf

#endif // PDFREQUESTFORQUOTE_H
