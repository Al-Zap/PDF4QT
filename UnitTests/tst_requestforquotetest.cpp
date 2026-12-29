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

#include "pdfrequestforquote.h"
#include "pdfwidgetutils.h"
#include "pdfrequestforquotedialog.h"
#include "pdfestimate.h"
#include "pdfestimateworksheet.h"
#include "pdfmarkupslist.h"
#include "pdfpricelist.h"

#include <QtTest>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>

#include <cmath>

using namespace pdf;

/// Tests of the request for quote to the suppliers (PDFRequestForQuote, PDFRequestForQuoteDialog)
class RequestForQuoteTest : public QObject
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
    void linesOfEstimate();
    void linesOfBid();
    void linesOfDeductAlternateAndLibraryItems();
    void suppliersAndSelection();
    void quantities();
    void settingsJson();
    void tableAndText();
    void html();
    void csvFilledInIsImported();
    void xlsxFilledInIsImported();
    void pricesMatchedByDescription();
    void files();
    void dialogFilters();
    void dialogEdits();
    void dialogOutputs();
    void dialogRemembersCompany();
    void dialogEnterAndNotice();
    void fileNameSuffix();

private:
    /// Library: two fixtures of two suppliers, a pole with an old price, wire with a placeholder
    /// price, conduit without a catalog number and a price, labor and a trencher
    static PDFEstimateLibrary createLibrary();

    /// Estimate of 4 x A1, 2 x B1 and 1234.4 ft of Trench
    static PDFEstimate createEstimate(const PDFEstimateLibrary& library);

    static const PDFRequestForQuoteLine* findLine(const PDFRequestForQuoteLines& lines, const QString& description);

    static PDFRequestForQuoteSettings createSettings();

    static QDate today() { return QDate(2027, 1, 15); }

    QTemporaryDir m_temporaryDirectory;
};

void RequestForQuoteTest::initTestCase()
{
    QVERIFY(m_temporaryDirectory.isValid());
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));

    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("RequestForQuote");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_temporaryDirectory.path());
}

PDFEstimateLibrary RequestForQuoteTest::createLibrary()
{
    PDFEstimateLibrary library;

    PDFCostItem fixtureA{ "fixtureA", "LED area light, type A", PDFCostCategory::Material, "ea", 650.0 };
    fixtureA.catalogNumber = "GLEON-SA4C";
    fixtureA.supplier = "Graybar";
    fixtureA.priceDate = QDate(2027, 1, 10);

    PDFCostItem fixtureB{ "fixtureB", "LED wall pack, type B", PDFCostCategory::Material, "ea", 310.0 };
    fixtureB.catalogNumber = "WPX2-LED";
    fixtureB.supplier = "CED";
    fixtureB.priceDate = QDate(2027, 1, 12);

    PDFCostItem pole{ "pole", "Pole, 25 ft square steel", PDFCostCategory::Material, "ea", 900.0 };
    pole.catalogNumber = "SSS-25-4-11";
    pole.supplier = "Graybar";
    pole.priceDate = QDate(2026, 6, 1);     // old price

    PDFCostItem wire{ "wire", "THHN #10", PDFCostCategory::Material, "ft", 0.25 };
    wire.catalogNumber = "THHN-10-BLK";
    wire.supplier = "graybar ";             // the same supplier written in another way
    wire.priceDate = QDate(2027, 1, 14);
    wire.placeholder = true;

    PDFCostItem conduit{ "conduit", "PVC conduit, 1 in", PDFCostCategory::Material, "ft", 0.0 };

    library.items = { fixtureA, fixtureB, pole, wire, conduit,
                      PDFCostItem{ "labor", "Electrician", PDFCostCategory::Labor, "hr", 100.0 },
                      PDFCostItem{ "trencher", "Trencher", PDFCostCategory::Equipment, "ft", 2.0 } };
    library.assemblies = { PDFAssembly{ "a1", "A1", PDFAssemblyBasis::Count, QString(), { { "fixtureA", 1.0 }, { "pole", 1.0 }, { "labor", 3.0 } } },
                           PDFAssembly{ "b1", "B1", PDFAssemblyBasis::Count, QString(), { { "fixtureB", 1.0 }, { "labor", 1.0 } } },
                           PDFAssembly{ "trench", "Trench", PDFAssemblyBasis::Length, "ft", { { "conduit", 1.0 }, { "wire", 3.0 }, { "trencher", 1.0 } } },
                           PDFAssembly{ "feeder", "Feeder", PDFAssemblyBasis::Length, "ft", { { "conduit", 1.0 }, { "wire", 4.0 } } } };
    return library;
}

PDFEstimate RequestForQuoteTest::createEstimate(const PDFEstimateLibrary& library)
{
    PDFMarkupsSummaryItem a1;
    a1.label = "A1";
    a1.kind = PDFMarkupKind::Count;
    a1.count = 4;

    PDFMarkupsSummaryItem b1;
    b1.label = "B1";
    b1.kind = PDFMarkupKind::Count;
    b1.count = 2;

    PDFMarkupsSummaryItem trench;
    trench.label = "Trench";
    trench.kind = PDFMarkupKind::Length;
    trench.count = 1;
    trench.length = 1234.4;
    trench.lengthUnit = "ft";
    trench.hasLength = true;

    PDFMarkupsSummaryItem feeder;
    feeder.label = "Feeder";
    feeder.kind = PDFMarkupKind::Length;
    feeder.count = 1;
    feeder.length = 100.0;
    feeder.lengthUnit = "ft";
    feeder.hasLength = true;

    return PDFEstimator::calculate(library, PDFMarkupsSummaryItems{ a1, b1, trench, feeder });
}

const PDFRequestForQuoteLine* RequestForQuoteTest::findLine(const PDFRequestForQuoteLines& lines, const QString& description)
{
    auto it = std::find_if(lines.cbegin(), lines.cend(), [&description](const PDFRequestForQuoteLine& line) { return line.description == description; });
    return it != lines.cend() ? &*it : nullptr;
}

