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

#ifndef PDFREPORTTEMPLATE_H
#define PDFREPORTTEMPLATE_H

#include "pdfglobal.h"
#include "pdfestimate.h"
#include "pdfxlsxwriter.h"

#include <QDate>
#include <QJsonObject>
#include <QStringList>

#include <vector>

namespace pdf
{

/// What the report lists
enum class PDFReportKind
{
    Quantities,         ///< Rows of the takeoff summary (counts, lengths, areas)
    MaterialList,       ///< Totals of the cost items of the estimate
    LaborSummary,       ///< Hours and costs of the crews
    Estimate,           ///< Lines of the priced estimate with the tax and the markup
    LastKind
};

/// How the rows of the report are grouped
enum class PDFReportGrouping
{
    None,
    Sheet,              ///< Sheet of the markups
    Space,              ///< Space (named area) of the markups
    Layer,              ///< Markup layer
    TakeoffFolder,      ///< Folder of the takeoff item ("Site Lighting/Poles")
    Property,           ///< Value of a property of the takeoff item or of a custom column (Phase, Building)
    Category,           ///< Cost category of the cost item (material list and estimate)
    LastGrouping
};

/// Kind of the values of a column of the report
enum class PDFReportValueType
{
    Text,
    Number,
    Integer,
    Currency
};

/// Column, which can be shown in a report of a kind
struct PDF4QTLIBCORESHARED_EXPORT PDFReportColumn
{
    QString id;                 ///< Stable key stored in the templates ("item", "quantity", ...)
    QString title;              ///< Translated title
    PDFReportValueType type = PDFReportValueType::Text;
    bool summed = false;        ///< The column has subtotals and a total
    qreal weight = 1.0;         ///< Relative width of the column in the PDF report

    bool isNumeric() const { return type != PDFReportValueType::Text; }
};

/// Company shown in the header of all reports
struct PDF4QTLIBCORESHARED_EXPORT PDFReportCompany
{
    QString name;
    QString address;            ///< Address, phone, license number (more lines)
    QByteArray logo;            ///< Image data of the logo (PNG, JPEG), empty = no logo

    bool operator==(const PDFReportCompany&) const = default;

    QJsonObject toJson() const;
    static PDFReportCompany fromJson(const QJsonObject& object);
};

/// Job shown in the header of the report
struct PDF4QTLIBCORESHARED_EXPORT PDFReportJob
{
    QString name;
    QString number;
    QString client;
    QString location;
    QString preparedBy;
    QString notes;
    QDate date;                 ///< Date of the report (not stored, invalid = today)

    bool operator==(const PDFReportJob&) const = default;

    /// Returns the fields of the job with their translated titles (only filled fields)
    std::vector<std::pair<QString, QString>> getFields() const;

    QJsonObject toJson() const;
    static PDFReportJob fromJson(const QJsonObject& object);
};

/// Template of a report: what is listed, how it is grouped and which columns are shown
struct PDF4QTLIBCORESHARED_EXPORT PDFReportTemplate
{
    QString id;
    QString name;               ///< Name of the template in the list
    QString title;              ///< Title printed on the report (empty = name)
    PDFReportKind kind = PDFReportKind::Quantities;
    PDFReportGrouping grouping = PDFReportGrouping::None;
    QString groupProperty;      ///< Name of the property of PDFReportGrouping::Property
    QStringList columns;        ///< Ids of the shown columns in their order (empty = default columns)
    bool subtotals = true;      ///< Subtotals of the groups
    bool landscape = true;      ///< Orientation of the pages of the PDF report

    bool operator==(const PDFReportTemplate&) const = default;

    /// Returns the title printed on the report
    QString getTitle() const { return title.isEmpty() ? name : title; }

    QJsonObject toJson() const;
    static PDFReportTemplate fromJson(const QJsonObject& object);
};

/// Templates of the user with the company of the header and the last job,
/// stored next to the price library (report-templates.json)
struct PDF4QTLIBCORESHARED_EXPORT PDFReportTemplateLibrary
{
    std::vector<PDFReportTemplate> templates;
    PDFReportCompany company;
    PDFReportJob job;           ///< Job of the last report

    bool operator==(const PDFReportTemplateLibrary&) const = default;

    /// Returns the template with the id, or nullptr
    const PDFReportTemplate* findTemplate(const QString& id) const;

    QByteArray toJson() const;
    static PDFReportTemplateLibrary fromJson(const QByteArray& data, bool* ok = nullptr);

    /// Returns the path of the file of the templates of the user (next to the price library)
    static QString getDefaultFileName();

    /// Loads the library (empty file name means the default file). Without the
    /// file the library has the built-in templates.
    static PDFReportTemplateLibrary load(const QString& fileName = QString());

    /// Saves the library (empty file name means the default file)
    static bool save(const PDFReportTemplateLibrary& library, const QString& fileName = QString());

