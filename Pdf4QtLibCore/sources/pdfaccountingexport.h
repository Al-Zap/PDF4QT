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

#ifndef PDFACCOUNTINGEXPORT_H
#define PDFACCOUNTINGEXPORT_H

#include "pdfestimateworksheet.h"

#include <QDate>
#include <QJsonObject>

namespace pdf
{

/// Accounting program, into which the estimate is exported
enum class PDFAccountingFormat
{
    QuickBooksDesktop,          ///< IIF file: customer, items and the estimate (File > Utilities > Import > IIF Files)
    QuickBooksOnlineEstimate,   ///< CSV of the estimate lines (import apps of QuickBooks Online - SaasAnt, Transaction Pro)
    QuickBooksOnlineItems,      ///< CSV of the products and services (QuickBooks Online Settings > Import Data > Products and Services)
    Buildertrend,               ///< CSV of the estimate lines with cost codes and cost types (Estimate > Import from Excel)
    LastFormat
};

/// Settings of the export of an estimate into an accounting program
struct PDF4QTLIBCORESHARED_EXPORT PDFAccountingExportSettings
{
    PDFAccountingFormat format = PDFAccountingFormat::QuickBooksDesktop;
    QString customer;                       ///< Customer (job) of the estimate (empty = client or project of the job)
    QString estimateNumber;                 ///< Number of the estimate (empty = none)
    QDate date;                             ///< Date of the estimate (invalid = today)
    QString incomeAccount = QStringLiteral("Construction Income");
    QString expenseAccount = QStringLiteral("Job Materials");
    QString costCode;                       ///< Cost code of all lines (empty = phase, otherwise the takeoff)
    bool markupsAsLines = false;            ///< Lines at cost and the markups as lines, otherwise the markups are in the prices of the lines

    bool operator==(const PDFAccountingExportSettings&) const = default;

    QJsonObject toJson() const;
    static PDFAccountingExportSettings fromJson(const QJsonObject& object);
};

/// Line of the exported estimate
struct PDF4QTLIBCORESHARED_EXPORT PDFAccountingLine
{
    QString item;                   ///< Name of the item in the accounting program (at most 31 characters, unique)
    QString description;
    QString itemDescription;        ///< Description of the item, which stays in the accounting program (without the takeoff, space and alternate of this job)
    QString takeoffLabel;
    QString costCode;
    PDFCostCategory category = PDFCostCategory::Other;
    PDFReal quantity = 1.0;         ///< Quantity (positive)
    QString unit;
    PDFReal unitCost = 0.0;         ///< Unit cost (negative for a deduct alternate)
    PDFReal cost = 0.0;             ///< Cost of the line (negative for a deduct alternate)
    PDFReal unitPrice = 0.0;        ///< Unit price for the customer (5 decimals), multiplied by the quantity it is the amount in cents
    PDFReal amount = 0.0;           ///< Price of the line for the customer, in cents (negative for a deduct alternate)
    bool markupLine = false;        ///< Markup, tax, contingency or bond (lines at cost only)
    QString alternate;              ///< Name of the accepted alternate (empty = base bid)

    /// Unit price of the line for the customer
    PDFReal getUnitPrice() const { return unitPrice; }
};

/// Export of the bid of an estimate worksheet into accounting and project management
/// programs. The lines are the lines of the base bid and of the accepted alternates, their
/// amounts sum to the bid total (rounded to cents). The markups (category markups, tax,
/// overhead and profit, contingency, bond) are either spread into the prices of the lines
/// proportionally to their costs, or listed as separate lines after the lines at cost.
class PDF4QTLIBCORESHARED_EXPORT PDFAccountingExport
{
public:
    PDFAccountingExport() = delete;

    /// Lines of the bid
    static std::vector<PDFAccountingLine> createLines(const PDFWorksheetResult& result, const PDFAccountingExportSettings& settings);

    /// Name of the customer of the estimate (settings, client of the job, project)
    static QString getCustomer(const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings);

    /// Item name of the accounting program: no colons (sub-items of QuickBooks), tabs or
    /// line breaks, at most 31 characters, unique among \p usedNames (case insensitive)
    static QString makeItemName(const QString& text, QStringList& usedNames);

    /// Creates the file of the format of the settings
    static QByteArray createFile(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings);

    /// Writes the file of the format of the settings. An estimate with placeholder
    /// prices is refused (the list of the products and services is written).
    static bool writeFile(const QString& fileName, const PDFWorksheetResult& result, const PDFWorksheetJob& job,
                          const PDFAccountingExportSettings& settings, QString* errorMessage);

    static QString getFormatName(PDFAccountingFormat format);
    static QString getFormatDescription(PDFAccountingFormat format);
    static QString getFileFilter(PDFAccountingFormat format);
    static QString getFileSuffix(PDFAccountingFormat format);

    /// Cost type of Buildertrend (Labor, Material, Equipment, Subcontractor, Other)
    static QString getCostType(PDFCostCategory category);

    static QByteArray createIif(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings);
    static QByteArray createQuickBooksOnlineEstimate(const PDFWorksheetResult& result, const PDFWorksheetJob& job, const PDFAccountingExportSettings& settings);
    static QByteArray createQuickBooksOnlineItems(const PDFWorksheetResult& result, const PDFAccountingExportSettings& settings);
    static QByteArray createBuildertrend(const PDFWorksheetResult& result, const PDFAccountingExportSettings& settings);
};

}   // namespace pdf

#endif // PDFACCOUNTINGEXPORT_H