PDFRequestForQuoteSettings RequestForQuoteTest::createSettings()
{
    PDFRequestForQuoteSettings settings;
    settings.supplier = "Graybar";
    settings.projectName = "Millersville Site Lighting";
    settings.projectAddress = "12 Main St\nMillersville, PA";
    settings.company = "Site Lighting <LLC>";
    settings.companyAddress = "1 Shop Rd";
    settings.contact = "Pat Estimator\n555-0100";
    settings.requestDate = QDate(2027, 1, 15);
    settings.dueDate = QDate(2027, 1, 20);
    settings.delivery = "Jobsite, March 2027";
    settings.notes = "Poles with anchor bolts.";
    return settings;
}

void RequestForQuoteTest::linesOfEstimate()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);
    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(estimate, library);

    // Material only, each cost item once, in the natural order of the descriptions
    QStringList descriptions;
    for (const PDFRequestForQuoteLine& line : lines)
    {
        descriptions << line.description;
        QVERIFY(line.included);
    }
    QCOMPARE(descriptions, QStringList({ "LED area light, type A", "LED wall pack, type B", "Pole, 25 ft square steel", "PVC conduit, 1 in", "THHN #10" }));

    const PDFRequestForQuoteLine* fixture = findLine(lines, "LED area light, type A");
    QCOMPARE(fixture->itemId, QString("fixtureA"));
    QCOMPARE(fixture->catalogNumber, QString("GLEON-SA4C"));
    QCOMPARE(fixture->supplier, QString("Graybar"));
    QCOMPARE(fixture->quantity, 4.0);
    QCOMPARE(fixture->unit, QString("ea"));
    QCOMPARE(fixture->lastPrice, 650.0);
    QCOMPARE(fixture->lastPriceDate, QDate(2027, 1, 10));
    QVERIFY(!fixture->placeholder);

    // Conduit and wire of the trench and of the feeder are summed
    QCOMPARE(findLine(lines, "PVC conduit, 1 in")->quantity, 1334.4);
    QCOMPARE(findLine(lines, "THHN #10")->quantity, 3.0 * 1234.4 + 400.0);
    QVERIFY(findLine(lines, "THHN #10")->placeholder);
    QCOMPARE(findLine(lines, "THHN #10")->supplier, QString("graybar"));

    QVERIFY(PDFRequestForQuote::createLines(PDFEstimate(), library).empty());
}

void RequestForQuoteTest::linesOfBid()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);

    PDFEstimateWorksheet worksheet;
    PDFWorksheetResult bid = worksheet.calculate(estimate);
    QCOMPARE(PDFRequestForQuote::createLines(bid, estimate, library), PDFRequestForQuote::createLines(estimate, library));

    // The quantities of the job, excluded rows, alternates and lines typed for the job
    worksheet.alternates.push_back(PDFWorksheetAlternate{ "alt1", "Alternate 1" });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x1", "Anchor bolt kit", PDFCostCategory::Material, 4.0, "ea", 85.0 });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x2", " anchor  bolt kit", PDFCostCategory::Material, 2.0, "EA", 85.0, QString(), QString(), "alt1" });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x3", "Permit", PDFCostCategory::Other, 1.0, "ls", 500.0 });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x4", "Spare lamps", PDFCostCategory::Material, 0.0, "ea", 20.0 });

    bid = worksheet.calculate(estimate);
    for (const PDFWorksheetRow& row : bid.rows)
    {
        if (row.description == "Pole, 25 ft square steel")
        {
            worksheet.getOverride(row.key).quantity = 5.0;      // a spare pole
        }
        if (row.description == "LED wall pack, type B")
        {
            worksheet.getOverride(row.key).excluded = true;      // fixtures by others
        }
        if (row.description == "LED area light, type A")
        {
            worksheet.getOverride(row.key).unitCost = 700.0;     // the price of the job does not change the request
        }
    }
    bid = worksheet.calculate(estimate);

    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(bid, estimate, library);
    QStringList descriptions;
    for (const PDFRequestForQuoteLine& line : lines)
    {
        descriptions << line.description;
    }
    QCOMPARE(descriptions, QStringList({ "Anchor bolt kit", "LED area light, type A", "Pole, 25 ft square steel", "PVC conduit, 1 in", "THHN #10" }));

    QCOMPARE(findLine(lines, "Pole, 25 ft square steel")->quantity, 5.0);
    QCOMPARE(findLine(lines, "LED area light, type A")->quantity, 4.0);
    QCOMPARE(findLine(lines, "LED area light, type A")->lastPrice, 650.0);

    // The typed line of the base bid and of the alternate is one line without a cost item
    const PDFRequestForQuoteLine* kit = findLine(lines, "Anchor bolt kit");
    QCOMPARE(kit->quantity, 6.0);
    QCOMPARE(kit->unit, QString("ea"));
    QVERIFY(kit->itemId.isEmpty());
    QVERIFY(kit->catalogNumber.isEmpty());
    QCOMPARE(kit->lastPrice, 85.0);

    // Small job rules are no material of a supplier
    PDFEstimateLibrary rulesLibrary = library;
    rulesLibrary.smallJobRules.minimumCharge = 1.0e6;
    const PDFEstimate rulesEstimate = createEstimate(rulesLibrary);
    const PDFWorksheetResult rulesBid = PDFEstimateWorksheet().calculate(rulesEstimate);
    QVERIFY(std::any_of(rulesBid.rows.cbegin(), rulesBid.rows.cend(), [](const PDFWorksheetRow& row) { return row.rule; }));
    QCOMPARE(PDFRequestForQuote::createLines(rulesBid, rulesEstimate, rulesLibrary).size(), size_t(5));
}

void RequestForQuoteTest::linesOfDeductAlternateAndLibraryItems()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFEstimate estimate = createEstimate(library);

    // Nothing is bought for the lines of a deduct alternate; a line added in the job details from
    // the price library is the cost item with its catalog number and supplier
    PDFEstimateWorksheet worksheet;
    PDFWorksheetAlternate deduct{ "alt1", "Delete the wall packs" };
    deduct.deduct = true;
    deduct.accepted = true;
    worksheet.alternates.push_back(deduct);
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x1", "Wall pack credit", PDFCostCategory::Material, 2.0, "ea", 310.0, QString(), QString(), "alt1" });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x2", "pole, 25 ft  square steel", PDFCostCategory::Material, 1.0, "EA", 900.0 });
    worksheet.extraLines.push_back(PDFWorksheetExtraLine{ "x3", "THHN #10", PDFCostCategory::Material, 2.0, "roll", 90.0 });

    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(worksheet.calculate(estimate), estimate, library);
    QVERIFY(!findLine(lines, "Wall pack credit"));
    QCOMPARE(findLine(lines, "Pole, 25 ft square steel")->quantity, 5.0);
    QCOMPARE(findLine(lines, "Pole, 25 ft square steel")->catalogNumber, QString("SSS-25-4-11"));

    // Another unit is another line
    QCOMPARE(lines.size(), size_t(6));
    QCOMPARE(std::count_if(lines.cbegin(), lines.cend(), [](const PDFRequestForQuoteLine& line) { return line.description == "THHN #10"; }), 2);

    // No item is typed as a negative zero
    PDFRequestForQuoteLine zero;
    QVERIFY(!std::signbit(PDFRequestForQuote::getQuantity(zero, PDFRequestForQuoteSettings())));
}

