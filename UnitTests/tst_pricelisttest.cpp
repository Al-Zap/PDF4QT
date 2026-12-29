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

#include "pdfestimate.h"
#include "pdfpricelist.h"
#include "pdfxlsxwriter.h"
#include "pdfdocxexporter.h"
#include "pdfestimatelibrarydialog.h"
#include "pdfpricelistimportdialog.h"

#include <QtTest>
#include <QLabel>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QTemporaryDir>

using namespace pdf;

/// Tests of the import of supplier price lists into the price library
/// (PDFPriceListImport, PDFCostItem price history, PDFPriceListImportDialog)
class PriceListTest : public QObject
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
    void priceHistory();
    void costItemJson();
    void parsePrice();
    void parseDate();
    void catalogNumbers();
    void readCsv();
    void readCsvInchMarks();
    void readXlsxWrittenByWorkbook();
    void readXlsxSharedStrings();
    void readXlsxCellFormats();
    void readFile();
    void detectColumns();
    void detectColumnsWithoutHeader();
    void importPrices();
    void importUnits();
    void importPriceUnitColumns();
    void importLargeChanges();
    void importNewItems();
    void importDuplicatesAndInvalidRows();
    void importRowDates();
    void importSharedCatalogNumber();
    void importByDescription();
    void importNewerPriceInLibrary();
    void importUnitNextToPrice();
    void oldPrices();
    void importDialog();
    void libraryDialogImport();
    void libraryDialogManualPrice();
    void libraryDialogOldPrices();

private:
    /// Library: pole (catalog SSS-20-4C), fixture (catalog DSX1 LED P5), wire per ft
    /// (catalog THHN-10, $0.50), conduit per ft (catalog PVC-2, $1.00), labor without a catalog number
    static PDFEstimateLibrary createLibrary();

    /// Supplier quote with a title, a header in the third row and the net and list prices
    static PDFPriceListSheet createQuote();
};

void PriceListTest::initTestCase()
{
    QCoreApplication::setOrganizationName("PDF4QT-Tests");
    QCoreApplication::setApplicationName("PriceListTest");
    QStandardPaths::setTestModeEnabled(true);
}

PDFEstimateLibrary PriceListTest::createLibrary()
{
    PDFEstimateLibrary library;
    library.items.push_back(PDFCostItem{ "pole", "Pole 20 ft", PDFCostCategory::Material, "ea", 850.0, 0.0, QString(), "SSS-20-4C", "Old Supply", QDate(2025, 1, 10), { } });
    library.items.push_back(PDFCostItem{ "fixture", "Fixture A1", PDFCostCategory::Material, "ea", 420.0, 0.0, QString(), "DSX1 LED P5", QString(), QDate(), { } });
    library.items.push_back(PDFCostItem{ "wire", "Wire #10", PDFCostCategory::Material, "ft", 0.50, 0.0, QString(), "THHN-10", QString(), QDate(2026, 11, 1), { } });
    library.items.push_back(PDFCostItem{ "conduit", "Conduit 2\"", PDFCostCategory::Material, "ft", 1.00, 0.0, QString(), "PVC-2", QString(), QDate(2026, 11, 1), { } });
    library.items.push_back(PDFCostItem{ "labor", "Electrician", PDFCostCategory::Labor, "hr", 95.0, 0.0, QString(), QString(), QString(), QDate(), { } });
    return library;
}

PDFPriceListSheet PriceListTest::createQuote()
{
    PDFPriceListSheet sheet;
    sheet.name = "Quote";
    sheet.rows = {
        { "Graybar Quote 4417", "", "", "", "" },
        { "Valid 30 days" },
        { "Cat #", "Description", "List Price", "Net Price", "UOM", "Qty", "Ext. Price" },
        { "SSS 20 4C", "Square steel pole 20'", "1,200.00", "$910.00", "EA", "4", "3,640.00" },
        { "dsx1-led-p5", "D-Series area light", "600.00", "420.00", "EA", "8", "3,360.00" },
        { "THHN10", "THHN #10 wire", "90.00", "65.00", "M", "2000", "130.00" },
        { "XYZ-1", "Photocell", "30.00", "18.50", "EA", "2", "37.00" },
        { },
        { "", "Freight", "", "150.00", "", "", "" }
    };
    return sheet;
}

void PriceListTest::priceHistory()
{
    PDFCostItem item{ "pole", "Pole", PDFCostCategory::Material, "ea", 850.0, 0.0, QString(), "SSS-20-4C", "Old Supply", QDate(2025, 1, 10), { } };

    // A new price moves the old one into the history
    item.setPrice(910.0, QDate(2026, 12, 1), "Graybar");
    QCOMPARE(item.unitCost, 910.0);
    QCOMPARE(item.priceDate, QDate(2026, 12, 1));
    QCOMPARE(item.supplier, QString("Graybar"));
    QCOMPARE(item.priceHistory.size(), size_t(1));
    QCOMPARE(item.priceHistory[0], (PDFCostItemPrice{ QDate(2025, 1, 10), 850.0, "Old Supply" }));

    // The same price with a newer date only confirms it
    item.setPrice(910.0, QDate(2026, 12, 15), "Graybar");
    QCOMPARE(item.priceDate, QDate(2026, 12, 15));
    QCOMPARE(item.priceHistory.size(), size_t(1));

    // A price never set (zero, no date, no supplier) is not history
    PDFCostItem newItem;
    newItem.setPrice(10.0, QDate(2026, 12, 1), QString());
    QVERIFY(newItem.priceHistory.empty());

    // The history is limited, the oldest prices go first
    for (int i = 0; i < int(PDFCostItem::MAX_PRICE_HISTORY) + 10; ++i)
    {
        item.setPrice(1000.0 + i, QDate(2027, 1, 1).addDays(i), "Graybar");
    }
    QCOMPARE(item.priceHistory.size(), PDFCostItem::MAX_PRICE_HISTORY);
    QCOMPARE(item.priceHistory.back().unitCost, 1000.0 + PDFCostItem::MAX_PRICE_HISTORY + 8);

    // Age of the price
    QVERIFY(!item.isPriceOlderThan(30, item.priceDate.addDays(30)));
    QVERIFY(item.isPriceOlderThan(30, item.priceDate.addDays(31)));
    QVERIFY(PDFCostItem().isPriceOlderThan(10000, QDate(2026, 1, 1)));
}

void PriceListTest::costItemJson()
{
    PDFEstimateLibrary library = createLibrary();
    library.items[0].setPrice(910.0, QDate(2026, 12, 1), "Graybar");

    bool ok = false;
    const PDFEstimateLibrary loaded = PDFEstimateLibrary::fromJson(library.toJson(), &ok);
    QVERIFY(ok);
    QCOMPARE(loaded, library);
    QCOMPARE(loaded.items[0].catalogNumber, QString("SSS-20-4C"));
    QCOMPARE(loaded.items[0].priceHistory.size(), size_t(1));

    // A library of an earlier version has no catalog numbers and dates
    const QByteArray oldJson = R"({"items":[{"id":"a","name":"Pole","category":"material","unit":"ea","unitCost":10}],"assemblies":[]})";
    const PDFEstimateLibrary oldLibrary = PDFEstimateLibrary::fromJson(oldJson, &ok);
    QVERIFY(ok);
    QCOMPARE(oldLibrary.items.size(), size_t(1));
    QVERIFY(oldLibrary.items[0].catalogNumber.isEmpty());
    QVERIFY(!oldLibrary.items[0].priceDate.isValid());
    QVERIFY(oldLibrary.items[0].priceHistory.empty());

    // Fields not set are not written
    QVERIFY(!oldLibrary.toJson().contains("priceHistory"));
    QVERIFY(!oldLibrary.toJson().contains("catalogNumber"));

    // Damaged dates and prices of the history
    const QByteArray damagedJson = R"({"items":[{"id":"a","name":"Pole","unit":"ea","unitCost":10,"priceDate":"yesterday",
        "priceHistory":[{"date":"2025-01-01","unitCost":8},{"unitCost":"x"},{"date":"bad","unitCost":9}]}]})";
    const PDFEstimateLibrary damagedLibrary = PDFEstimateLibrary::fromJson(damagedJson, &ok);
    QVERIFY(ok);
    QVERIFY(!damagedLibrary.items[0].priceDate.isValid());
    QCOMPARE(damagedLibrary.items[0].priceHistory.size(), size_t(3));
    QCOMPARE(damagedLibrary.items[0].priceHistory[0].date, QDate(2025, 1, 1));
    QCOMPARE(damagedLibrary.items[0].priceHistory[1].unitCost, 0.0);
    QVERIFY(!damagedLibrary.items[0].priceHistory[2].date.isValid());
}

