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

#include "pdfreporttemplate.h"
#include "pdfreportdialog.h"
#include "pdfdocumentreader.h"
#include "pdfmarkupcolumns.h"

#include <QtTest>
#include <QBuffer>
#include <QLabel>
#include <QComboBox>
#include <QPushButton>
#include <QLineEdit>
#include <QListWidget>
#include <QTableWidget>
#include <QTemporaryDir>

using namespace pdf;

class ReportTemplateTest : public QObject
{
    Q_OBJECT

public:
    static void initMain()
    {
        if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        {
            qputenv("QT_QPA_PLATFORM", "offscreen");
        }
    }

private slots:
    void initTestCase();
    void jsonRoundTrip();
    void builtInTemplates();
    void columns();
    void quantitiesBySheet();
    void quantitiesByPhase();
    void materialByCategory();
    void materialBySheet();
    void laborSummary();
    void estimate();
    void table();
    void workbook();
    void pdf();
    void csv();
    void dialog();

private:
    static PDFEstimateLibrary createLibrary();
    static PDFMarkupsListItems createMarkups();
    static PDFMarkupsListItem createCount(int pageIndex, const QString& sheet, const QString& type, const QString& phase);
    static PDFReportTemplate createTemplate(PDFReportKind kind, PDFReportGrouping grouping, const QString& property = QString());
    static PDFReport createReport(const PDFReportTemplate& reportTemplate, const PDFEstimateLibrary& library = createLibrary());
    static QByteArray createLogo();

    QTemporaryDir m_temporaryDirectory;
};

void ReportTemplateTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QLocale::setDefault(QLocale::c());
    QStandardPaths::setTestModeEnabled(true);
}

PDFEstimateLibrary ReportTemplateTest::createLibrary()
{
    PDFEstimateLibrary library;
    library.items = { PDFCostItem{ "fixture", "LED area light", PDFCostCategory::Material, "ea", 650.0 },
                      PDFCostItem{ "pole", "Pole, 20 ft", PDFCostCategory::Material, "ea", 900.0 },
                      PDFCostItem{ "labor", "Electrician", PDFCostCategory::Labor, "hr", 100.0 },
                      PDFCostItem{ "conduit", "PVC conduit, 1 in", PDFCostCategory::Material, "ft", 1.5 },
                      PDFCostItem{ "wire", "THHN #10", PDFCostCategory::Material, "ft", 0.25 },
                      PDFCostItem{ "trencher", "Trencher", PDFCostCategory::Equipment, "ft", 2.0 } };
    library.assemblies = { PDFAssembly{ "a1", "A1", PDFAssemblyBasis::Count, QString(), { { "fixture", 1.0 }, { "pole", 1.0 }, { "labor", 3.0 } } },
                           PDFAssembly{ "trench", "Trench", PDFAssemblyBasis::Length, "ft", { { "conduit", 1.0 }, { "wire", 3.0 }, { "trencher", 1.0 } } } };
    return library;
}

PDFMarkupsListItem ReportTemplateTest::createCount(int pageIndex, const QString& sheet, const QString& type, const QString& phase)
{
    PDFMarkupsListItem item;
    item.pageIndex = pageIndex;
    item.sheet = sheet;
    item.kind = PDFMarkupKind::Count;
    item.subject = type;
    item.takeoffItemPath = QString("Site Lighting/Poles/%1").arg(type);
    if (!phase.isEmpty())
    {
        item.takeoffInputs.push_back(PDFTakeoffProperty{ "Phase", phase, QString() });
    }
    return item;
}

PDFMarkupsListItems ReportTemplateTest::createMarkups()
{
    // Sheet E-1 (first page): two A1 of phase 1; sheet E-2: one A1 of phase 2
    // and 100 ft of trench without a phase. The sheet E-2 is listed first.
    PDFMarkupsListItems markups;
    markups.push_back(createCount(1, "E-2", "A1", "2"));

    PDFMarkupsListItem trench;
    trench.pageIndex = 1;
    trench.sheet = "E-2";
    trench.kind = PDFMarkupKind::Length;
    trench.subject = "Trench";
    trench.length = 100.0;
    trench.lengthUnit = "ft";
    trench.layer = "Site";
    markups.push_back(trench);

    markups.push_back(createCount(0, "E-1", "A1", "1"));
    markups.push_back(createCount(0, "E-1", "A1", "1"));
    return markups;
}