void RequestForQuoteTest::suppliersAndSelection()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    QCOMPARE(PDFRequestForQuote::getSuppliers(lines), QStringList({ "CED", "Graybar" }));
    QCOMPARE(PDFRequestForQuote::getIncludedCount(lines), 5);

    auto included = [&lines]()
    {
        QStringList result;
        for (const PDFRequestForQuoteLine& line : lines)
        {
            if (line.included)
            {
                result << line.itemId;
            }
        }
        return result;
    };

    // One supplier (case and spaces ignored), items without a supplier
    PDFRequestForQuote::selectLines(lines, true, " GRAYBAR", false, 30, today());
    QCOMPARE(included(), QStringList({ "fixtureA", "pole", "wire" }));
    PDFRequestForQuote::selectLines(lines, true, QString(), false, 30, today());
    QCOMPARE(included(), QStringList({ "conduit" }));
    PDFRequestForQuote::selectLines(lines, true, "Nobody", false, 30, today());
    QCOMPARE(PDFRequestForQuote::getIncludedCount(lines), 0);

    // Items needing a price: no price, a placeholder, a price older than 30 days
    PDFRequestForQuote::selectLines(lines, false, QString(), true, 30, today());
    QCOMPARE(included(), QStringList({ "pole", "conduit", "wire" }));
    PDFRequestForQuote::selectLines(lines, false, QString(), true, 365, today());
    QCOMPARE(included(), QStringList({ "conduit", "wire" }));
    PDFRequestForQuote::selectLines(lines, false, QString(), true, 3, today());
    QCOMPARE(included(), QStringList({ "fixtureA", "pole", "conduit", "wire" }));
    PDFRequestForQuote::selectLines(lines, false, QString(), true, 0, today());
    QCOMPARE(included(), QStringList({ "conduit", "wire" }));
    PDFRequestForQuote::selectLines(lines, true, "Graybar", true, 30, today());
    QCOMPARE(included(), QStringList({ "pole", "wire" }));

    PDFRequestForQuote::selectLines(lines, false, QString(), false, 30, today());
    QCOMPARE(PDFRequestForQuote::getIncludedCount(lines), 5);

    // A price without a date is old
    PDFRequestForQuoteLine line;
    line.lastPrice = 10.0;
    QVERIFY(line.needsPrice(30, today()));
    QVERIFY(!line.needsPrice(0, today()));
    line.lastPriceDate = today().addDays(-30);
    QVERIFY(!line.needsPrice(30, today()));
    line.lastPriceDate = today().addDays(-31);
    QVERIFY(line.needsPrice(30, today()));
}

void RequestForQuoteTest::quantities()
{
    PDFRequestForQuoteSettings settings;
    QVERIFY(settings.roundUpQuantities);

    PDFRequestForQuoteLine line;
    line.quantity = 1234.4;
    QCOMPARE(PDFRequestForQuote::getQuantity(line, settings), 1235.0);
    line.quantity = 12.0000001;
    QCOMPARE(PDFRequestForQuote::getQuantity(line, settings), 12.0);
    line.quantity = 0.2;
    QCOMPARE(PDFRequestForQuote::getQuantity(line, settings), 1.0);

    settings.roundUpQuantities = false;
    line.quantity = 1234.4;
    QCOMPARE(PDFRequestForQuote::getQuantity(line, settings), 1234.4);

    QCOMPARE(PDFRequestForQuote::formatQuantity(1235.0), QString("1,235"));
    QCOMPARE(PDFRequestForQuote::formatQuantity(1234.4), QString("1,234.4"));
    QCOMPARE(PDFRequestForQuote::formatQuantity(0.25), QString("0.25"));
    QCOMPARE(PDFRequestForQuote::formatQuantity(3.999999), QString("4"));
}

void RequestForQuoteTest::settingsJson()
{
    PDFRequestForQuoteSettings settings = createSettings();
    settings.roundUpQuantities = false;
    QCOMPARE(PDFRequestForQuoteSettings::fromJson(settings.toJson()), settings);
    QCOMPARE(PDFRequestForQuoteSettings::fromJson(PDFRequestForQuoteSettings().toJson()), PDFRequestForQuoteSettings());
    QVERIFY(PDFRequestForQuoteSettings::fromJson(QJsonObject()).roundUpQuantities);
}