void PriceListTest::parsePrice()
{
    auto check = [](const QString& text, PDFReal expectedPrice, PDFReal expectedQuantity)
    {
        PDFReal price = 0.0;
        PDFReal quantity = 0.0;
        const bool ok = PDFPriceListImport::parsePrice(text, price, quantity);
        if (expectedPrice < 0.0)
        {
            return !ok;
        }
        return ok && qFuzzyCompare(price, expectedPrice) && quantity == expectedQuantity;
    };

    QVERIFY(check("12.50", 12.5, 1.0));
    QVERIFY(check("$1,234.50", 1234.5, 1.0));
    QVERIFY(check("$ 910.00", 910.0, 1.0));
    QVERIFY(check("USD 18.5", 18.5, 1.0));
    QVERIFY(check("18.50 USD", 18.5, 1.0));
    QVERIFY(check("1,250", 1250.0, 1.0));
    QVERIFY(check("1.234,50", 1234.5, 1.0));
    QVERIFY(check("12,50", 12.5, 1.0));
    QVERIFY(check("12.50/ea", 12.5, 1.0));
    QVERIFY(check("65.00/M", 65.0, 1000.0));
    QVERIFY(check("45 per C", 45.0, 100.0));
    QVERIFY(check(".75", 0.75, 1.0));
    QVERIFY(check("420", 420.0, 1.0));
    QVERIFY(check("1.5e2", 150.0, 1.0));
    QVERIFY(check("", -1.0, 1.0));
    QVERIFY(check("Call", -1.0, 1.0));
    QVERIFY(check("Call for price", -1.0, 1.0));
    QVERIFY(check("-5.00", -1.0, 1.0));
    QVERIFY(check("(5.00)", -1.0, 1.0));
    QVERIFY(check("0.00", -1.0, 1.0));
    QVERIFY(check("N/A", -1.0, 1.0));
    QVERIFY(check("12 ft", -1.0, 1.0));
    QVERIFY(check("1.2.3", -1.0, 1.0));

    // Prices per 100 ft and prices with the unit behind them
    QVERIFY(check("45.00/100 ft", 45.0, 100.0));
    QVERIFY(check("45.00 C", 45.0, 100.0));
    QVERIFY(check("12.50 EA", 12.5, 1.0));

    // Units: the same unit written in other ways, with a quantity, converted
    QCOMPARE(PDFPriceListImport::getUnitQuantity("100 ft"), 100.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("1000/ft"), 1000.0);
    QCOMPARE(PDFPriceListImport::getBaseUnit("Each"), QString("ea"));
    QCOMPARE(PDFPriceListImport::getBaseUnit("LF"), QString("ft"));
    QCOMPARE(PDFPriceListImport::getBaseUnit("CLF"), QString("ft"));
    PDFReal converted = 0.0;
    QVERIFY(PDFPriceListImport::convertUnit(1.0, "ft", "m", converted));
    QVERIFY(qAbs(converted - 1.0 / 0.3048) < 1e-9);     // price per ft into the price per m
    QVERIFY(!PDFPriceListImport::convertUnit(1.0, "ea", "ft", converted));

    QCOMPARE(PDFPriceListImport::getUnitQuantity("C"), 100.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("/M"), 1000.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("MFT"), 1000.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("CLF"), 100.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("per M"), 1000.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("EA"), 1.0);
    QCOMPARE(PDFPriceListImport::getUnitQuantity("m2"), 1.0);

    // Prices of fractions of a cent keep up to 4 decimals
    QCOMPARE(PDFPriceListImport::getUnitCostDecimals(910.0), 2);
    QCOMPARE(PDFPriceListImport::getUnitCostDecimals(12.5), 2);
    QCOMPARE(PDFPriceListImport::getUnitCostDecimals(0.152), 3);
    QCOMPARE(PDFPriceListImport::getUnitCostDecimals(0.0655), 4);
    QCOMPARE(PDFPriceListImport::getUnitCostDecimals(1.0 / 3.0), 4);
    QCOMPARE(PDFPriceListImport::formatUnitCost(0.152), QString("$0.152"));
    QCOMPARE(PDFPriceListImport::formatUnitCost(1185.0), QString("$1,185.00"));
}