PDFReportTemplate ReportTemplateTest::createTemplate(PDFReportKind kind, PDFReportGrouping grouping, const QString& property)
{
    PDFReportTemplate reportTemplate;
    reportTemplate.id = "test";
    reportTemplate.name = "Test Report";
    reportTemplate.kind = kind;
    reportTemplate.grouping = grouping;
    reportTemplate.groupProperty = property;
    reportTemplate.columns = PDFReportGenerator::getDefaultColumns(kind);
    return reportTemplate;
}

PDFReport ReportTemplateTest::createReport(const PDFReportTemplate& reportTemplate, const PDFEstimateLibrary& library)
{
    PDFReportCompany company;
    company.name = "Innovative Site Lighting";
    company.address = "12 Main Street\nSpringfield";
    PDFReportJob job;
    job.name = "Millersville Apartments";
    job.number = "24-117";
    job.date = QDate(2026, 12, 15);
    return PDFReportGenerator::create(reportTemplate, company, job, createMarkups(), library, "Lighting Plans");
}

QByteArray ReportTemplateTest::createLogo()
{
    QImage image(120, 40, QImage::Format_RGB32);
    image.fill(QColor(20, 90, 160));
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

void ReportTemplateTest::jsonRoundTrip()
{
    PDFReportTemplateLibrary library;
    library.templates = PDFReportTemplateLibrary::createBuiltInTemplates();
    PDFReportTemplate custom = createTemplate(PDFReportKind::Estimate, PDFReportGrouping::Property, "Building");
    custom.id = "custom";
    custom.title = "Bid Breakdown";
    custom.columns = QStringList{ "total", "takeoffItem" };
    custom.subtotals = false;
    custom.landscape = false;
    library.templates.push_back(custom);
    library.company.name = "ISL";
    library.company.address = "Line 1\nLine 2";
    library.company.logo = createLogo();
    library.job.name = "Job";
    library.job.number = "42";
    library.job.client = "Client";
    library.job.location = "Lancaster, PA";
    library.job.preparedBy = "Estimator";
    library.job.notes = "Notes";

    bool ok = false;
    const PDFReportTemplateLibrary readLibrary = PDFReportTemplateLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(readLibrary, library);

    // Invalid entries are skipped, unknown grouping of a kind falls back to none
    const QByteArray data = R"({"templates":[{"id":"a","name":"A","kind":"quantities","grouping":"category"},
                                             {"id":"a","name":"Duplicate"},
                                             {"name":"No id"},
                                             {"id":"b","kind":"labor"},
                                             42]})";
    const PDFReportTemplateLibrary partial = PDFReportTemplateLibrary::fromJson(data, &ok);
    QVERIFY(ok);
    QCOMPARE(partial.templates.size(), size_t(1));
    QCOMPARE(partial.templates.front().grouping, PDFReportGrouping::None);

    PDFReportTemplateLibrary::fromJson("garbage", &ok);
    QVERIFY(!ok);

    // Save and load
    const QString fileName = m_temporaryDirectory.filePath("templates.json");
    QVERIFY(PDFReportTemplateLibrary::save(library, fileName));
    QCOMPARE(PDFReportTemplateLibrary::load(fileName), library);
}

void ReportTemplateTest::builtInTemplates()
{
    const PDFReportTemplateLibrary library = PDFReportTemplateLibrary::load(m_temporaryDirectory.filePath("missing.json"));
    QCOMPARE(library.templates.size(), size_t(6));
    QVERIFY(library.findTemplate("material-by-category"));
    QVERIFY(library.findTemplate("labor-summary"));
    QVERIFY(library.findTemplate("quantities-by-sheet"));
    QVERIFY(library.findTemplate("quantities-by-space"));
    QVERIFY(library.findTemplate("estimate"));

    const PDFReportTemplate* phase = library.findTemplate("quantities-by-phase");
    QVERIFY(phase);
    QCOMPARE(phase->grouping, PDFReportGrouping::Property);
    QCOMPARE(phase->groupProperty, QString("Phase"));

    for (const PDFReportTemplate& reportTemplate : library.templates)
    {
        // Each built-in template creates a report
        const PDFReport report = createReport(reportTemplate);
        QVERIFY(!report.columns.empty());
        QVERIFY(report.getRowCount() > 0);
    }
}