    /// Returns the built-in templates (material list by category, labor summary,
    /// quantities by sheet, by space and by phase, estimate)
    static std::vector<PDFReportTemplate> createBuiltInTemplates();
};

/// Cell of a row of the report
struct PDF4QTLIBCORESHARED_EXPORT PDFReportCell
{
    QString text;               ///< Text of a text column (numbers are formatted from the value)
    PDFReal value = qQNaN();    ///< Value of a numeric column, NaN = empty cell

    bool hasValue() const { return !std::isnan(value); }

    static PDFReportCell createText(QString text) { return PDFReportCell{ std::move(text), qQNaN() }; }
    static PDFReportCell createValue(PDFReal value) { return PDFReportCell{ QString(), value }; }
};

using PDFReportRow = std::vector<PDFReportCell>;

/// Group of the rows of the report
struct PDF4QTLIBCORESHARED_EXPORT PDFReportGroup
{
    QString name;               ///< Name of the group (empty, if the report is not grouped)
    std::vector<PDFReportRow> rows;
    std::vector<PDFReal> subtotals;     ///< Subtotals of the columns (NaN for the columns, which are not summed)
};

/// Report created from a template, ready to be written as PDF, XLSX or CSV
struct PDF4QTLIBCORESHARED_EXPORT PDFReport
{
    QString title;
    PDFReportCompany company;
    PDFReportJob job;
    QString documentTitle;      ///< Name of the drawing set
    bool landscape = true;
    bool subtotals = true;
    QString groupingTitle;      ///< Title of the grouping (Sheet, Space, Phase), empty = not grouped
    std::vector<PDFReportColumn> columns;
    std::vector<PDFReportGroup> groups;
    std::vector<PDFReal> totals;        ///< Totals of the columns (NaN for the columns, which are not summed)
    std::vector<std::pair<QString, PDFReal>> summaryLines;  ///< Lines after the total row (tax, markup and total of the estimate)
    QStringList notes;          ///< Notes (takeoff rows without a price)

    bool isGrouped() const { return !groupingTitle.isEmpty(); }
    bool hasTotals() const;

    /// Returns the label of the row of the totals (Subtotal, when the summary lines follow)
    QString getTotalLabel() const;
    size_t getRowCount() const;
};

class PDF4QTLIBCORESHARED_EXPORT PDFReportGenerator
{
public:
    PDFReportGenerator() = delete;

    /// Returns the columns, which a report of the kind can show
    static std::vector<PDFReportColumn> getAvailableColumns(PDFReportKind kind);

    /// Returns the ids of the columns shown by default
    static QStringList getDefaultColumns(PDFReportKind kind);

    /// Returns the groupings of the kind
    static std::vector<PDFReportGrouping> getAvailableGroupings(PDFReportKind kind);

    /// Returns the translated name of the kind / grouping
    static QString getKindName(PDFReportKind kind);
    static QString getGroupingName(PDFReportGrouping grouping);

    /// Keys of the kinds and groupings stored in the templates
    static QString getKindKey(PDFReportKind kind);
    static PDFReportKind getKindFromKey(const QString& key);
    static QString getGroupingKey(PDFReportGrouping grouping);
    static PDFReportGrouping getGroupingFromKey(const QString& key);

    /// Returns the value of the property of the markup used by the grouping by a property:
    /// own value of the markup, property of its takeoff item (not a formula), or the
    /// text of a custom column of the name (case and spaces ignored). Empty, if none.
    static QString getPropertyValue(const PDFMarkupsListItem& item, const QString& property);

    /// Creates the report
    /// \param reportTemplate Template
    /// \param company Company of the header
    /// \param job Job of the header
    /// \param markups Markups of the takeoff (filtered markups list)
    /// \param library Price library (for the material list, labor summary and estimate)
    /// \param documentTitle Name of the drawing set
    static PDFReport create(const PDFReportTemplate& reportTemplate,
                            const PDFReportCompany& company,
                            const PDFReportJob& job,
                            const PDFMarkupsListItems& markups,
                            const PDFEstimateLibrary& library,
                            const QString& documentTitle);

    /// Returns the text of the cell in the column
    static QString formatCell(const PDFReportCell& cell, const PDFReportColumn& column);

    /// Returns the text of a value in the column
    static QString formatValue(PDFReal value, const PDFReportColumn& column);

    /// Creates the table of the report (header, group rows, rows, subtotals, total, summary lines)
    static std::vector<QStringList> createTable(const PDFReport& report);

    /// Creates the workbook of the report: header of the company and of the job,
    /// the table with the groups, subtotals and the total as formulas
    static PDFXlsxWorkbook createWorkbook(const PDFReport& report);

    /// Writes the PDF report (logo, company, job, table on more pages with the
    /// repeated header and the page numbers)
    static bool writePdf(const QString& fileName, const PDFReport& report, QString* errorMessage);

    /// Writes the report to a file: PDF (.pdf), Excel (.xlsx) or CSV (other)
    static bool writeFile(const QString& fileName, const PDFReport& report, QString* errorMessage);
};

}   // namespace pdf

#endif // PDFREPORTTEMPLATE_H