void PriceListTest::parseDate()
{
    QCOMPARE(PDFPriceListImport::parseDate("2026-12-01"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("12/1/2026"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("12/01/26"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("1.12.2026"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("Dec 1, 2026"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("1-Dec-26"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("2026-12-01T00:00:00"), QDate(2026, 12, 1));
    QCOMPARE(PDFPriceListImport::parseDate("46357"), QDate(2026, 12, 1));      // Excel serial number
    QCOMPARE(PDFPriceListImport::parseDate("46357.5"), QDate(2026, 12, 1));
    QVERIFY(!PDFPriceListImport::parseDate("").isValid());
    QVERIFY(!PDFPriceListImport::parseDate("12").isValid());
    QVERIFY(!PDFPriceListImport::parseDate("soon").isValid());
}

void PriceListTest::catalogNumbers()
{
    QCOMPARE(PDFPriceListImport::normalizeCatalogNumber("DSX1 LED P5-40K"), QString("DSX1LEDP540K"));
    QCOMPARE(PDFPriceListImport::normalizeCatalogNumber("dsx1-led-p5.40k"), QString("DSX1LEDP540K"));
    QCOMPARE(PDFPriceListImport::normalizeCatalogNumber("SSS_20/4C"), QString("SSS204C"));
    QCOMPARE(PDFPriceListImport::normalizeCatalogNumber("  "), QString());
}

void PriceListTest::readCsv()
{
    // Comma, quotes with separators, doubled quotes and line breaks, BOM, CRLF
    const QByteArray csv = "\xEF\xBB\xBF" "Catalog,Description,Price\r\n"
                           "SSS-20-4C,\"Pole, 20' square\",\"1,200.00\"\r\n"
                           "\"DSX1\",\"Fixture \"\"A1\"\"\nwith note\",420\r\n"
                           "\r\n"
                           "last,,5";
    const PDFPriceListSheet sheet = PDFPriceListImport::readCsv(csv);
    QCOMPARE(sheet.rows.size(), size_t(4));
    QCOMPARE(sheet.rows[0], QStringList({ "Catalog", "Description", "Price" }));
    QCOMPARE(sheet.rows[1], QStringList({ "SSS-20-4C", "Pole, 20' square", "1,200.00" }));
    QCOMPARE(sheet.rows[2][1], QString("Fixture \"A1\"\nwith note"));
    QCOMPARE(sheet.rows[3], QStringList({ "last", "", "5" }));

    // Semicolons (European Excel) and tabs
    const PDFPriceListSheet semicolonSheet = PDFPriceListImport::readCsv("Part;Price\nA-1;12,50\nB-2;3,00\n");
    QCOMPARE(semicolonSheet.rows.size(), size_t(3));
    QCOMPARE(semicolonSheet.rows[1], QStringList({ "A-1", "12,50" }));
    const PDFPriceListSheet tabSheet = PDFPriceListImport::readCsv("Part\tPrice, net\nA-1\t12.50\n");
    QCOMPARE(tabSheet.rows[0], QStringList({ "Part", "Price, net" }));

    // Latin-1 file of an older program
    const PDFPriceListSheet latinSheet = PDFPriceListImport::readCsv("Part,Description\nA,Fixture 3000\xB0K\n");
    QCOMPARE(latinSheet.rows[1][1], QString::fromUtf8("Fixture 3000\xC2\xB0K"));

    // "Unicode text" of Excel is UTF-16 with a BOM and tabs
    const QString unicodeText = QString::fromUtf8("Part\tDescription\nA\tFixture 3000\xC2\xB0K\n");
    QByteArray unicodeData("\xFF\xFE", 2);
    for (const QChar character : unicodeText)
    {
        unicodeData.append(char(character.unicode() & 0xFF));
        unicodeData.append(char(character.unicode() >> 8));
    }
    const PDFPriceListSheet unicodeSheet = PDFPriceListImport::readCsv(unicodeData);
    QCOMPARE(unicodeSheet.rows.size(), size_t(2));
    QCOMPARE(unicodeSheet.rows[0], QStringList({ "Part", "Description" }));
    QCOMPARE(unicodeSheet.rows[1][1], QString::fromUtf8("Fixture 3000\xC2\xB0K"));

    QVERIFY(PDFPriceListImport::readCsv(QByteArray()).rows.empty());
}

void PriceListTest::readCsvInchMarks()
{
    // Inch marks of a program, which doesn't quote them: nothing is joined, no row is lost
    const PDFPriceListSheet sheet = PDFPriceListImport::readCsv("Catalog,Description,Price\n"
                                                                "EMT-34,3/4\" EMT conduit,65.00\n"
                                                                "PVC-2,2\" PVC,1.10\n"
                                                                "POLE,\"Pole 4\" square, 20'\",910.00\n"
                                                                "TAPE,\"Tape 3/4\"\"\",2.50\n"
                                                                "THHN-10,Wire,0.50\n");
    QCOMPARE(sheet.rows.size(), size_t(6));
    QCOMPARE(sheet.rows[1], QStringList({ "EMT-34", "3/4\" EMT conduit", "65.00" }));
    QCOMPARE(sheet.rows[2], QStringList({ "PVC-2", "2\" PVC", "1.10" }));
    QCOMPARE(sheet.rows[3], QStringList({ "POLE", "Pole 4\" square, 20'", "910.00" }));
    QCOMPARE(sheet.rows[4], QStringList({ "TAPE", "Tape 3/4\"", "2.50" }));
    QCOMPARE(sheet.rows[5], QStringList({ "THHN-10", "Wire", "0.50" }));

    // The separator is found also with a single inch mark in the first lines
    const PDFPriceListSheet semicolonSheet = PDFPriceListImport::readCsv("Part;Description;Price\nA;2\" PVC;1,10\nB;3\" PVC;2,20\n");
    QCOMPARE(semicolonSheet.rows.size(), size_t(3));
    QCOMPARE(semicolonSheet.rows[2], QStringList({ "B", "3\" PVC", "2,20" }));
}

void PriceListTest::readXlsxWrittenByWorkbook()
{
    using Cell = PDFXlsxWorkbook::Cell;
    PDFXlsxWorkbook workbook;
    workbook.addSheet("Notes", { { Cell::createText("Quote of December") } });
    workbook.addSheet("Prices", {
        { Cell::createText("Part Number"), Cell::createText("Description"), Cell::createText("Unit Price") },
        { Cell::createText("SSS-20-4C"), Cell::createText("Pole"), Cell::createNumber(910.0, PDFXlsxWorkbook::StyleCurrency) },
        { Cell::createText("DSX1 LED P5"), Cell(), Cell::createFormula("400+20", 420.0) },
    });

    std::vector<PDFPriceListSheet> sheets;
    QString errorMessage;
    QVERIFY2(PDFPriceListImport::readXlsx(workbook.create(true), sheets, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(sheets.size(), size_t(2));
    QCOMPARE(sheets[0].name, QString("Notes"));
    QCOMPARE(sheets[1].name, QString("Prices"));
    QCOMPARE(sheets[1].rows.size(), size_t(3));
    QCOMPARE(sheets[1].rows[0], QStringList({ "Part Number", "Description", "Unit Price" }));
    QCOMPARE(sheets[1].rows[1][0], QString("SSS-20-4C"));
    QCOMPARE(sheets[1].rows[1][2].toDouble(), 910.0);
    QCOMPARE(sheets[1].rows[2][1], QString());              // empty cell keeps the columns in place
    QCOMPARE(sheets[1].rows[2][2].toDouble(), 420.0);       // cached value of the formula

    // The sheet with the columns is chosen by the dialog, the settings are found there
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheets[1]);
    QCOMPARE(settings.headerRow, 0);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::CatalogNumber), 0);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Price), 2);

    // Not a workbook
    QVERIFY(!PDFPriceListImport::readXlsx("not a zip", sheets, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    const QByteArray zipWithoutWorkbook = PDFDocxExporter::createZipArchive({ { "readme.txt", "hello" } }, false);
    QVERIFY(!PDFPriceListImport::readXlsx(zipWithoutWorkbook, sheets, &errorMessage));
}

void PriceListTest::readXlsxSharedStrings()
{
    // Workbook as Excel writes it: shared strings with rich text runs and phonetic
    // runs, sparse cells and rows, dates as serial numbers, booleans, absolute target
    const QByteArray workbookXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<sheets><sheet name=\"Chart\" sheetId=\"2\" r:id=\"rId9\"/><sheet name=\"Price List\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
    const QByteArray relsXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"worksheet\" Target=\"/xl/worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId9\" Type=\"chartsheet\" Target=\"chartsheets/sheet1.xml\"/>"
        "</Relationships>";
    const QByteArray sharedStringsXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<sst xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" count=\"5\" uniqueCount=\"5\">"
        "<si><t>Item #</t></si>"
        "<si><r><rPr><b/></rPr><t>Sell </t></r><r><t>Price</t></r></si>"
        "<si><t>Price Date</t><rPh sb=\"0\" eb=\"1\"><t>x</t></rPh></si>"
        "<si><t xml:space=\"preserve\"> PVC-2 </t></si>"
        "<si><t>Description</t></si>"
        "</sst>";
    const QByteArray sheetXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData>"
        "<row r=\"2\"><c r=\"B2\" t=\"s\"><v>0</v></c><c r=\"C2\" t=\"s\"><v>4</v></c><c r=\"E2\" t=\"s\"><v>1</v></c><c r=\"F2\" t=\"s\"><v>2</v></c></row>"
        "<row r=\"3\"><c r=\"B3\" t=\"s\"><v>3</v></c><c r=\"C3\" t=\"inlineStr\"><is><t>Conduit</t></is></c><c r=\"E3\"><v>1.15</v></c><c r=\"F3\" s=\"1\"><v>46357</v></c><c r=\"G3\" t=\"b\"><v>1</v></c></row>"
        "<row r=\"5\"><c r=\"B5\" t=\"str\"><f>\"X\"&amp;\"1\"</f><v>X1</v></c><c r=\"E5\"><v>2</v></c>"
        "<c r=\"G5\" s=\"2\"><v>8.5000000000000006E-2</v></c><c r=\"H5\" s=\"3\"><v>0.1</v></c><c r=\"I5\"><v>0.30000000000000004</v></c></row>"
        "</sheetData></worksheet>";
    const QByteArray stylesXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<numFmts count=\"1\"><numFmt numFmtId=\"164\" formatCode=\"0.0%\"/></numFmts>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"9\"/></cellStyleXfs>"
        "<cellXfs count=\"4\"><xf numFmtId=\"0\"/><xf numFmtId=\"14\"/><xf numFmtId=\"9\"/><xf numFmtId=\"164\"/></cellXfs>"
        "</styleSheet>";

    const QByteArray data = PDFDocxExporter::createZipArchive({ { "xl/workbook.xml", workbookXml },
                                                                { "xl/_rels/workbook.xml.rels", relsXml },
                                                                { "xl/sharedStrings.xml", sharedStringsXml },
                                                                { "xl/styles.xml", stylesXml },
                                                                { "xl/worksheets/sheet1.xml", sheetXml } }, true);

    std::vector<PDFPriceListSheet> sheets;
    QString errorMessage;
    QVERIFY2(PDFPriceListImport::readXlsx(data, sheets, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(sheets.size(), size_t(1));     // chart sheet left out
    const PDFPriceListSheet& sheet = sheets[0];
    QCOMPARE(sheet.name, QString("Price List"));
    QCOMPARE(sheet.rows.size(), size_t(5));
    QVERIFY(sheet.rows[0].isEmpty());
    QCOMPARE(sheet.rows[1], QStringList({ "", "Item #", "Description", "", "Sell Price", "Price Date" }));
    QCOMPARE(sheet.rows[2], QStringList({ "", "PVC-2", "Conduit", "", "1.15", "46357", "TRUE" }));
    QVERIFY(sheet.rows[3].isEmpty());
    QCOMPARE(sheet.rows[4][1], QString("X1"));
    QCOMPARE(sheet.rows[4].mid(6), QStringList({ "0.085", "0.1", "0.3" }));     // decimals as they are shown by Excel

    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    QCOMPARE(settings.headerRow, 1);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::CatalogNumber), 1);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Description), 2);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Price), 4);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Date), 5);

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QCOMPARE(result.changes.size(), size_t(2));
    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[0].itemIds, QStringList({ "conduit" }));
    QCOMPARE(result.changes[0].unitCost, 1.15);
    QCOMPARE(result.changes[0].date, QDate(2026, 12, 1));
    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::NotInLibrary);
}