void ReportTemplateTest::columns()
{
    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::MaterialList, PDFReportGrouping::None);
    reportTemplate.columns = QStringList{ "total", "unknown", "item", "total" };
    PDFReport report = createReport(reportTemplate);
    QCOMPARE(report.columns.size(), size_t(2));
    QCOMPARE(report.columns[0].id, QString("total"));
    QCOMPARE(report.columns[1].id, QString("item"));
    QCOMPARE(report.groups.front().rows.front().size(), size_t(2));

    // Without columns, the default columns
    reportTemplate.columns.clear();
    report = createReport(reportTemplate);
    QCOMPARE(report.columns.size(), size_t(PDFReportGenerator::getDefaultColumns(PDFReportKind::MaterialList).size()));

    // Every default column is available
    for (int i = 0; i < int(PDFReportKind::LastKind); ++i)
    {
        const std::vector<PDFReportColumn> available = PDFReportGenerator::getAvailableColumns(PDFReportKind(i));
        for (const QString& id : PDFReportGenerator::getDefaultColumns(PDFReportKind(i)))
        {
            QVERIFY(std::any_of(available.cbegin(), available.cend(), [&id](const PDFReportColumn& column) { return column.id == id; }));
        }
        QCOMPARE(PDFReportGenerator::getKindFromKey(PDFReportGenerator::getKindKey(PDFReportKind(i))), PDFReportKind(i));
    }
    for (int i = 0; i < int(PDFReportGrouping::LastGrouping); ++i)
    {
        QCOMPARE(PDFReportGenerator::getGroupingFromKey(PDFReportGenerator::getGroupingKey(PDFReportGrouping(i))), PDFReportGrouping(i));
    }
}

void ReportTemplateTest::quantitiesBySheet()
{
    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::Quantities, PDFReportGrouping::Sheet);
    reportTemplate.columns = QStringList{ "item", "folder", "count", "length", "lengthUnit" };
    const PDFReport report = createReport(reportTemplate);

    QCOMPARE(report.groupingTitle, QString("Sheet"));
    QVERIFY(!report.hasTotals());
    QCOMPARE(report.groups.size(), size_t(2));

    // Sheets in the order of the pages
    QCOMPARE(report.groups[0].name, QString("E-1"));
    QCOMPARE(report.groups[0].rows.size(), size_t(1));
    QCOMPARE(report.groups[0].rows[0][0].text, QString("A1"));
    QCOMPARE(report.groups[0].rows[0][1].text, QString("Site Lighting/Poles"));
    QCOMPARE(report.groups[0].rows[0][2].value, 2.0);

    QCOMPARE(report.groups[1].name, QString("E-2"));
    QCOMPARE(report.groups[1].rows.size(), size_t(2));
    const auto trench = std::find_if(report.groups[1].rows.cbegin(), report.groups[1].rows.cend(), [](const PDFReportRow& row) { return row[0].text == "Trench"; });
    QVERIFY(trench != report.groups[1].rows.cend());
    QCOMPARE((*trench)[3].value, 100.0);
    QCOMPARE((*trench)[4].text, QString("ft"));
    QVERIFY(!(*trench)[1].hasValue());

    // Layers: markups without a layer are the last group
    const PDFReport byLayer = createReport(createTemplate(PDFReportKind::Quantities, PDFReportGrouping::Layer));
    QCOMPARE(byLayer.groups.size(), size_t(2));
    QCOMPARE(byLayer.groups[0].name, QString("Site"));
    QCOMPARE(byLayer.groups[1].name, QString("No layer"));

    // Takeoff folders
    const PDFReport byFolder = createReport(createTemplate(PDFReportKind::Quantities, PDFReportGrouping::TakeoffFolder));
    QCOMPARE(byFolder.groups.size(), size_t(2));
    QCOMPARE(byFolder.groups[0].name, QString("Site Lighting/Poles"));
    QCOMPARE(byFolder.groups[0].rows.front()[1].value, 3.0);
    QCOMPARE(byFolder.groups[1].name, QString("No folder"));
}