void RequestForQuoteTest::tableAndText()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    PDFRequestForQuote::selectLines(lines, true, "Graybar", false, 30, today());
    const PDFRequestForQuoteSettings settings = createSettings();

    QCOMPARE(PDFRequestForQuote::getSubject(settings), QString("Request for Quote - Millersville Site Lighting"));
    QCOMPARE(PDFRequestForQuote::getSubject(PDFRequestForQuoteSettings()), QString("Request for Quote"));

    const auto headerLines = PDFRequestForQuote::getHeaderLines(settings);
    QCOMPARE(headerLines.size(), size_t(7));
    QCOMPARE(headerLines[0], (std::pair<QString, QString>("To", "Graybar")));
    QCOMPARE(headerLines[1].first, QString("From"));
    QCOMPARE(headerLines[2], (std::pair<QString, QString>("Project", "Millersville Site Lighting")));
    QCOMPARE(headerLines[5].first, QString("Quote needed by"));
    QVERIFY(headerLines[5].second.contains("2027"));
    QVERIFY(PDFRequestForQuote::getHeaderLines(PDFRequestForQuoteSettings()).empty());

    // Only the lines in the request, numbered from 1, wire rounded up, the price and the lead time empty
    const std::vector<QStringList> table = PDFRequestForQuote::createTable(lines, settings);
    QCOMPARE(table.size(), size_t(4));
    QCOMPARE(table[0], QStringList({ "Line", "Catalog Number", "Description", "Quantity", "Unit", "Unit Price", "Lead Time" }));
    QCOMPARE(table[1], QStringList({ "1", "GLEON-SA4C", "LED area light, type A", "4", "ea", "", "" }));
    QCOMPARE(table[2], QStringList({ "2", "SSS-25-4-11", "Pole, 25 ft square steel", "4", "ea", "", "" }));
    QCOMPARE(table[3], QStringList({ "3", "THHN-10-BLK", "THHN #10", "4,104", "ft", "", "" }));

    PDFRequestForQuoteSettings exactSettings = settings;
    exactSettings.roundUpQuantities = false;
    QCOMPARE(PDFRequestForQuote::createTable(lines, exactSettings)[3][3], QString("4,103.2"));

    const QString text = PDFRequestForQuote::createText(lines, settings);
    QVERIFY(text.startsWith("Request for Quote - Millersville Site Lighting\n"));
    QVERIFY(text.contains("To: Graybar\n"));
    QVERIFY(text.contains("Location: 12 Main St, Millersville, PA\n"));
    QVERIFY(text.contains("1. 4 ea - LED area light, type A (GLEON-SA4C)\n"));
    QVERIFY(text.contains("3. 4,104 ft - THHN #10 (THHN-10-BLK)\n"));
    QVERIFY(!text.contains("wall pack"));
    QVERIFY(!text.contains("conduit"));
    QVERIFY(text.contains("Poles with anchor bolts."));
    QVERIFY(text.endsWith("Thank you,\nPat Estimator\n555-0100\n"));

    // No prices of the estimator go to the supplier
    QVERIFY(!text.contains("650"));
    QVERIFY(!text.contains("900"));
}

void RequestForQuoteTest::html()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    lines[0].description = "LED <area> light & \"driver\"";

    const QString html = PDFRequestForQuote::createHtml(lines, createSettings());
    QVERIFY(html.contains("Site Lighting &lt;LLC&gt;"));
    QVERIFY(html.contains("LED &lt;area&gt; light &amp; &quot;driver&quot;"));
    QVERIFY(!html.contains("<area>"));
    QVERIFY(html.contains("12 Main St<br>Millersville, PA"));
    QVERIFY(html.contains("GLEON-SA4C"));
    QVERIFY(html.contains("Please send the quote to:"));
    QVERIFY(html.contains("Pat Estimator<br>555-0100"));
    QVERIFY(!html.contains("650"));
}

void RequestForQuoteTest::csvFilledInIsImported()
{
    PDFEstimateLibrary library = createLibrary();
    PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    PDFRequestForQuote::selectLines(lines, true, "Graybar", false, 30, today());

    const QString csv = PDFRequestForQuote::createCsv(lines, createSettings());
    QVERIFY(csv.contains("Request for Quote - Millersville Site Lighting"));
    QVERIFY(csv.contains("3,THHN-10-BLK,THHN #10,4104,ft,,"));

    // The supplier fills in the prices and the file is read as a price list
    QString filled = csv;
    filled.replace("1,GLEON-SA4C,\"LED area light, type A\",4,ea,,", "1,GLEON-SA4C,\"LED area light, type A\",4,ea,$712.50,2 weeks");
    filled.replace("2,SSS-25-4-11,\"Pole, 25 ft square steel\",4,ea,,", "2,SSS-25-4-11,\"Pole, 25 ft square steel\",4,ea,\"1,050.00\",6 weeks");
    filled.replace("3,THHN-10-BLK,THHN #10,4104,ft,,", "3,THHN-10-BLK,THHN #10,4104,ft,0.31,stock");
    QVERIFY(filled != csv);
    QVERIFY(filled.contains("$712.50"));
    QVERIFY(filled.contains("1,050.00"));
    QVERIFY(filled.contains("0.31,stock"));

    const PDFPriceListSheet sheet = PDFPriceListImport::readCsv(filled.toUtf8());
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    QVERIFY(settings.headerRow >= 0);
    QCOMPARE(sheet.rows[settings.headerRow].value(1), QString("Catalog Number"));
    settings.supplier = "Graybar";
    settings.priceDate = today();

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 3);
    QCOMPARE(library.findItem("fixtureA")->unitCost, 712.5);
    QCOMPARE(library.findItem("pole")->unitCost, 1050.0);
    QCOMPARE(library.findItem("pole")->priceDate, today());
    QCOMPARE(library.findItem("wire")->unitCost, 0.31);
    QVERIFY(!library.findItem("wire")->placeholder);
    QCOMPARE(library.findItem("fixtureB")->unitCost, 310.0);

    // The new prices are no longer asked for
    lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    PDFRequestForQuote::selectLines(lines, false, QString(), true, 30, today());
    QCOMPARE(PDFRequestForQuote::getIncludedCount(lines), 1);
    QCOMPARE(std::find_if(lines.cbegin(), lines.cend(), [](const auto& line) { return line.included; })->itemId, QString("conduit"));
}

void RequestForQuoteTest::xlsxFilledInIsImported()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    const PDFRequestForQuoteSettings settings = createSettings();

    for (bool compress : { false, true })
    {
        const QByteArray workbook = PDFRequestForQuote::createXlsx(lines, settings, compress);
        QVERIFY(workbook.startsWith("PK"));

        std::vector<PDFPriceListSheet> sheets;
        QString errorMessage;
        QVERIFY2(PDFPriceListImport::readXlsx(workbook, sheets, &errorMessage), qPrintable(errorMessage));
        QCOMPARE(sheets.size(), size_t(1));
        QCOMPARE(sheets[0].name, QString("Request for Quote"));

        const PDFPriceListSheet& sheet = sheets[0];
        QCOMPARE(sheet.rows[0].value(0), QString("Request for Quote - Millersville Site Lighting"));

        const PDFPriceListImportSettings importSettings = PDFPriceListImport::detectSettings(sheet);
        QVERIFY(importSettings.headerRow > 0);
        const QStringList header = sheet.rows[importSettings.headerRow];
        QCOMPARE(header.mid(0, 8), QStringList({ "Line", "Catalog Number", "Description", "Quantity", "Unit", "Unit Price", "Extended Price", "Lead Time" }));

        // Five lines with the quantities as numbers
        const QStringList wireRow = sheet.rows[importSettings.headerRow + 5];
        QCOMPARE(wireRow.value(1), QString("THHN-10-BLK"));
        QCOMPARE(wireRow.value(3).toDouble(), 4104.0);
        QCOMPARE(wireRow.value(4), QString("ft"));
        QCOMPARE(sheet.rows[importSettings.headerRow + 6].value(5), QString("Total"));

        // Without the prices nothing is imported, and the total row is no item
        const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, importSettings);
        PDFEstimateLibrary changedLibrary = library;
        QCOMPARE(PDFPriceListImport::apply(changedLibrary, result, importSettings), 0);
        QCOMPARE(changedLibrary.items.size(), library.items.size());
    }

    // The uncompressed package can be read as a text: formulas of the extended prices and of the total
    const QByteArray workbook = PDFRequestForQuote::createXlsx(lines, settings, false);
    QVERIFY(workbook.contains("<f>D11*F11</f>"));
    QVERIFY(workbook.contains("<f>SUM(G11:G15)</f>"));
    QVERIFY(!workbook.contains("650"));
}