void PriceListTest::readXlsxCellFormats()
{
    // 8% typed into Excel is the number 0.08 with a percent format, 6/12 a date and
    // 3:1 a time: the cells are reported, their values stay as they are stored
    const QByteArray workbookXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<sheets><sheet name=\"Items\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
    const QByteArray relsXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "</Relationships>";
    const QByteArray stylesXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
        "<numFmts count=\"4\">"
        "<numFmt numFmtId=\"164\" formatCode=\"0.0%\"/>"
        "<numFmt numFmtId=\"165\" formatCode=\"[$-409]d\\-mmm;@\"/>"
        "<numFmt numFmtId=\"166\" formatCode=\"#,##0.00\\ &quot;days&quot;;[Red]\\-#,##0.00\"/>"
        "<numFmt numFmtId=\"167\" formatCode=\"[h]:mm\"/>"
        "</numFmts>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"9\"/></cellStyleXfs>"
        "<cellXfs count=\"8\">"
        "<xf numFmtId=\"0\"/><xf numFmtId=\"9\"/><xf numFmtId=\"164\"/><xf numFmtId=\"16\"/>"
        "<xf numFmtId=\"165\"/><xf numFmtId=\"20\"/><xf numFmtId=\"166\"/><xf numFmtId=\"167\"/>"
        "</cellXfs></styleSheet>";
    const QByteArray sheetXml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetData>"
        "<row r=\"1\"><c r=\"A1\" t=\"inlineStr\" s=\"1\"><is><t>Name</t></is></c><c r=\"B1\" t=\"inlineStr\"><is><t>Slope</t></is></c></row>"
        "<row r=\"2\"><c r=\"A2\" s=\"0\"><v>1</v></c><c r=\"B2\" s=\"1\"><v>0.08</v></c><c r=\"C2\" s=\"2\"><v>0.125</v></c><c r=\"D2\" s=\"3\"><v>46185</v></c></row>"
        "<row r=\"3\"><c r=\"A3\"><v>2</v></c><c r=\"B3\" s=\"4\"><v>46185</v></c><c r=\"C3\" s=\"5\"><v>0.12569</v></c><c r=\"D3\" s=\"6\"><v>3</v></c><c r=\"E3\" s=\"7\"><v>1.5</v></c><c r=\"F3\" s=\"99\"><v>4</v></c><c r=\"G3\" s=\"1\"/></row>"
        "</sheetData></worksheet>";

    const QByteArray data = PDFDocxExporter::createZipArchive({ { "xl/workbook.xml", workbookXml },
                                                                { "xl/_rels/workbook.xml.rels", relsXml },
                                                                { "xl/styles.xml", stylesXml },
                                                                { "xl/worksheets/sheet1.xml", sheetXml } }, true);

    std::vector<PDFPriceListSheet> sheets;
    QString errorMessage;
    QVERIFY2(PDFPriceListImport::readXlsx(data, sheets, &errorMessage), qPrintable(errorMessage));
    QCOMPARE(sheets.size(), size_t(1));
    const PDFPriceListSheet& sheet = sheets[0];
    QCOMPARE(sheet.rows[1], QStringList({ "1", "0.08", "0.125", "46185" }));
    using Cells = std::set<std::pair<int, int>>;
    QCOMPARE(sheet.percentCells, Cells({ { 1, 1 }, { 1, 2 } }));
    QCOMPARE(sheet.dateCells, Cells({ { 1, 3 }, { 2, 1 }, { 2, 2 }, { 2, 4 } }));

    // A workbook without the styles and a CSV file have no such cells
    QVERIFY2(PDFPriceListImport::readXlsx(PDFDocxExporter::createZipArchive({ { "xl/workbook.xml", workbookXml },
                                                                              { "xl/_rels/workbook.xml.rels", relsXml },
                                                                              { "xl/worksheets/sheet1.xml", sheetXml } }, true), sheets, &errorMessage), qPrintable(errorMessage));
    QVERIFY(sheets[0].percentCells.empty());
    QVERIFY(sheets[0].dateCells.empty());
    QCOMPARE(sheets[0].rows[1], QStringList({ "1", "0.08", "0.125", "46185" }));
    QVERIFY(PDFPriceListImport::readCsv("Name,Slope\nA,8%\n").percentCells.empty());
}