void ReportTemplateTest::quantitiesByPhase()
{
    const PDFReport report = createReport(createTemplate(PDFReportKind::Quantities, PDFReportGrouping::Property, "phase"));
    QCOMPARE(report.groupingTitle, QString("phase"));
    QCOMPARE(report.groups.size(), size_t(3));
    QCOMPARE(report.groups[0].name, QString("1"));
    QCOMPARE(report.groups[0].rows.front()[1].value, 2.0);
    QCOMPARE(report.groups[1].name, QString("2"));
    QCOMPARE(report.groups[1].rows.front()[1].value, 1.0);
    QCOMPARE(report.groups[2].name, QString("No phase"));
    QCOMPARE(report.groups[2].rows.front()[0].text, QString("Trench"));

    // Property of the takeoff item, own value of the markup wins, formulas are no group
    PDFMarkupsListItem item = createCount(0, "E-1", "A1", QString());
    item.takeoffProperties.push_back(PDFTakeoffProperty{ "Phase", "3", QString() });
    QCOMPARE(PDFReportGenerator::getPropertyValue(item, "Phase"), QString("3"));
    QCOMPARE(PDFReportGenerator::getPropertyValue(item, " PHASE "), QString("3"));
    item.takeoffInputs.push_back(PDFTakeoffProperty{ "Phase", "4", QString() });
    QCOMPARE(PDFReportGenerator::getPropertyValue(item, "Phase"), QString("4"));
    item.takeoffInputs.clear();
    item.takeoffProperties.front().value = "=Qty * 2";
    QCOMPARE(PDFReportGenerator::getPropertyValue(item, "Phase"), QString());

    // Custom column of the markups list
    PDFMarkupColumn column;
    column.id = "C1";
    column.name = "Building";
    item.columns = std::make_shared<const std::vector<PDFMarkupColumn>>(std::vector<PDFMarkupColumn>{ column });
    PDFMarkupColumnValue value;
    value.text = "B";
    item.columnValues.push_back(value);
    QCOMPARE(PDFReportGenerator::getPropertyValue(item, "building"), QString("B"));

    // Grouping by a property without a name is no grouping
    const PDFReport noProperty = createReport(createTemplate(PDFReportKind::Quantities, PDFReportGrouping::Property, " "));
    QVERIFY(!noProperty.isGrouped());
    QCOMPARE(noProperty.groups.size(), size_t(1));
}

void ReportTemplateTest::materialByCategory()
{
    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::MaterialList, PDFReportGrouping::Category);
    reportTemplate.columns = QStringList{ "item", "quantity", "unitCost", "total" };
    const PDFReport report = createReport(reportTemplate);

    QVERIFY(report.hasTotals());
    QCOMPARE(report.groups.size(), size_t(3));
    QCOMPARE(report.groups[0].name, QString("Material"));
    QCOMPARE(report.groups[0].rows.size(), size_t(4));
    QCOMPARE(report.groups[0].subtotals[3], 3 * 650.0 + 3 * 900.0 + 150.0 + 75.0);
    QVERIFY(std::isnan(report.groups[0].subtotals[1]));
    QCOMPARE(report.groups[1].name, QString("Labor"));
    QCOMPARE(report.groups[1].subtotals[3], 900.0);
    QCOMPARE(report.groups[2].name, QString("Equipment"));
    QCOMPARE(report.groups[2].subtotals[3], 200.0);
    QCOMPARE(report.totals[3], 5975.0);
    QVERIFY(report.summaryLines.empty());
    QVERIFY(report.notes.isEmpty());

    const auto pole = std::find_if(report.groups[0].rows.cbegin(), report.groups[0].rows.cend(), [](const PDFReportRow& row) { return row[0].text == "Pole, 20 ft"; });
    QVERIFY(pole != report.groups[0].rows.cend());
    QCOMPARE((*pole)[1].value, 3.0);
    QCOMPARE((*pole)[2].value, 900.0);

    // Takeoff without a price is noted
    PDFEstimateLibrary library = createLibrary();
    library.assemblies.pop_back();
    const PDFReport unpriced = createReport(reportTemplate, library);
    QCOMPARE(unpriced.notes.size(), 1);
    QCOMPARE(unpriced.totals[3], 5550.0);
}

void ReportTemplateTest::materialBySheet()
{
    const PDFReport report = createReport(createTemplate(PDFReportKind::MaterialList, PDFReportGrouping::Sheet));
    QCOMPARE(report.groups.size(), size_t(2));
    const int totalColumn = 4;
    QCOMPARE(report.columns[totalColumn].id, QString("total"));
    QCOMPARE(report.groups[0].name, QString("E-1"));
    QCOMPARE(report.groups[0].subtotals[totalColumn], 3700.0);
    QCOMPARE(report.groups[1].name, QString("E-2"));
    QCOMPARE(report.groups[1].subtotals[totalColumn], 2275.0);
    QCOMPARE(report.totals[totalColumn], 5975.0);
}