void RequestForQuoteTest::pricesMatchedByDescription()
{
    // Conduit has no catalog number: the row of the returned request is matched by its description
    PDFEstimateLibrary library = createLibrary();
    PDFCostItem duplicate{ "conduit2", "pvc conduit,  1 IN", PDFCostCategory::Material, "ft", 0.0 };
    duplicate.catalogNumber = "PVC-100";
    library.items.push_back(duplicate);

    const QByteArray csv = "Catalog Number,Description,Quantity,Unit,Unit Price\n"
                           ",\"PVC conduit, 1 in\",1335,ft,1.85\n"
                           ",\" pvc  CONDUIT, 1 in\",10,ft,2.00\n"
                           ",Electrician,1,hr,95\n"
                           ",Unknown thing,1,ea,5\n"
                           ",\"Pole, 25 ft square steel\",4,ea,999\n"
                           ",,,,\n"
                           ",Total,,,12345\n";
    const PDFPriceListSheet sheet = PDFPriceListImport::readCsv(csv);
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    QCOMPARE(settings.headerRow, 0);
    settings.priceDate = today();

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
    auto findChange = [&result](int row) -> const PDFPriceListChange*
    {
        auto it = std::find_if(result.changes.cbegin(), result.changes.cend(), [row](const PDFPriceListChange& change) { return change.row == row; });
        return it != result.changes.cend() ? &*it : nullptr;
    };

    // The item without a catalog number is matched by the name
    const PDFPriceListChange* conduitChange = findChange(1);
    QVERIFY(conduitChange);
    QCOMPARE(conduitChange->itemIds, QStringList({ "conduit" }));
    QCOMPARE(conduitChange->unitCost, 1.85);

    // The same item on a later row is a duplicate
    const PDFPriceListChange* repeatedChange = findChange(2);
    QVERIFY(repeatedChange);
    QVERIFY(repeatedChange->itemIds.isEmpty() || repeatedChange->status == PDFPriceListChange::Status::Duplicate);

    QVERIFY(findChange(3));
    QCOMPARE(findChange(3)->itemIds, QStringList({ "labor" }));

    // An item with a catalog number is matched only by its number
    QVERIFY(!findChange(5) || findChange(5)->itemIds.isEmpty());

    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 2);
    QCOMPARE(library.findItem("conduit")->unitCost, 1.85);
    QCOMPARE(library.findItem("conduit")->priceDate, today());
    QCOMPARE(library.findItem("conduit2")->unitCost, 0.0);
    QCOMPARE(library.findItem("labor")->unitCost, 95.0);
    QCOMPARE(library.findItem("pole")->unitCost, 900.0);
}