void PriceListTest::readFile()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    std::vector<PDFPriceListSheet> sheets;
    QString errorMessage;

    const QString csvFileName = directory.filePath("Graybar quote.csv");
    QFile csvFile(csvFileName);
    QVERIFY(csvFile.open(QFile::WriteOnly));
    csvFile.write("Part,Price\nA,1\n");
    csvFile.close();
    QVERIFY(PDFPriceListImport::readFile(csvFileName, sheets, &errorMessage));
    QCOMPARE(sheets.size(), size_t(1));
    QCOMPARE(sheets[0].name, QString("Graybar quote"));
    QCOMPARE(sheets[0].rows.size(), size_t(2));

    // Workbook found by its content, even with another suffix
    using Cell = PDFXlsxWorkbook::Cell;
    PDFXlsxWorkbook workbook;
    workbook.addSheet("Sheet1", { { Cell::createText("Part"), Cell::createText("Price") } });
    const QString xlsxFileName = directory.filePath("quote.dat");
    QVERIFY(workbook.writeFile(xlsxFileName, false, &errorMessage));
    QVERIFY(PDFPriceListImport::readFile(xlsxFileName, sheets, &errorMessage));
    QCOMPARE(sheets[0].name, QString("Sheet1"));

    // Old Excel files and missing files are refused with a message
    const QString xlsFileName = directory.filePath("old.xls");
    QFile xlsFile(xlsFileName);
    QVERIFY(xlsFile.open(QFile::WriteOnly));
    xlsFile.write(QByteArray("\xD0\xCF\x11\xE0", 4));
    xlsFile.close();
    QVERIFY(!PDFPriceListImport::readFile(xlsFileName, sheets, &errorMessage));
    QVERIFY(errorMessage.contains(".xlsx"));
    QVERIFY(!PDFPriceListImport::readFile(directory.filePath("missing.csv"), sheets, &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void PriceListTest::detectColumns()
{
    // Header below a title, the net price wins over the list price, the extended price is not a price
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(createQuote());
    QCOMPARE(settings.headerRow, 2);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::CatalogNumber), 0);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Description), 1);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Price), 3);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Unit), 4);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Date), -1);

    // Captions of other suppliers
    auto detect = [](const QStringList& header)
    {
        PDFPriceListSheet sheet;
        sheet.rows = { header };
        return PDFPriceListImport::detectSettings(sheet);
    };

    PDFPriceListImportSettings other = detect({ "Mfr Part No.", "Product Name", "U/M", "Your Price", "Effective Date" });
    QCOMPARE(other.headerRow, 0);
    QCOMPARE(other.columns, (std::array<int, 5>{ 0, 1, 2, 3, 4 }));

    other = detect({ "Item", "Item Description", "Unit Cost" });
    QCOMPARE(other.getColumn(PDFPriceListColumn::CatalogNumber), 0);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Description), 1);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Price), 2);

    other = detect({ "SKU", "Price", "Quantity", "Total" });
    QCOMPARE(other.getColumn(PDFPriceListColumn::CatalogNumber), 0);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Price), 1);

    // Neither a discount nor a weight is the price, the date the price expires is not its date
    other = detect({ "Catalog Description", "Catalog Number", "Price Code", "Unit Weight", "Discount", "Expiration Date", "Old Price", "Unit Price" });
    QCOMPARE(other.getColumn(PDFPriceListColumn::CatalogNumber), 1);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Description), 0);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Price), 7);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Unit), -1);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Date), -1);

    // The number of the line is not the catalog number, when there is one
    other = detect({ "Item #", "Manufacturer", "Catalog #", "Description", "Net Price" });
    QCOMPARE(other.getColumn(PDFPriceListColumn::CatalogNumber), 2);

    // A list without catalog numbers is matched by the descriptions
    other = detect({ "Description", "Price" });
    QCOMPARE(other.headerRow, 0);
    QCOMPARE(other.getColumn(PDFPriceListColumn::CatalogNumber), -1);
    QCOMPARE(other.getColumn(PDFPriceListColumn::Description), 0);

    other = detect({ "Catalog Number", "Description" });
    QCOMPARE(other.headerRow, -1);
}

void PriceListTest::detectColumnsWithoutHeader()
{
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "SSS-20-4C", "Pole 20'", "4", "$910.00" },
        { "DSX1 LED P5", "Fixture", "8", "420.00" },
        { "THHN-10", "Wire", "2000", "0.065" },
    };

    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    QCOMPARE(settings.headerRow, -1);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::CatalogNumber), 0);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Description), 1);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Price), 3);

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QCOMPARE(result.changes.size(), size_t(3));
    QCOMPARE(result.changes[0].row, 0);
    QCOMPARE(result.getCount(PDFPriceListChange::Status::Updated), 3);
}

void PriceListTest::importPrices()
{
    PDFEstimateLibrary library = createLibrary();
    const PDFPriceListSheet quote = createQuote();
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(quote);
    settings.supplier = "Graybar";
    settings.priceDate = QDate(2026, 12, 15);

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, quote, settings);
    QCOMPARE(result.changes.size(), size_t(5));     // empty row left out

    // Pole matched with spaces instead of dashes
    const PDFPriceListChange& pole = result.changes[0];
    QCOMPARE(pole.row, 3);
    QCOMPARE(pole.status, PDFPriceListChange::Status::Updated);
    QCOMPARE(pole.itemIds, QStringList({ "pole" }));
    QCOMPARE(pole.itemName, QString("Pole 20 ft"));
    QCOMPARE(pole.oldUnitCost, 850.0);
    QCOMPARE(pole.unitCost, 910.0);
    QCOMPARE(pole.date, QDate(2026, 12, 15));

    // Same price, but a new date and supplier: still a change (the price is confirmed)
    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[1].unitCost, 420.0);

    // Wire per M: 65.00 / 1000
    QCOMPARE(result.changes[2].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[2].listPrice, 65.0);
    QCOMPARE(result.changes[2].unitCost, 0.065);
    QVERIFY(result.changes[2].note.contains("1000"));

    QCOMPARE(result.changes[3].status, PDFPriceListChange::Status::NotInLibrary);
    QCOMPARE(result.changes[4].status, PDFPriceListChange::Status::Invalid);       // freight without a catalog number
    QCOMPARE(result.getCount(PDFPriceListChange::Status::Updated), 3);

    // The library is changed only by apply
    QCOMPARE(library, createLibrary());
    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 3);
    const PDFCostItem* poleItem = library.findItem("pole");
    QCOMPARE(poleItem->unitCost, 910.0);
    QCOMPARE(poleItem->supplier, QString("Graybar"));
    QCOMPARE(poleItem->priceDate, QDate(2026, 12, 15));
    QCOMPARE(poleItem->priceHistory.size(), size_t(1));
    QCOMPARE(poleItem->priceHistory[0], (PDFCostItemPrice{ QDate(2025, 1, 10), 850.0, "Old Supply" }));
    QCOMPARE(library.findItem("fixture")->priceHistory.size(), size_t(0));     // same price, only dated
    QCOMPARE(library.findItem("fixture")->priceDate, QDate(2026, 12, 15));
    QCOMPARE(library.findItem("wire")->unitCost, 0.065);

    // The unit cost of the wire is shown with its fraction of a cent
    {
        pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
        QDoubleSpinBox* wireCost = qobject_cast<QDoubleSpinBox*>(dialog.getItemsTable()->cellWidget(2, 3));
        QCOMPARE(wireCost->text(), QString("0.065"));
        QCOMPARE(wireCost->value(), 0.065);
        QCOMPARE(dialog.getLibrary(), library);

        // A fraction of a cent can be typed also for an item priced in whole cents
        QDoubleSpinBox* poleCost = qobject_cast<QDoubleSpinBox*>(dialog.getItemsTable()->cellWidget(0, 3));
        QCOMPARE(poleCost->text(), QString("910.00"));
        poleCost->selectAll();
        QTest::keyClicks(poleCost, "0.152");
        poleCost->interpretText();
        QCOMPARE(poleCost->value(), 0.152);
        QCOMPARE(poleCost->text(), QString("0.152"));
        QCOMPARE(dialog.getLibrary().items[0].unitCost, 0.152);
    }
    QCOMPARE(library.findItem("labor")->unitCost, 95.0);
    QCOMPARE(library.items.size(), size_t(5));

    // Import of the same list again changes nothing
    const PDFPriceListImportResult secondResult = PDFPriceListImport::createChanges(library, quote, settings);
    QCOMPARE(secondResult.getCount(PDFPriceListChange::Status::Unchanged), 3);
    QCOMPARE(secondResult.getCount(PDFPriceListChange::Status::Updated), 0);

    // Without the columns nothing is imported
    PDFPriceListImportSettings noColumns = settings;
    noColumns.setColumn(PDFPriceListColumn::Price, -1);
    QVERIFY(PDFPriceListImport::createChanges(library, quote, noColumns).changes.empty());
}