void ReportTemplateTest::laborSummary()
{
    const PDFReport report = createReport(createTemplate(PDFReportKind::LaborSummary, PDFReportGrouping::None));
    QVERIFY(!report.isGrouped());
    QCOMPARE(report.groups.size(), size_t(1));
    QCOMPARE(report.groups[0].rows.size(), size_t(1));
    QCOMPARE(report.groups[0].rows[0][0].text, QString("Electrician"));
    QCOMPARE(report.groups[0].rows[0][1].value, 9.0);
    QCOMPARE(report.totals[1], 9.0);
    QCOMPARE(report.totals[3], 900.0);

    // By space: the labor of the markups in each space
    PDFReportTemplate bySpace = createTemplate(PDFReportKind::LaborSummary, PDFReportGrouping::Space);
    PDFMarkupsListItems markups = createMarkups();
    markups[2].space = "Lot 2";
    markups[3].space = "Lot 10";
    const PDFReport spaceReport = PDFReportGenerator::create(bySpace, PDFReportCompany(), PDFReportJob(), markups, createLibrary(), QString());
    QCOMPARE(spaceReport.groups.size(), size_t(3));
    QCOMPARE(spaceReport.groups[0].name, QString("Lot 2"));
    QCOMPARE(spaceReport.groups[1].name, QString("Lot 10"));
    QCOMPARE(spaceReport.groups[0].subtotals[1], 3.0);
    QCOMPARE(spaceReport.groups[2].subtotals[1], 3.0);
    QCOMPARE(spaceReport.totals[1], 9.0);
    QVERIFY(spaceReport.job.date.isValid());
}

void ReportTemplateTest::estimate()
{
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 10.0;
    library.markupPercent = 20.0;

    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::Estimate, PDFReportGrouping::None);
    reportTemplate.columns << "laborHours";
    const PDFReport report = createReport(reportTemplate, library);
    const PDFEstimate estimate = PDFEstimator::calculate(library, createMarkups());

    QCOMPARE(report.getRowCount(), estimate.lines.size());
    QCOMPARE(report.totals[7], estimate.subtotal);
    QCOMPARE(report.totals[8], 9.0);
    QCOMPARE(report.getTotalLabel(), QString("Subtotal"));
    QCOMPARE(report.summaryLines.size(), size_t(3));
    QCOMPARE(report.summaryLines[0].second, estimate.tax);
    QCOMPARE(report.summaryLines[1].second, estimate.markup);
    QCOMPARE(report.summaryLines[2].second, estimate.total);
    QCOMPARE(estimate.total, (5975.0 + 487.5) * 1.2);

    // By category, the lines without a price are the last
    library.assemblies.pop_back();
    const PDFReport byCategory = createReport(createTemplate(PDFReportKind::Estimate, PDFReportGrouping::Category), library);
    QCOMPARE(byCategory.groups.back().name, QString("Not priced"));
    QCOMPARE(byCategory.groups.back().rows.front()[0].text, QString("Trench"));
}

void ReportTemplateTest::table()
{
    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::MaterialList, PDFReportGrouping::Sheet);
    reportTemplate.columns = QStringList{ "item", "total" };
    PDFReport report = createReport(reportTemplate);
    std::vector<QStringList> table = PDFReportGenerator::createTable(report);

    QCOMPARE(table.front(), QStringList({ "Item", "Total" }));
    QCOMPARE(table[1], QStringList({ "Sheet: E-1" }));
    QVERIFY(std::find(table.cbegin(), table.cend(), QStringList({ "Subtotal - E-1", PDFEstimator::formatCurrency(3700.0) })) != table.cend());
    QCOMPARE(table.back(), QStringList({ "Total", PDFEstimator::formatCurrency(5975.0) }));

    // Without subtotals
    reportTemplate.subtotals = false;
    report = createReport(reportTemplate);
    table = PDFReportGenerator::createTable(report);
    QVERIFY(std::none_of(table.cbegin(), table.cend(), [](const QStringList& row) { return row.value(0).startsWith("Subtotal"); }));
    QCOMPARE(table.back().value(0), QString("Total"));

    // Summary lines of the estimate in the column of the total
    report = createReport(createTemplate(PDFReportKind::Estimate, PDFReportGrouping::None));
    table = PDFReportGenerator::createTable(report);
    QCOMPARE(table.back().value(0), QString("Total"));
    QCOMPARE(table.back().value(7), PDFEstimator::formatCurrency(5975.0));
}