void RequestForQuoteTest::files()
{
    const PDFEstimateLibrary library = createLibrary();
    PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    const PDFRequestForQuoteSettings settings = createSettings();
    QString errorMessage;

    auto readFile = [](const QString& fileName)
    {
        QFile file(fileName);
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    };

    const QString pdfFile = m_temporaryDirectory.filePath("request.pdf");
    QVERIFY2(PDFRequestForQuote::writeFile(pdfFile, lines, settings, &errorMessage), qPrintable(errorMessage));
    QVERIFY(readFile(pdfFile).startsWith("%PDF"));
    QVERIFY(QFileInfo(pdfFile).size() > 2000);

    const QString xlsxFile = m_temporaryDirectory.filePath("request.xlsx");
    QVERIFY2(PDFRequestForQuote::writeFile(xlsxFile, lines, settings, &errorMessage), qPrintable(errorMessage));
    std::vector<PDFPriceListSheet> sheets;
    QVERIFY2(PDFPriceListImport::readFile(xlsxFile, sheets, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(sheets.size(), size_t(1));

    const QString csvFile = m_temporaryDirectory.filePath("request.csv");
    QVERIFY2(PDFRequestForQuote::writeFile(csvFile, lines, settings, &errorMessage), qPrintable(errorMessage));
    QVERIFY(readFile(csvFile).startsWith("\xEF\xBB\xBFRequest for Quote"));
    QVERIFY2(PDFPriceListImport::readFile(csvFile, sheets, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(sheets[0].rows[0].value(0), QString("Request for Quote - Millersville Site Lighting"));

    const QString textFile = m_temporaryDirectory.filePath("request.txt");
    QVERIFY2(PDFRequestForQuote::writeFile(textFile, lines, settings, &errorMessage), qPrintable(errorMessage));
    QVERIFY(readFile(textFile).contains("1. 4 ea - LED area light, type A (GLEON-SA4C)\r\n"));

    const QString htmlFile = m_temporaryDirectory.filePath("request.html");
    QVERIFY2(PDFRequestForQuote::writeFile(htmlFile, lines, settings, &errorMessage), qPrintable(errorMessage));
    QVERIFY(readFile(htmlFile).startsWith("<html>"));

    // A request without lines is not written, and the earlier file stays
    PDFRequestForQuote::selectLines(lines, true, "Nobody", false, 30, today());
    errorMessage.clear();
    QVERIFY(!PDFRequestForQuote::writeFile(pdfFile, lines, settings, &errorMessage));
    QVERIFY(errorMessage.contains("no lines"));
    QVERIFY(readFile(pdfFile).startsWith("%PDF"));

    // A file, which can't be written
    PDFRequestForQuote::selectLines(lines, false, QString(), false, 30, today());
    errorMessage.clear();
    QVERIFY(!PDFRequestForQuote::writeFile(m_temporaryDirectory.filePath("missing/request.csv"), lines, settings, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    errorMessage.clear();
    QVERIFY(!PDFRequestForQuote::writeFile(m_temporaryDirectory.filePath("missing/request.pdf"), lines, settings, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void RequestForQuoteTest::dialogFilters()
{
    PDFEstimateLibrary library = createLibrary();

    // The prices are compared with the day of the test
    const QDate currentDate = QDate::currentDate();
    for (PDFCostItem& item : library.items)
    {
        item.priceDate = item.id == "pole" ? currentDate.addDays(-200) : currentDate.addDays(-2);
    }
    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);

    PDFRequestForQuoteSettings settings = createSettings();
    settings.supplier.clear();
    pdfviewer::PDFRequestForQuoteDialog dialog(lines, settings, nullptr);

    QComboBox* supplierComboBox = dialog.findChild<QComboBox*>("supplierComboBox");
    QCheckBox* needsPriceCheckBox = dialog.findChild<QCheckBox*>("needsPriceCheckBox");
    QSpinBox* priceAgeSpinBox = dialog.findChild<QSpinBox*>("priceAgeSpinBox");
    QTableWidget* table = dialog.findChild<QTableWidget*>("linesTable");
    QLabel* statusLabel = dialog.findChild<QLabel*>("statusLabel");
    QLineEdit* supplierEdit = dialog.findChild<QLineEdit*>("supplierEdit");
    QVERIFY(supplierComboBox && needsPriceCheckBox && priceAgeSpinBox && table && statusLabel && supplierEdit);

    // All items, the header of the job
    QCOMPARE(table->rowCount(), 5);
    QCOMPARE(supplierComboBox->count(), 4);
    QCOMPARE(supplierComboBox->itemText(1), QString("CED"));
    QCOMPARE(supplierComboBox->itemText(2), QString("Graybar"));
    QCOMPARE(statusLabel->text(), QString("5 of 5 items are in the request."));
    QCOMPARE(dialog.findChild<QLineEdit*>("projectEdit")->text(), QString("Millersville Site Lighting"));
    QCOMPARE(dialog.findChild<QLineEdit*>("companyEdit")->text(), QString("Site Lighting <LLC>"));
    QVERIFY(dialog.findChild<QCheckBox*>("dueDateCheckBox")->isChecked());
    QCOMPARE(dialog.findChild<QDateEdit*>("dueDateEdit")->date(), QDate(2027, 1, 20));
    QCOMPARE(priceAgeSpinBox->value(), PDFRequestForQuote::DEFAULT_PRICE_AGE_DAYS);
    QVERIFY(!priceAgeSpinBox->isEnabled());

    // The table shows the price, which the estimate uses now
    QCOMPARE(table->item(0, 0)->text(), QString("LED area light, type A"));
    QCOMPARE(table->item(0, 1)->text(), QString("GLEON-SA4C"));
    QCOMPARE(table->item(0, 2)->text(), QString("4"));
    QCOMPARE(table->item(0, 4)->text(), QString("Graybar"));
    QVERIFY(table->item(0, 5)->text().contains("650"));
    QVERIFY(table->item(4, 5)->text().contains("placeholder"));
    QCOMPARE(table->item(3, 5)->text(), QString("no price"));

    // One supplier: its items are checked and the request goes to it
    supplierComboBox->setCurrentIndex(2);
    QCOMPARE(statusLabel->text(), QString("3 of 5 items are in the request."));
    QCOMPARE(supplierEdit->text(), QString("Graybar"));
    QCOMPARE(table->item(0, 0)->checkState(), Qt::Checked);
    QCOMPARE(table->item(1, 0)->checkState(), Qt::Unchecked);
    QCOMPARE(dialog.getSettings().supplier, QString("Graybar"));

    // Only the prices to ask for: the old pole and the placeholder wire
    needsPriceCheckBox->setChecked(true);
    QVERIFY(priceAgeSpinBox->isEnabled());
    QCOMPARE(statusLabel->text(), QString("2 of 5 items are in the request."));
    priceAgeSpinBox->setValue(365);
    QCOMPARE(statusLabel->text(), QString("1 of 5 items are in the request."));
    priceAgeSpinBox->setValue(1);
    QCOMPARE(statusLabel->text(), QString("3 of 5 items are in the request."));

    // Items without a supplier
    needsPriceCheckBox->setChecked(false);
    supplierComboBox->setCurrentIndex(3);
    QCOMPARE(statusLabel->text(), QString("1 of 5 items are in the request."));
    QCOMPARE(table->item(3, 0)->checkState(), Qt::Checked);
    QCOMPARE(supplierEdit->text(), QString());      // these items do not go to the supplier picked before

    supplierEdit->setText("City Electric");
    supplierComboBox->setCurrentIndex(0);
    QCOMPARE(supplierEdit->text(), QString("City Electric"));     // typed supplier stays
    QCOMPARE(PDFRequestForQuote::getIncludedCount(dialog.getLines()), 5);

    // A bid without material
    pdfviewer::PDFRequestForQuoteDialog emptyDialog(PDFRequestForQuoteLines(), settings, nullptr);
    QCOMPARE(emptyDialog.findChild<QLabel*>("statusLabel")->text(), QString("The bid has no material."));
    QVERIFY(!emptyDialog.findChild<QPushButton*>("saveButton")->isEnabled());
    QVERIFY(!emptyDialog.findChild<QPushButton*>("mailButton")->isEnabled());
    QVERIFY(!emptyDialog.findChild<QPushButton*>("copyButton")->isEnabled());
    QVERIFY(!emptyDialog.sendMail());
}

void RequestForQuoteTest::dialogEdits()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    pdfviewer::PDFRequestForQuoteDialog dialog(lines, createSettings(), nullptr);

    QTableWidget* table = dialog.findChild<QTableWidget*>("linesTable");
    QLabel* statusLabel = dialog.findChild<QLabel*>("statusLabel");
    QPushButton* saveButton = dialog.findChild<QPushButton*>("saveButton");

    // Lines unchecked by the user
    table->item(1, 0)->setCheckState(Qt::Unchecked);
    table->item(3, 0)->setCheckState(Qt::Unchecked);
    QCOMPARE(statusLabel->text(), QString("3 of 5 items are in the request."));
    QVERIFY(!dialog.getLines()[1].included);
    QVERIFY(dialog.getLines()[0].included);

    // A typed quantity (spare poles), a wrong text is refused
    table->item(2, 2)->setText("6");
    QCOMPARE(dialog.getLines()[2].quantity, 6.0);
    table->item(2, 2)->setText("many");
    QCOMPARE(dialog.getLines()[2].quantity, 6.0);
    QCOMPARE(table->item(2, 2)->text(), QString("6"));
    table->item(2, 2)->setText("-3");
    QCOMPARE(dialog.getLines()[2].quantity, 6.0);
    table->item(4, 2)->setText("1,250.5");
    QCOMPARE(dialog.getLines()[4].quantity, 1250.5);

    // The other cells can't be edited
    QVERIFY(!(table->item(0, 1)->flags() & Qt::ItemIsEditable));
    QVERIFY(!(table->item(0, 5)->flags() & Qt::ItemIsEditable));
    QVERIFY(table->item(0, 2)->flags() & Qt::ItemIsEditable);

    // Header typed by the user
    dialog.findChild<QLineEdit*>("supplierEdit")->setText("  Rexel ");
    dialog.findChild<QLineEdit*>("deliveryEdit")->setText("Will call");
    dialog.findChild<QCheckBox*>("dueDateCheckBox")->setChecked(false);
    dialog.findChild<QPlainTextEdit*>("notesEdit")->setPlainText("Freight included.");
    dialog.findChild<QCheckBox*>("roundUpCheckBox")->setChecked(false);
    const PDFRequestForQuoteSettings settings = dialog.getSettings();
    QCOMPARE(settings.supplier, QString("Rexel"));
    QCOMPARE(settings.delivery, QString("Will call"));
    QVERIFY(!settings.dueDate.isValid());
    QCOMPARE(settings.notes, QString("Freight included."));
    QVERIFY(!settings.roundUpQuantities);
    QCOMPARE(settings.requestDate, QDate(2027, 1, 15));
    QCOMPARE(settings.companyAddress, QString("1 Shop Rd"));

    const std::vector<QStringList> requestTable = PDFRequestForQuote::createTable(dialog.getLines(), settings);
    QCOMPARE(requestTable.size(), size_t(4));
    QCOMPARE(requestTable[2][3], QString("6"));
    QCOMPARE(requestTable[3][3], QString("1,250.5"));

    // Nothing checked: nothing to send
    for (int row = 0; row < table->rowCount(); ++row)
    {
        table->item(row, 0)->setCheckState(Qt::Unchecked);
    }
    QCOMPARE(statusLabel->text(), QString("0 of 5 items are in the request."));
    QVERIFY(!saveButton->isEnabled());
    QString errorMessage;
    QVERIFY(!dialog.saveFile(m_temporaryDirectory.filePath("nothing.pdf"), &errorMessage));
    QVERIFY(!QFileInfo::exists(m_temporaryDirectory.filePath("nothing.pdf")));
}

void RequestForQuoteTest::dialogOutputs()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);
    pdfviewer::PDFRequestForQuoteDialog dialog(lines, createSettings(), nullptr);
    dialog.findChild<QComboBox*>("supplierComboBox")->setCurrentIndex(2);

    // Files
    QString errorMessage;
    const QString fileName = m_temporaryDirectory.filePath("dialog-request.csv");
    QVERIFY2(dialog.saveFile(fileName, &errorMessage), qPrintable(errorMessage));
    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    const QByteArray csv = file.readAll();
    QVERIFY(csv.contains("To,Graybar"));
    QVERIFY(csv.contains("SSS-25-4-11"));
    QVERIFY(!csv.contains("WPX2-LED"));
    QVERIFY2(dialog.saveFile(m_temporaryDirectory.filePath("dialog-request.pdf"), &errorMessage), qPrintable(errorMessage));
    QVERIFY(QFileInfo(m_temporaryDirectory.filePath("dialog-request.pdf")).size() > 2000);

    // Text for an e-mail
    QApplication::clipboard()->clear();
    QTest::mouseClick(dialog.findChild<QPushButton*>("copyButton"), Qt::LeftButton);
    const QString text = QApplication::clipboard()->text();
    QVERIFY(text.startsWith("Request for Quote - Millersville Site Lighting"));
    QVERIFY(text.contains("2. 4 ea - Pole, 25 ft square steel (SSS-25-4-11)"));
    QVERIFY(!text.contains("wall pack"));

    // E-mail with the PDF letter and the workbook to fill in
    QString mailSubject;
    QString mailText;
    QStringList mailFiles;
    QList<qint64> mailFileSizes;
    bool mailResult = true;
    pdfviewer::PDFRequestForQuoteDialog::setMailFunction([&](const QString& subject, const QString& messageText, const QStringList& fileNames)
    {
        mailSubject = subject;
        mailText = messageText;
        mailFiles = fileNames;
        for (const QString& mailFile : fileNames)
        {
            mailFileSizes << QFileInfo(mailFile).size();
        }
        return mailResult;
    });

    QVERIFY(dialog.sendMail());
    QCOMPARE(mailSubject, QString("Request for Quote - Millersville Site Lighting"));
    QCOMPARE(mailText, text);
    QCOMPARE(mailFiles.size(), 2);
    QVERIFY(mailFiles[0].endsWith(".pdf"));
    QVERIFY(mailFiles[1].endsWith(".xlsx"));
    QVERIFY(QFileInfo(mailFiles[0]).fileName().contains("Millersville Site Lighting"));
    QVERIFY(QFileInfo(mailFiles[0]).fileName().contains("Graybar"));
    QVERIFY(mailFileSizes[0] > 2000);
    QVERIFY(mailFileSizes[1] > 1000);

    // The mail program refused: reported by the result
    mailResult = false;
    mailFiles.clear();
    QVERIFY(!dialog.sendMail());
    QCOMPARE(mailFiles.size(), 2);

    pdfviewer::PDFRequestForQuoteDialog::setMailFunction(nullptr);
}

void RequestForQuoteTest::dialogRemembersCompany()
{
    const PDFEstimateLibrary library = createLibrary();
    const PDFRequestForQuoteLines lines = PDFRequestForQuote::createLines(createEstimate(library), library);

    {
        pdfviewer::PDFRequestForQuoteDialog dialog(lines, PDFRequestForQuoteSettings(), nullptr);
        dialog.findChild<QLineEdit*>("companyEdit")->setText("Innovative Lighting");
        dialog.findChild<QPlainTextEdit*>("contactEdit")->setPlainText("Sam\nsam@example.com");
        dialog.findChild<QPlainTextEdit*>("notesEdit")->setPlainText("Quote freight separately.");
        dialog.findChild<QCheckBox*>("roundUpCheckBox")->setChecked(false);
        dialog.findChild<QCheckBox*>("needsPriceCheckBox")->setChecked(true);
        dialog.findChild<QSpinBox*>("priceAgeSpinBox")->setValue(60);
        dialog.accept();
    }

    {
        // A job without the company of the estimator: the texts of the last request
        pdfviewer::PDFRequestForQuoteDialog dialog(lines, PDFRequestForQuoteSettings(), nullptr);
        QCOMPARE(dialog.findChild<QLineEdit*>("companyEdit")->text(), QString("Innovative Lighting"));
        QCOMPARE(dialog.findChild<QPlainTextEdit*>("contactEdit")->toPlainText(), QString("Sam\nsam@example.com"));
        QCOMPARE(dialog.findChild<QPlainTextEdit*>("notesEdit")->toPlainText(), QString("Quote freight separately."));
        QVERIFY(!dialog.findChild<QCheckBox*>("roundUpCheckBox")->isChecked());
        QVERIFY(dialog.findChild<QCheckBox*>("needsPriceCheckBox")->isChecked());
        QCOMPARE(dialog.findChild<QSpinBox*>("priceAgeSpinBox")->value(), 60);
        QVERIFY(!dialog.findChild<QCheckBox*>("dueDateCheckBox")->isChecked());
        dialog.findChild<QCheckBox*>("needsPriceCheckBox")->setChecked(false);
        dialog.findChild<QCheckBox*>("roundUpCheckBox")->setChecked(true);
        dialog.reject();
    }

    {
        // The company of the job wins
        pdfviewer::PDFRequestForQuoteDialog dialog(lines, createSettings(), nullptr);
        QCOMPARE(dialog.findChild<QLineEdit*>("companyEdit")->text(), QString("Site Lighting <LLC>"));
        QCOMPARE(dialog.findChild<QPlainTextEdit*>("contactEdit")->toPlainText(), QString("Pat Estimator\n555-0100"));
        QVERIFY(dialog.findChild<QCheckBox*>("roundUpCheckBox")->isChecked());
        dialog.accept();
    }

    {
        // The job has only the name of the same estimator, the phone comes from the last request
        PDFRequestForQuoteSettings settings = createSettings();
        settings.contact = "Pat Estimator";
        pdfviewer::PDFRequestForQuoteDialog dialog(lines, settings, nullptr);
        QCOMPARE(dialog.findChild<QPlainTextEdit*>("contactEdit")->toPlainText(), QString("Pat Estimator\n555-0100"));
        settings.contact = "Alex Estimator";
        pdfviewer::PDFRequestForQuoteDialog otherDialog(lines, settings, nullptr);
        QCOMPARE(otherDialog.findChild<QPlainTextEdit*>("contactEdit")->toPlainText(), QString("Alex Estimator"));
    }
}

void RequestForQuoteTest::dialogEnterAndNotice()
{
    const PDFEstimateLibrary library = createLibrary();
    pdfviewer::PDFRequestForQuoteDialog dialog(PDFRequestForQuote::createLines(createEstimate(library), library), createSettings(), nullptr);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));

    // Enter finishes the typed quantity, no button is pressed by it
    bool isButtonPressed = false;
    for (QPushButton* button : dialog.findChildren<QPushButton*>())
    {
        button->disconnect();
        connect(button, &QPushButton::clicked, &dialog, [&isButtonPressed]() { isButtonPressed = true; });
    }
    QTableWidget* table = dialog.findChild<QTableWidget*>("linesTable");
    table->setCurrentCell(0, 2);
    table->editItem(table->item(0, 2));
    QLineEdit* editor = table->viewport()->findChild<QLineEdit*>();
    QVERIFY(editor);
    editor->setText("7");
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(dialog.getLines()[0].quantity, 7.0);
    QVERIFY(!isButtonPressed);

    QLabel* noticeLabel = dialog.findChild<QLabel*>("noticeLabel");
    QVERIFY(noticeLabel->isHidden());
    dialog.setNotice("2 takeoff rows have no price yet.");
    QVERIFY(noticeLabel->isVisible());
    dialog.setNotice(QString());
    QVERIFY(noticeLabel->isHidden());
}

void RequestForQuoteTest::fileNameSuffix()
{
    const QStringList suffixes = { "pdf", "xlsx", "csv" };
    QCOMPARE(PDFWidgetUtils::ensureSuffix("/jobs/Lot 2.xlsx", suffixes), QString("/jobs/Lot 2.xlsx"));
    QCOMPARE(PDFWidgetUtils::ensureSuffix("/jobs/Lot 2.PDF", suffixes), QString("/jobs/Lot 2.PDF"));
    QCOMPARE(PDFWidgetUtils::ensureSuffix("/jobs/Lot 2", suffixes), QString("/jobs/Lot 2.pdf"));
    QCOMPARE(PDFWidgetUtils::ensureSuffix("/jobs/Smith St. Lighting", suffixes), QString("/jobs/Smith St. Lighting.pdf"));
    QCOMPARE(PDFWidgetUtils::ensureSuffix("/jobs/Phase 1.2", suffixes, "Excel workbook (*.xlsx)"), QString("/jobs/Phase 1.2.xlsx"));
    QCOMPARE(PDFWidgetUtils::ensureSuffix("/jobs/Phase 1.", suffixes, "CSV file (*.csv)"), QString("/jobs/Phase 1.csv"));
    QCOMPARE(PDFWidgetUtils::ensureSuffix(QString(), suffixes), QString());
}

QTEST_MAIN(RequestForQuoteTest)

#include "tst_requestforquotetest.moc"