void PriceListTest::importUnits()
{
    PDFEstimateLibrary library = createLibrary();

    // Two items share a catalog number: the second one priced per m
    PDFCostItem metricWire = library.items[2];
    metricWire.id = "wire-m";
    metricWire.unit = "m";
    library.items.push_back(metricWire);

    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price", "Unit" },
        { "THHN-10", "45.00", "C" },        // per 100 (ft of the item, or m)
        { "PVC-2", "3.28", "m" },           // per m to per ft
        { "SSS-20-4C", "900", "ft" },       // a pole is not sold by the foot
        { "DSX1 LED P5", "430", "each" },   // each = ea
    };
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Unit), 2);

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(result.changes.size(), size_t(4));

    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[0].itemIds, QStringList({ "wire", "wire-m" }));
    QCOMPARE(result.changes[0].itemUnitCosts, (std::vector<PDFReal>{ 0.45, 0.45 }));

    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::Updated);
    QVERIFY(qAbs(result.changes[1].unitCost - 3.28 * 0.3048) < 1e-9);
    QVERIFY(result.changes[1].note.contains("ft"));

    QCOMPARE(result.changes[2].status, PDFPriceListChange::Status::UnitMismatch);
    QVERIFY(result.changes[2].itemIds.isEmpty());

    QCOMPARE(result.changes[3].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[3].unitCost, 430.0);

    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 4);
    QCOMPARE(library.findItem("wire")->unitCost, 0.45);
    QCOMPARE(library.findItem("wire-m")->unitCost, 0.45);
    QVERIFY(qAbs(library.findItem("conduit")->unitCost - 0.999744) < 1e-6);
    QCOMPARE(library.findItem("pole")->unitCost, 850.0);
}

void PriceListTest::importPriceUnitColumns()
{
    // "Price UOM" is the unit of the price, not the price, whatever the order of the columns
    const PDFEstimateLibrary library = createLibrary();
    for (const char* caption : { "Price UOM", "Price Unit", "Price Per" })
    {
        for (const char* unit : { "M", "1000" })
        {
            PDFPriceListSheet sheet;
            sheet.rows = {
                { "Part", "Description", caption, "Price" },
                { "THHN-10", "Wire", unit, "480.00" },
                { "THHN-10X", "Wire", unit, "490.00" },
            };
            const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
            QCOMPARE(settings.getColumn(PDFPriceListColumn::Unit), 2);
            QCOMPARE(settings.getColumn(PDFPriceListColumn::Price), 3);
            const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
            QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
            QCOMPARE(result.changes[0].unitCost, 0.48);
            QVERIFY(!result.changes[0].isLargeChange);
        }
    }

    // The same caption above prices is the price
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price per Unit" },
        { "THHN-10", "$0.55" },
        { "PVC-2", "1.20" },
    };
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Price), 1);
    QCOMPARE(settings.getColumn(PDFPriceListColumn::Unit), -1);
}

void PriceListTest::importLargeChanges()
{
    // A price per thousand without its unit is marked
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price" },
        { "THHN-10", "480.00" },
        { "PVC-2", "1.40" },
        { "SSS-20-4C", "9.10" },
    };
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QCOMPARE(result.changes.size(), size_t(3));
    QVERIFY(result.changes[0].isLargeChange);
    QVERIFY(result.changes[0].note.contains("Check the unit"));
    QVERIFY(!result.changes[1].isLargeChange);
    QVERIFY(result.changes[2].isLargeChange);
}

void PriceListTest::importNewItems()
{
    PDFEstimateLibrary library = createLibrary();
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Cat #", "Description", "Price", "UOM" },
        { "XYZ-1", "Photocell", "18.50", "EA" },
        { "CU-4", "", "120.00", "MFT" },
        { "BOX-1", "Pull box", "75", "" },
    };

    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    settings.addNewItems = true;
    settings.newItemCategory = PDFCostCategory::Equipment;
    settings.supplier = "CED";
    settings.priceDate = QDate(2026, 12, 2);

    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(result.getCount(PDFPriceListChange::Status::New), 3);
    QCOMPARE(result.changes[0].itemName, QString("Photocell"));
    QCOMPARE(result.changes[1].itemName, QString("CU-4"));      // no description - the catalog number
    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 3);
    QCOMPARE(library.items.size(), size_t(8));

    const PDFCostItem& photocell = library.items[5];
    QCOMPARE(photocell.name, QString("Photocell"));
    QCOMPARE(photocell.catalogNumber, QString("XYZ-1"));
    QCOMPARE(photocell.category, PDFCostCategory::Equipment);
    QCOMPARE(photocell.unit, QString("ea"));
    QCOMPARE(photocell.unitCost, 18.5);
    QCOMPARE(photocell.supplier, QString("CED"));
    QCOMPARE(photocell.priceDate, QDate(2026, 12, 2));
    QVERIFY(!photocell.id.isEmpty());

    QCOMPARE(library.items[6].unit, QString("ft"));
    QCOMPARE(library.items[6].unitCost, 0.12);
    QCOMPARE(library.items[7].unit, QString("ea"));

    // The new items are found by the next import
    const PDFPriceListImportResult secondResult = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(secondResult.getCount(PDFPriceListChange::Status::Unchanged), 3);
}

void PriceListTest::importDuplicatesAndInvalidRows()
{
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price" },
        { "SSS-20-4C", "900" },
        { "sss 20 4c", "800" },
        { "DSX1 LED P5", "Call" },
        { "PVC-2", "" },
        { "THHN-10" },
    };
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QCOMPARE(result.changes.size(), size_t(5));
    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::Duplicate);
    QCOMPARE(result.changes[2].status, PDFPriceListChange::Status::Invalid);
    QVERIFY(result.changes[2].note.contains("Call"));
    QCOMPARE(result.changes[3].status, PDFPriceListChange::Status::Invalid);
    QCOMPARE(result.changes[4].status, PDFPriceListChange::Status::Invalid);
    QVERIFY(!result.changes[1].isApplied());

    PDFEstimateLibrary library = createLibrary();
    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 1);
    QCOMPARE(library.findItem("pole")->unitCost, 900.0);
    QVERIFY(library.findItem("pole")->supplier.isEmpty() == false);     // supplier of the item kept, when none is given
}

void PriceListTest::importSharedCatalogNumber()
{
    // Items sharing a catalog number: one per m and one per reel
    PDFEstimateLibrary library = createLibrary();
    PDFCostItem metricWire = library.items[2];
    metricWire.id = "wire-m";
    metricWire.unit = "m";
    library.items.push_back(metricWire);
    PDFCostItem wireReel = library.items[2];
    wireReel.id = "wire-reel";
    wireReel.unit = "reel";
    wireReel.unitCost = 250.0;
    library.items.push_back(wireReel);
    PDFCostItem wirePerHundred = library.items[2];
    wirePerHundred.id = "wire-c";
    wirePerHundred.unit = "C";
    wirePerHundred.unitCost = 50.0;
    library.items.push_back(wirePerHundred);

    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price", "Unit" },
        { "SSS-20-4C", "9.00", "lb" },      // the pole is not sold by its weight ...
        { "SSS-20-4C", "900", "ea" },       // ... the next row has its price
        { "THHN-10", "0.60", "ft" },
    };
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(result.changes.size(), size_t(3));
    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::UnitMismatch);
    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::Updated);

    // Each item gets the price in its unit, the reel can't be converted and keeps its price
    QCOMPARE(result.changes[2].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[2].itemIds, QStringList({ "wire", "wire-m", "wire-c" }));
    QVERIFY(!result.changes[2].note.isEmpty());

    PDFPriceListImport::apply(library, result, settings);
    QCOMPARE(library.findItem("pole")->unitCost, 900.0);
    QCOMPARE(library.findItem("wire")->unitCost, 0.6);
    QVERIFY(qAbs(library.findItem("wire-m")->unitCost - 0.6 / 0.3048) < 1e-9);
    QVERIFY(qAbs(library.findItem("wire-c")->unitCost - 60.0) < 1e-9);
    QCOMPARE(library.findItem("wire-reel")->unitCost, 250.0);
}