void ReportTemplateTest::workbook()
{
    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::MaterialList, PDFReportGrouping::Sheet);
    reportTemplate.columns = QStringList{ "item", "quantity", "total" };
    const PDFXlsxWorkbook workbook = PDFReportGenerator::createWorkbook(createReport(reportTemplate));

    QCOMPARE(workbook.getSheets().size(), size_t(1));
    const PDFXlsxWorkbook::Sheet& sheet = workbook.getSheets().front();
    QCOMPARE(sheet.name, QString("Test Report"));

    // Header of the company and of the job
    QCOMPARE(sheet.rows[0][0].text, QString("Innovative Site Lighting"));
    QCOMPARE(sheet.rows[1][0].text, QString("12 Main Street"));
    bool hasJob = false;
    for (const PDFXlsxWorkbook::Row& row : sheet.rows)
    {
        hasJob = hasJob || (row.size() == 2 && row[0].text == "Job No." && row[1].text == "24-117");
    }
    QVERIFY(hasJob);

    // Header of the table is frozen
    const PDFXlsxWorkbook::Row& header = sheet.rows[sheet.frozenRows - 1];
    QCOMPARE(header[0].text, QString("Item"));
    QCOMPARE(header[2].text, QString("Total"));

    // Subtotals and the total are SUBTOTAL formulas with cached values
    std::vector<const PDFXlsxWorkbook::Row*> totalRows;
    for (const PDFXlsxWorkbook::Row& row : sheet.rows)
    {
        if (row.size() == 3 && row[2].type == PDFXlsxWorkbook::Cell::Type::Formula)
        {
            totalRows.push_back(&row);
        }
    }
    QCOMPARE(totalRows.size(), size_t(3));
    QCOMPARE(totalRows[0]->at(2).value, 3700.0);
    QVERIFY(totalRows[0]->at(2).text.startsWith("SUBTOTAL(9,C"));
    QCOMPARE(totalRows[2]->at(0).text, QString("Total"));
    QCOMPARE(totalRows[2]->at(2).value, 5975.0);
    QCOMPARE(totalRows[2]->at(2).text, QString("SUBTOTAL(9,C%1:C%2)").arg(sheet.frozenRows + 1).arg(sheet.rows.size() - 1));

    // Quantities are numbers
    QCOMPARE(sheet.rows[sheet.frozenRows + 1][1].type, PDFXlsxWorkbook::Cell::Type::Number);

    // Estimate: summary lines, the total is the sum of the lines above it
    PDFEstimateLibrary library = createLibrary();
    library.materialTaxPercent = 10.0;
    const PDFXlsxWorkbook estimateWorkbook = PDFReportGenerator::createWorkbook(createReport(createTemplate(PDFReportKind::Estimate, PDFReportGrouping::None), library));
    const PDFXlsxWorkbook::Row& last = estimateWorkbook.getSheets().front().rows.back();
    QCOMPARE(last.front().text, QString("Total"));
    QCOMPARE(last.back().type, PDFXlsxWorkbook::Cell::Type::Formula);
    QCOMPARE(last.back().value, 5975.0 + 487.5);
    QVERIFY(last.back().text.startsWith("H"));
    QVERIFY(last.back().text.contains("+SUM(H"));

    // Without the column Total there is nothing to sum (not the labor hours), the total is a number
    PDFReportTemplate templateWithoutTotal = createTemplate(PDFReportKind::Estimate, PDFReportGrouping::None);
    templateWithoutTotal.columns = QStringList{ "item", "laborHours" };
    const PDFXlsxWorkbook workbookWithoutTotal = PDFReportGenerator::createWorkbook(createReport(templateWithoutTotal, library));
    const PDFXlsxWorkbook::Row& lastWithoutTotal = workbookWithoutTotal.getSheets().front().rows.back();
    QCOMPARE(lastWithoutTotal.front().text, QString("Total"));
    QCOMPARE(lastWithoutTotal.back().type, PDFXlsxWorkbook::Cell::Type::Number);
    QCOMPARE(lastWithoutTotal.back().value, 5975.0 + 487.5);

    // The file is a valid package
    const QString fileName = m_temporaryDirectory.filePath("report.xlsx");
    QString errorMessage;
    QVERIFY2(PDFReportGenerator::writeFile(fileName, createReport(reportTemplate), &errorMessage), qPrintable(errorMessage));
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QVERIFY(file.read(2) == "PK");
}

void ReportTemplateTest::pdf()
{
    auto readPageCount = [](const QString& fileName, bool* landscape)
    {
        PDFDocumentReader reader(nullptr, [](bool*) { return QString(); }, true, false);
        const PDFDocument document = reader.readFromFile(fileName);
        if (reader.getReadingResult() != PDFDocumentReader::Result::OK)
        {
            return -1;
        }
        const PDFPage* page = document.getCatalog()->getPage(0);
        *landscape = page->getMediaBox().width() > page->getMediaBox().height();
        return int(document.getCatalog()->getPageCount());
    };

    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::MaterialList, PDFReportGrouping::Category);
    reportTemplate.landscape = false;
    PDFReport report = createReport(reportTemplate);
    report.company.logo = createLogo();

    const QString fileName = m_temporaryDirectory.filePath("report.pdf");
    QString errorMessage;
    QVERIFY2(PDFReportGenerator::writeFile(fileName, report, &errorMessage), qPrintable(errorMessage));
    bool landscape = true;
    QCOMPARE(readPageCount(fileName, &landscape), 1);
    QVERIFY(!landscape);

    // A long report continues on more pages
    PDFMarkupsListItems markups;
    for (int i = 0; i < 150; ++i)
    {
        markups.push_back(createCount(i / 10, QString("E-%1").arg(i / 10 + 1), QString("T%1").arg(i), QString()));
    }
    reportTemplate = createTemplate(PDFReportKind::Quantities, PDFReportGrouping::Sheet);
    report = PDFReportGenerator::create(reportTemplate, PDFReportCompany(), PDFReportJob(), markups, createLibrary(), QString());
    QCOMPARE(report.getRowCount(), size_t(150));
    const QString longFileName = m_temporaryDirectory.filePath("long.pdf");
    QVERIFY2(PDFReportGenerator::writePdf(longFileName, report, &errorMessage), qPrintable(errorMessage));
    QVERIFY(readPageCount(longFileName, &landscape) > 2);
    QVERIFY(landscape);

    // A file, which can't be written
    QVERIFY(!PDFReportGenerator::writePdf(m_temporaryDirectory.filePath("missing/report.pdf"), report, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void ReportTemplateTest::csv()
{
    PDFReportTemplate reportTemplate = createTemplate(PDFReportKind::LaborSummary, PDFReportGrouping::None);
    const QString fileName = m_temporaryDirectory.filePath("labor.csv");
    QString errorMessage;
    QVERIFY2(PDFReportGenerator::writeFile(fileName, createReport(reportTemplate), &errorMessage), qPrintable(errorMessage));

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QByteArray data = file.readAll();
    QVERIFY(data.startsWith("\xEF\xBB\xBF"));
    const QString text = QString::fromUtf8(data);
    QVERIFY(text.contains("Crew / Labor Item,Hours,Rate,Total"));
    QVERIFY(text.contains("Electrician,9,"));
}

void ReportTemplateTest::dialog()
{
    const QString libraryFileName = m_temporaryDirectory.filePath("dialog-templates.json");
    QFile::remove(libraryFileName);

    {
        pdfviewer::PDFReportDialog dialog(createMarkups(), createLibrary(), "Lighting Plans", libraryFileName, nullptr);
        QCOMPARE(dialog.getLibrary().templates.size(), size_t(6));
        QVERIFY(dialog.getCurrentTemplate());

        // Job name defaults to the title of the document
        QLineEdit* jobNameEdit = dialog.findChild<QLineEdit*>("reportJobNameEdit");
        QVERIFY(jobNameEdit);
        QCOMPARE(jobNameEdit->text(), QString("Lighting Plans"));

        // What the reports leave out is a note of the reports
        QVERIFY(!dialog.findChild<QLabel*>("reportNoticeLabel")->isVisibleTo(&dialog));
        dialog.setNotice("Without the job details.", false);
        QVERIFY(dialog.findChild<QLabel*>("reportNoticeLabel")->isVisibleTo(&dialog));
        QVERIFY(dialog.createReport().notes.contains("Without the job details."));
        dialog.setNotice("Without the job details.", true);
        QCOMPARE(dialog.createReport().notes.contains("Without the job details."), dialog.getCurrentTemplate()->kind == PDFReportKind::Estimate);
        dialog.setNotice(QString(), false);
        QVERIFY(!dialog.createReport().notes.contains("Without the job details."));

        // Preview of the material list by category
        dialog.selectTemplate("material-by-category");
        QTableWidget* preview = dialog.findChild<QTableWidget*>("reportPreviewTable");
        QVERIFY(preview);
        QCOMPARE(preview->columnCount(), 5);
        QCOMPARE(preview->item(0, 0)->text(), QString("Cost Category: Material"));
        QCOMPARE(preview->item(preview->rowCount() - 1, 0)->text(), QString("Total"));

        // Columns: unchecking a column removes it from the template and the preview
        QListWidget* columnsList = dialog.findChild<QListWidget*>("reportColumnsList");
        QVERIFY(columnsList);
        QCOMPARE(columnsList->count(), 6);
        QCOMPARE(columnsList->item(0)->data(Qt::UserRole).toString(), QString("item"));
        columnsList->item(1)->setCheckState(Qt::Unchecked);
        QCOMPARE(dialog.getCurrentTemplate()->columns, QStringList({ "item", "unit", "unitCost", "total" }));
        QCOMPARE(preview->columnCount(), 4);

        // Order of the columns
        columnsList->setCurrentRow(4);
        dialog.findChild<QPushButton*>("reportColumnUpButton")->click();
        QCOMPARE(dialog.getCurrentTemplate()->columns, QStringList({ "item", "unit", "total", "unitCost" }));

        // Grouping
        QComboBox* groupingCombo = dialog.findChild<QComboBox*>("reportGroupingCombo");
        groupingCombo->setCurrentIndex(groupingCombo->findData(int(PDFReportGrouping::Sheet)));
        QCOMPARE(dialog.getCurrentTemplate()->grouping, PDFReportGrouping::Sheet);
        QCOMPARE(preview->item(0, 0)->text(), QString("Sheet: E-1"));

        // Another kind gets its default columns and groupings
        QComboBox* kindCombo = dialog.findChild<QComboBox*>("reportKindCombo");
        kindCombo->setCurrentIndex(kindCombo->findData(int(PDFReportKind::Quantities)));
        QCOMPARE(dialog.getCurrentTemplate()->kind, PDFReportKind::Quantities);
        QCOMPARE(dialog.getCurrentTemplate()->columns, PDFReportGenerator::getDefaultColumns(PDFReportKind::Quantities));
        QCOMPARE(dialog.getCurrentTemplate()->grouping, PDFReportGrouping::Sheet);
        QCOMPARE(groupingCombo->findData(int(PDFReportGrouping::Category)), -1);

        // New, duplicate, remove, restore
        const QString id = dialog.addTemplate();
        QCOMPARE(dialog.getCurrentTemplate()->id, id);
        QLineEdit* nameEdit = dialog.findChild<QLineEdit*>("reportNameEdit");
        nameEdit->setText("Poles by Phase");
        Q_EMIT nameEdit->textEdited(nameEdit->text());
        QCOMPARE(dialog.getCurrentTemplate()->name, QString("Poles by Phase"));
        const QString copyId = dialog.duplicateTemplate();
        QVERIFY(copyId != id);
        QCOMPARE(dialog.getCurrentTemplate()->name, QString("Poles by Phase (copy)"));
        dialog.removeTemplate();
        QVERIFY(!dialog.getLibrary().findTemplate(copyId));
        QCOMPARE(dialog.getLibrary().templates.size(), size_t(7));
        dialog.selectTemplate("labor-summary");
        dialog.removeTemplate();
        QVERIFY(!dialog.getLibrary().findTemplate("labor-summary"));
        dialog.restoreBuiltInTemplates();
        QVERIFY(dialog.getLibrary().findTemplate("labor-summary"));

        // Company, logo and job
        QLineEdit* companyEdit = dialog.findChild<QLineEdit*>("reportCompanyNameEdit");
        companyEdit->setText("ISL");
        Q_EMIT companyEdit->textEdited(companyEdit->text());
        dialog.setLogo(createLogo());
        QVERIFY(dialog.findChild<QPushButton*>("reportRemoveLogoButton")->isEnabled());

        // Export writes the report and saves the templates
        dialog.selectTemplate("estimate");
        QString errorMessage;
        const QString pdfFileName = m_temporaryDirectory.filePath("dialog-report.pdf");
        QVERIFY2(dialog.exportReport(pdfFileName, &errorMessage), qPrintable(errorMessage));
        QVERIFY(QFileInfo(pdfFileName).size() > 1000);
        QVERIFY2(dialog.exportReport(m_temporaryDirectory.filePath("dialog-report.xlsx"), &errorMessage), qPrintable(errorMessage));
        QVERIFY(QFileInfo::exists(libraryFileName));
    }

    // Templates, company and job are kept
    const PDFReportTemplateLibrary library = PDFReportTemplateLibrary::load(libraryFileName);
    QCOMPARE(library.templates.size(), size_t(7));
    QCOMPARE(library.company.name, QString("ISL"));
    QVERIFY(!library.company.logo.isEmpty());
    QCOMPARE(library.job.name, QString("Lighting Plans"));
    QVERIFY(std::any_of(library.templates.cbegin(), library.templates.cend(), [](const PDFReportTemplate& reportTemplate) { return reportTemplate.name == "Poles by Phase"; }));
}

QTEST_MAIN(ReportTemplateTest)

#include "tst_reporttemplatetest.moc"