void PriceListTest::importByDescription()
{
    // A list without catalog numbers updates the items of the same name
    PDFEstimateLibrary library = createLibrary();
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Description", "Price" },
        { "pole 20 FT", "905.00" },
        { "Unknown thing", "1.00" },
    };
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    PDFPriceListImportResult result = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(result.changes.size(), size_t(2));
    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::NotInLibrary);
    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 1);
    QCOMPARE(library.findItem("pole")->unitCost, 905.0);

    // The supplier filled the catalog number of an item, which has none, into the returned quote
    PDFCostItem photocell{ "photocell", "Photocell", PDFCostCategory::Material, "ea", 12.0 };
    library.items.push_back(photocell);
    sheet.rows = {
        { "Catalog #", "Description", "Unit Price" },
        { "PC-120", "Photocell", "18.50" },
    };
    settings = PDFPriceListImport::detectSettings(sheet);
    result = PDFPriceListImport::createChanges(library, sheet, settings);
    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(PDFPriceListImport::apply(library, result, settings), 1);
    QCOMPARE(library.findItem("photocell")->unitCost, 18.5);
    QCOMPARE(library.findItem("photocell")->catalogNumber, QString("PC-120"));
}

void PriceListTest::importNewerPriceInLibrary()
{
    // An old list imported by mistake is noted
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price" },
        { "THHN-10", "0.40" },
        { "SSS-20-4C", "900" },
    };
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    settings.priceDate = QDate(2025, 6, 1);
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QVERIFY(result.changes[0].note.contains("newer"));
    QVERIFY(!result.changes[1].note.contains("newer"));
}

void PriceListTest::importUnitNextToPrice()
{
    // The unit is written only in the cells of the prices
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price" },
        { "THHN-10", "45.00/100 ft" },
        { "PVC-2", "4.00/m" },
        { "SSS-20-4C", "900.00/ft" },
    };
    const PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QCOMPARE(result.changes[0].status, PDFPriceListChange::Status::Updated);
    QCOMPARE(result.changes[0].unitCost, 0.45);
    QCOMPARE(result.changes[1].status, PDFPriceListChange::Status::Updated);
    QVERIFY(qAbs(result.changes[1].unitCost - 4.0 * 0.3048) < 1e-9);
    QCOMPARE(result.changes[2].status, PDFPriceListChange::Status::UnitMismatch);
}

void PriceListTest::importRowDates()
{
    PDFPriceListSheet sheet;
    sheet.rows = {
        { "Part", "Price", "Price Date" },
        { "SSS-20-4C", "900", "11/20/2026" },
        { "PVC-2", "1.10", "" },
        { "THHN-10", "0.55", "unknown" },
    };
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(sheet);
    settings.priceDate = QDate(2026, 12, 1);
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(createLibrary(), sheet, settings);
    QCOMPARE(result.changes[0].date, QDate(2026, 11, 20));
    QCOMPARE(result.changes[1].date, QDate(2026, 12, 1));
    QCOMPARE(result.changes[2].date, QDate(2026, 12, 1));

    // Without a date of the quote the prices are dated today
    settings.priceDate = QDate();
    QCOMPARE(PDFPriceListImport::createChanges(createLibrary(), sheet, settings).changes[1].date, QDate::currentDate());
}

void PriceListTest::oldPrices()
{
    const PDFEstimateLibrary library = createLibrary();
    const QDate today(2026, 12, 15);

    // Pole of January 2025 and the undated fixture and labor are old after 90 days
    std::vector<const PDFCostItem*> items = PDFPriceListImport::getOldPrices(library, 90, today);
    QCOMPARE(items.size(), size_t(3));
    QCOMPARE(items[0]->id, QString("fixture"));     // unknown dates first
    QCOMPARE(items[1]->id, QString("labor"));
    QCOMPARE(items[2]->id, QString("pole"));

    // Wire and conduit of November are old after 30 days
    items = PDFPriceListImport::getOldPrices(library, 30, today);
    QCOMPARE(items.size(), size_t(5));
    QCOMPARE(items[3]->id, QString("wire"));
    QCOMPARE(PDFPriceListImport::getOldPrices(library, 44, today).size(), size_t(3));
    QCOMPARE(PDFPriceListImport::getOldPrices(library, 43, today).size(), size_t(5));
}

void PriceListTest::importDialog()
{
    const PDFEstimateLibrary library = createLibrary();
    pdfviewer::PDFPriceListImportDialog dialog(library, nullptr);
    dialog.getSupplierEdit()->clear();
    QVERIFY(!dialog.getImportButton()->isEnabled());
    QVERIFY(dialog.getSummaryLabel()->text().contains("catalog number"));

    // A workbook with a notes sheet and the price list: the price list is chosen
    PDFPriceListSheet notes;
    notes.name = "Notes";
    notes.rows = { { "Prices valid 30 days" } };
    dialog.setSheets({ notes, createQuote() });
    QCOMPARE(dialog.getSheetComboBox()->count(), 2);
    QCOMPARE(dialog.getSheetComboBox()->currentIndex(), 1);
    QCOMPARE(dialog.getHeaderRowSpinBox()->value(), 3);
    QCOMPARE(dialog.getColumnComboBox(PDFPriceListColumn::CatalogNumber)->currentData().toInt(), 0);
    QCOMPARE(dialog.getColumnComboBox(PDFPriceListColumn::Price)->currentData().toInt(), 3);
    QCOMPARE(dialog.getColumnComboBox(PDFPriceListColumn::Price)->currentText(), QString("D: Net Price"));
    QCOMPARE(dialog.getColumnComboBox(PDFPriceListColumn::Date)->currentData().toInt(), -1);

    QTableWidget* preview = dialog.getPreviewTable();
    QCOMPARE(preview->rowCount(), 5);
    QCOMPARE(preview->item(0, 0)->text(), QString("4"));
    QCOMPARE(preview->item(0, 1)->text(), QString("Price changed"));
    QCOMPARE(preview->item(0, 4)->text(), QString("Pole 20 ft"));
    QCOMPARE(preview->item(0, 5)->text(), QString("$850.00"));
    QCOMPARE(preview->item(0, 6)->text(), QString("$910.00"));
    QCOMPARE(preview->item(3, 1)->text(), QString("Not in library"));
    QVERIFY(dialog.getSummaryLabel()->text().startsWith("3 prices changed"));
    QVERIFY(dialog.getImportButton()->isEnabled());
    QCOMPARE(dialog.getAppliedCount(), 3);

    // The list price column instead of the net price
    QComboBox* priceComboBox = dialog.getColumnComboBox(PDFPriceListColumn::Price);
    priceComboBox->setCurrentIndex(priceComboBox->findData(2));
    QCOMPARE(dialog.getSettings().getColumn(PDFPriceListColumn::Price), 2);
    QCOMPARE(preview->item(0, 6)->text(), QString("$1,200.00"));

    // New items and the supplier
    dialog.getAddNewItemsCheckBox()->setChecked(true);
    QCOMPARE(preview->item(3, 1)->text(), QString("New item"));
    QCOMPARE(dialog.getAppliedCount(), 4);
    dialog.getSupplierEdit()->setText("Graybar");
    QCOMPARE(dialog.getSettings().supplier, QString("Graybar"));
    dialog.getDateEdit()->setDate(QDate(2026, 12, 3));
    QCOMPARE(dialog.getResult().changes[0].date, QDate(2026, 12, 3));

    // No header: the captions are data rows, the columns stay
    dialog.getHeaderRowSpinBox()->setValue(0);
    QCOMPARE(dialog.getSettings().headerRow, -1);
    QCOMPARE(dialog.getColumnComboBox(PDFPriceListColumn::Price)->currentText(), QString("C"));

    // Without the price column nothing can be imported
    priceComboBox->setCurrentIndex(0);
    QVERIFY(!dialog.getImportButton()->isEnabled());
    QVERIFY(dialog.getSummaryLabel()->text().contains("column"));

    // File of a supplier: the supplier is offered from the file name
    QTemporaryDir directory;
    const QString fileName = directory.filePath("CED quote.csv");
    QFile file(fileName);
    QVERIFY(file.open(QFile::WriteOnly));
    file.write("Part Number,Unit Price\nPVC-2,1.20\n");
    file.close();

    pdfviewer::PDFPriceListImportDialog fileDialog(library, nullptr);
    fileDialog.getSupplierEdit()->clear();
    QVERIFY(fileDialog.loadFile(fileName));
    QCOMPARE(fileDialog.getSupplierEdit()->text(), QString("CED quote"));
    QVERIFY(!fileDialog.getSheetComboBox()->isEnabled());
    QCOMPARE(fileDialog.getPreviewTable()->rowCount(), 1);
    QCOMPARE(fileDialog.getAppliedCount(), 1);

    QString errorMessage;
    QVERIFY(!fileDialog.loadFile(directory.filePath("missing.xlsx"), &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
}

void PriceListTest::libraryDialogImport()
{
    pdfviewer::PDFEstimateLibraryDialog dialog(createLibrary(), nullptr);
    QTableWidget* items = dialog.getItemsTable();
    QCOMPARE(items->columnCount(), 11);
    QCOMPARE(items->item(0, 6)->text(), QString("SSS-20-4C"));
    QCOMPARE(items->item(0, 7)->text(), QString("Old Supply"));
    QCOMPARE(items->item(1, 8)->text(), QString("Unknown"));

    // Catalog number and supplier are edited in the table
    items->item(4, 6)->setText("LAB-1");
    items->item(4, 7)->setText("Local 98");
    QCOMPARE(dialog.getLibrary().items[4].catalogNumber, QString("LAB-1"));
    QCOMPARE(dialog.getLibrary().items[4].supplier, QString("Local 98"));

    const PDFPriceListSheet quote = createQuote();
    PDFPriceListImportSettings settings = PDFPriceListImport::detectSettings(quote);
    settings.supplier = "Graybar";
    settings.priceDate = QDate(2026, 12, 15);
    settings.addNewItems = true;
    const PDFPriceListImportResult result = PDFPriceListImport::createChanges(dialog.getLibrary(), quote, settings);
    QCOMPARE(dialog.importPriceList(result, settings), 4);

    QCOMPARE(items->rowCount(), 6);
    QCOMPARE(dialog.getLibrary().items[0].unitCost, 910.0);
    QCOMPARE(qobject_cast<QDoubleSpinBox*>(items->cellWidget(0, 3))->value(), 910.0);
    QCOMPARE(items->item(0, 7)->text(), QString("Graybar"));
    QCOMPARE(items->item(0, 8)->text(), QLocale().toString(QDate(2026, 12, 15), QLocale::ShortFormat));

    // History in the tooltip of the price
    const QString toolTip = items->item(0, 8)->toolTip();
    QVERIFY(toolTip.contains("$910.00"));
    QVERIFY(toolTip.contains("Earlier prices"));
    QVERIFY(toolTip.contains("$850.00 (Old Supply)"));
    QCOMPARE(items->cellWidget(0, 3)->toolTip(), toolTip);

    // A correction of an imported price in the table keeps the import in the history once
    qobject_cast<QDoubleSpinBox*>(items->cellWidget(0, 3))->setValue(905.0);
    QCOMPARE(dialog.getLibrary().items[0].unitCost, 905.0);
    QCOMPARE(dialog.getLibrary().items[0].priceHistory.size(), size_t(1));
    QCOMPARE(dialog.getLibrary().items[0].priceDate, QDate(2026, 12, 15));
}

void PriceListTest::libraryDialogManualPrice()
{
    pdfviewer::PDFEstimateLibraryDialog dialog(createLibrary(), nullptr);
    QTableWidget* items = dialog.getItemsTable();
    QDoubleSpinBox* poleCost = qobject_cast<QDoubleSpinBox*>(items->cellWidget(0, 3));

    // Typing a price (each key changes the value) keeps one entry in the history
    poleCost->setValue(9.0);
    poleCost->setValue(90.0);
    poleCost->setValue(900.0);
    const PDFCostItem& pole = dialog.getLibrary().items[0];
    QCOMPARE(pole.unitCost, 900.0);
    QCOMPARE(pole.priceDate, QDate::currentDate());
    QCOMPARE(pole.supplier, QString("Old Supply"));
    QCOMPARE(pole.priceHistory.size(), size_t(1));
    QCOMPARE(pole.priceHistory[0].unitCost, 850.0);
    QCOMPARE(items->item(0, 8)->text(), QLocale().toString(QDate::currentDate(), QLocale::ShortFormat));

    // A new supplier typed into the table is shown in the tooltip
    items->item(0, 7)->setText("Graybar");
    QVERIFY(items->item(0, 8)->toolTip().contains("(Graybar)"));
}

void PriceListTest::libraryDialogOldPrices()
{
    PDFEstimateLibrary library = createLibrary();
    library.items[2].priceDate = QDate::currentDate();      // wire priced today
    library.items[3].priceDate = QDate::currentDate().addDays(-60);
    pdfviewer::PDFEstimateLibraryDialog dialog(library, nullptr);
    QTableWidget* items = dialog.getItemsTable();

    dialog.setOldPricesFilter(true, 90);
    QVERIFY(dialog.getOldPricesCheckBox()->isChecked());
    QVERIFY(!items->isRowHidden(0));        // January 2025
    QVERIFY(!items->isRowHidden(1));        // no date
    QVERIFY(items->isRowHidden(2));
    QVERIFY(items->isRowHidden(3));
    QVERIFY(!items->isRowHidden(4));
    QVERIFY(items->item(0, 8)->background().style() != Qt::NoBrush);
    QVERIFY(items->item(2, 8)->background().style() == Qt::NoBrush);

    dialog.getOldPricesDaysSpinBox()->setValue(30);
    QVERIFY(!items->isRowHidden(3));
    QVERIFY(items->isRowHidden(2));

    // A price typed today is not old, the filter hides its row
    qobject_cast<QDoubleSpinBox*>(items->cellWidget(1, 3))->setValue(430.0);
    QVERIFY(items->isRowHidden(1));

    dialog.getOldPricesCheckBox()->setChecked(false);
    for (int row = 0; row < items->rowCount(); ++row)
    {
        QVERIFY(!items->isRowHidden(row));
    }

    // Removing an item keeps the rows mapped to the items
    dialog.setOldPricesFilter(true, 30);
    dialog.removeItem(0);
    QCOMPARE(dialog.getLibrary().items[0].id, QString("fixture"));
    QVERIFY(items->isRowHidden(0));         // priced today above
}

QTEST_MAIN(PriceListTest)

#include "tst_pricelisttest.moc"
